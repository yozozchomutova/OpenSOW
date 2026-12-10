// LevelEditorWindows.cpp - the default level editor windows.
// Mods: copy one of these classes and add it in RegisterDefaultEditorWindows.
#include "LevelEditor.h"
#include "SowLevel.h"
#include "TextUi.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include <commdlg.h>
#include <algorithm>
#pragma comment(lib, "comdlg32.lib")

using namespace UiStyle;

namespace
{
const std::vector<std::string> kTeamNames = { "blue", "green", "neutral" };

Gfx::Color TeamColor(int team, int a = 255)
{
    switch (team) {
    case 0:  return Gfx::Rgba(60, 110, 230, a);
    case 1:  return Gfx::Rgba(60, 200, 80, a);
    default: return Gfx::Rgba(180, 180, 180, a);
    }
}

// 1 px frame
void Outline(const RECT& r, Gfx::Color c)
{
    Gfx::Fill(RECT{ r.left, r.top, r.right, r.top + 1 }, c);
    Gfx::Fill(RECT{ r.left, r.bottom - 1, r.right, r.bottom }, c);
    Gfx::Fill(RECT{ r.left, r.top, r.left + 1, r.bottom }, c);
    Gfx::Fill(RECT{ r.right - 1, r.top, r.right, r.bottom }, c);
}

void DrawGrid(const EditorMapView& v)
{
    if (v.zoom * kEditorTilePx < 6) return;
    int x0, y0, x1, y1;
    v.VisibleTiles(x0, y0, x1, y1);
    const Gfx::Color c = Gfx::Rgba(0, 0, 0, 90);
    const int top = v.ToScreenY((float)y0 * kEditorTilePx), bottom = v.ToScreenY((float)y1 * kEditorTilePx);
    const int left = v.ToScreenX((float)x0 * kEditorTilePx), right = v.ToScreenX((float)x1 * kEditorTilePx);
    for (int x = x0; x <= x1; ++x) {
        const int sx = v.ToScreenX((float)x * kEditorTilePx);
        Gfx::Fill(RECT{ sx, top, sx + 1, bottom }, c);
    }
    for (int y = y0; y <= y1; ++y) {
        const int sy = v.ToScreenY((float)y * kEditorTilePx);
        Gfx::Fill(RECT{ left, sy, right, sy + 1 }, c);
    }
}

std::vector<std::string> TypeNames(const std::vector<int>& ids, const char* first = nullptr)
{
    std::vector<std::string> names;
    if (first) names.push_back(first);
    for (int id : ids) names.push_back(SowTypeName(id));
    return names;
}

int IndexOf(const std::vector<int>& ids, int id)
{
    for (size_t i = 0; i < ids.size(); ++i)
        if (ids[i] == id) return (int)i;
    return -1;
}

bool PickJpeg(std::string& path)
{
    char file[MAX_PATH] = "";
    OPENFILENAMEA ofn = {};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = theApp.GetGameFrame() ? theApp.GetGameFrame()->GetSafeHwnd() : NULL;
    ofn.lpstrFilter = "JPEG images (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0All files\0*.*\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameA(&ofn)) return false;
    path = file;
    return true;
}

// ---------------------------------------------------------------------------
// Units: place units / buildings, edit production and parameters
class CUnitsWindow : public CLevelEditorWindow
{
public:
    CUnitsWindow() : CLevelEditorWindow("Unit building")
    {
        for (int id = 40; id <= 46; ++id) m_placeable.push_back(id);     // units
        for (int id = 100; id <= 108; ++id) m_placeable.push_back(id);   // buildings
        m_placeable.push_back(115);
        for (int id = 1; id <= 34; ++id) m_products.push_back(id);
        for (int id = 40; id <= 46; ++id) m_products.push_back(id);
        m_placeableNames = TypeNames(m_placeable);
        m_productNames = TypeNames(m_products, "(empty)");
    }

protected:
    void OnGui() override
    {
        EditorLevel& L = g_editorLevel;
        if (m_selected >= (int)L.units.size()) m_selected = -1;

        Heading("Place");
        Label("LMB: place / select / drag   RMB: delete", Dim);
        Choice("Team", m_team, kTeamNames);
        ListBox(m_type, m_placeableNames, 8, m_typeScroll);

        Heading("Selected");
        if (m_selected < 0) { Label("Nothing selected", Dim); return; }
        EditorUnit& u = L.units[m_selected];
        int t = IndexOf(m_placeable, u.type);
        if (t >= 0 && Choice("Type", t, m_placeableNames)) u.type = m_placeable[t];
        if (t < 0) Label(SowTypeName(u.type).c_str());
        Choice("Team", u.team, kTeamNames);
        IntField("Tile X", u.tileX, 0, max(0, L.tilesW - 1));
        IntField("Tile Y", u.tileY, 0, max(0, L.tilesH - 1));
        IntField("Health %", u.health, 1, 100, 5);

        if (u.type >= 100) {
            Toggle("Shoots infiltrators", u.shootsInfiltrators);
            Heading("Production");
            for (int i = 0; i < 5; ++i) {
                EditorProduct& p = u.production[i];
                char label[16];
                sprintf_s(label, "Slot %d", i + 1);
                int idx = p.product ? IndexOf(m_products, p.product) + 1 : 0;
                if (Choice(label, idx, m_productNames)) p.product = idx ? m_products[idx - 1] : 0;
                if (!p.product) continue;
                Toggle("Unlocked", p.unlocked);
                IntField("Max upgrades", p.maxUpgrades, 0, 9);
            }
        }
        Space();
        if (Button("Delete unit")) { L.units.erase(L.units.begin() + m_selected); m_selected = -1; }
    }

    void OnMapInput(const EditorMapView& v) override
    {
        EditorLevel& L = g_editorLevel;
        int tx, ty;
        if (!g_mouse.down) m_dragging = false;
        if (!v.MouseTile(tx, ty)) return;
        const int hit = UnitAt(tx, ty);

        if (g_mouse.clicked) {
            if (hit >= 0) {
                m_selected = hit;
                m_dragging = true;
            } else if (m_type >= 0 && m_type < (int)m_placeable.size()) {
                EditorUnit u;
                u.type = m_placeable[m_type];
                u.team = m_team;
                u.tileX = tx;
                u.tileY = ty;
                L.units.push_back(u);
                m_selected = (int)L.units.size() - 1;
            }
        } else if (m_dragging && m_selected >= 0 && m_selected < (int)L.units.size()) {
            L.units[m_selected].tileX = tx;
            L.units[m_selected].tileY = ty;
        }

        if (g_mouse.rclicked && hit >= 0) {
            L.units.erase(L.units.begin() + hit);
            if (m_selected == hit) m_selected = -1;
            else if (m_selected > hit) --m_selected;
        }
    }

    void OnMapDraw(const EditorMapView& v) override
    {
        const EditorLevel& L = g_editorLevel;
        const int tilePx = (int)(v.zoom * kEditorTilePx);
        for (int i = 0; i < (int)L.units.size(); ++i) {
            const EditorUnit& u = L.units[i];
            const RECT r = v.TileRect(u.tileX, u.tileY);
            Gfx::Fill(r, TeamColor(u.team, 190));
            Outline(r, i == m_selected ? Gfx::White : Gfx::Rgba(0, 0, 0, 200));
            if (tilePx >= 24)
                Gfx::Text(SowTypeName(u.type).substr(0, 4).c_str(), r, min(14, tilePx / 2),
                          RGB(255, 255, 255), DT_CENTER);
        }
    }

private:
    int UnitAt(int tx, int ty) const
    {
        const auto& units = g_editorLevel.units;
        for (int i = (int)units.size() - 1; i >= 0; --i)
            if (units[i].tileX == tx && units[i].tileY == ty) return i;
        return -1;
    }

    std::vector<int> m_placeable, m_products;
    std::vector<std::string> m_placeableNames, m_productNames;
    int  m_team = 0, m_type = 0, m_typeScroll = 0, m_selected = -1;
    bool m_dragging = false;
};

// ---------------------------------------------------------------------------
// Map: terrain picture import
class CMapWindow : public CLevelEditorWindow
{
public:
    CMapWindow() : CLevelEditorWindow("Map") {}

protected:
    void OnGui() override
    {
        EditorLevel& L = g_editorLevel;
        Heading("Terrain picture");
        if (Button("Import .jpg...")) {
            std::string path, error;
            if (PickJpeg(path))
                m_status = LevelEditor_ImportMap(path.c_str(), error) ? "Imported " + path : "Error: " + error;
        }
        if (!m_status.empty()) Label(m_status.c_str(), Dim);
        Label("32 px per tile, the size sets the map size", Dim);

        Heading("Size");
        char line[64];
        sprintf_s(line, "Picture: %d x %d px", L.imageW, L.imageH);
        Label(line);
        sprintf_s(line, "Tiles: %d x %d", L.tilesW, L.tilesH);
        Label(line);
        Toggle("Show tile grid", m_grid);

        Heading("Level");
        if (Button(m_confirmNew ? "Click again to clear everything" : "New level")) {
            if (m_confirmNew) { LevelEditor_NewLevel(); m_status.clear(); }
            m_confirmNew = !m_confirmNew;
        }
    }

    void OnClose() override { m_confirmNew = false; }
    void OnMapDraw(const EditorMapView& v) override { if (m_grid) DrawGrid(v); }

private:
    std::string m_status;
    bool m_grid = true, m_confirmNew = false;
};

// ---------------------------------------------------------------------------
// Colliders: paint the MAPTILE_* bits of the tile grid
class CCollidersWindow : public CLevelEditorWindow
{
public:
    CCollidersWindow() : CLevelEditorWindow("Colliders") {}

protected:
    void OnGui() override
    {
        Heading("Layer");
        Choice("", m_layer, m_layerNames);
        Label("LMB: block   RMB: clear", Dim);
        IntField("Brush size", m_brush, 1, 15);
        Toggle("Show tile grid", m_grid);
        Space();
        if (Button("Fill layer", ContentWidth() / 2 - 2)) SetAll(true);
        SameLine();
        if (Button("Clear layer")) SetAll(false);
    }

    void OnMapInput(const EditorMapView& v) override
    {
        int tx, ty;
        if (!v.MouseTile(tx, ty) || !(g_mouse.down || g_mouse.rdown)) return;
        const uint8_t bit = kBits[m_layer];
        const int r0 = (m_brush - 1) / 2;
        for (int y = ty - r0; y < ty - r0 + m_brush; ++y)
            for (int x = tx - r0; x < tx - r0 + m_brush; ++x)
                if (uint8_t* t = g_editorLevel.Tile(x, y))
                    *t = (uint8_t)(g_mouse.down ? (*t | bit) : (*t & ~bit));
    }

    void OnMapDraw(const EditorMapView& v) override
    {
        EditorLevel& L = g_editorLevel;
        const uint8_t bit = kBits[m_layer];
        int x0, y0, x1, y1;
        v.VisibleTiles(x0, y0, x1, y1);
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
                if (*L.Tile(x, y) & bit) Gfx::Fill(v.TileRect(x, y), Gfx::Rgba(230, 40, 40, 110));
        if (m_grid) DrawGrid(v);

        int tx, ty;
        if (v.MouseTile(tx, ty)) {
            const int r0 = (m_brush - 1) / 2;
            const RECT a = v.TileRect(tx - r0, ty - r0), b = v.TileRect(tx - r0 + m_brush - 1, ty - r0 + m_brush - 1);
            Outline(RECT{ a.left, a.top, b.right, b.bottom }, Gfx::White);
        }
    }

private:
    void SetAll(bool on)
    {
        const uint8_t bit = kBits[m_layer];
        for (uint8_t& t : g_editorLevel.tiles) t = (uint8_t)(on ? (t | bit) : (t & ~bit));
    }

    const uint8_t kBits[6] = { MAPTILE_GROUND_BLOCKED, MAPTILE_AIR_BLOCKED, MAPTILE_B0,
                               MAPTILE_B1, MAPTILE_B2, MAPTILE_D3 };
    const std::vector<std::string> m_layerNames = { "Ground blocked", "Air blocked", "B0 (unknown)",
                                                    "B1 (no landing / AI)", "B2 (unknown)", "D3 (unknown)" };
    int  m_layer = 0, m_brush = 1;
    bool m_grid = true;
};

// ---------------------------------------------------------------------------
// Tmi/Til: black / white overlay mask, white = units hidden behind high terrain
class COverlayWindow : public CLevelEditorWindow
{
public:
    COverlayWindow() : CLevelEditorWindow("Tmi / Til") {}

protected:
    void OnGui() override
    {
        Heading("Overlay mask");
        Label("White: units hidden behind terrain", Dim);
        Label("LMB: white   RMB: black", Dim);
        IntField("Brush radius px", m_radius, 1, 256, 2);
        Toggle("Mask only (black / white)", m_maskOnly);
        Space();
        if (Button("Fill white", ContentWidth() / 2 - 2)) SetAll(1);
        SameLine();
        if (Button("Clear")) SetAll(0);
    }

    void OnClose() override { Gfx::FreeTexture(m_tex); }

    void OnMapInput(const EditorMapView& v) override
    {
        if (!(g_mouse.down || g_mouse.rdown)) return;
        EditorLevel& L = g_editorLevel;
        const int cx = (int)v.ToLevelX(g_mouse.x), cy = (int)v.ToLevelY(g_mouse.y);
        const uint8_t value = g_mouse.down ? 1 : 0;
        const int r = m_radius;
        for (int y = max(0, cy - r); y <= min(L.imageH - 1, cy + r); ++y)
            for (int x = max(0, cx - r); x <= min(L.imageW - 1, cx + r); ++x)
                if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r)
                    L.overlay[(size_t)y * L.imageW + x] = value;
        m_dirty = true;
    }

    void OnMapDraw(const EditorMapView& v) override
    {
        const EditorLevel& L = g_editorLevel;
        if (L.revision != m_revision) { m_revision = L.revision; m_dirty = true; }
        if (m_dirty || !Gfx::IsValid(m_tex)) RebuildPreview();

        const RECT img = { v.ToScreenX(0), v.ToScreenY(0), v.ToScreenX((float)L.imageW), v.ToScreenY((float)L.imageH) };
        if (m_maskOnly) Gfx::Fill(img, Gfx::Rgba(0, 0, 0), Gfx::BLEND_OPAQUE);
        if (Gfx::IsValid(m_tex)) Gfx::Draw(m_tex, img, nullptr, Gfx::Color{ 1, 1, 1, m_maskOnly ? 1.f : 0.55f });

        if (v.MouseInside()) {
            const int cx = g_mouse.x, cy = g_mouse.y, r = max(1, (int)(m_radius * v.zoom));
            Outline(RECT{ cx - r, cy - r, cx + r, cy + r }, Gfx::Rgba(255, 200, 0));
        }
    }

private:
    static const int kStep = 4;                       // preview pixel = 4x4 level pixels

    void SetAll(uint8_t value)
    {
        std::fill(g_editorLevel.overlay.begin(), g_editorLevel.overlay.end(), value);
        m_dirty = true;
    }

    void RebuildPreview()
    {
        m_dirty = false;
        Gfx::FreeTexture(m_tex);
        const EditorLevel& L = g_editorLevel;
        if (L.overlay.empty()) return;
        const int w = (L.imageW + kStep - 1) / kStep, h = (L.imageH + kStep - 1) / kStep;
        std::vector<DWORD> px((size_t)w * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                px[(size_t)y * w + x] = L.overlay[(size_t)(y * kStep) * L.imageW + x * kStep] ? 0xFFFFFFFFu : 0;
        m_tex = Gfx::CreateTextureBGRA(px.data(), w, h);
    }

    Gfx::Texture* m_tex = nullptr;
    int  m_radius = 32, m_revision = -1;
    bool m_maskOnly = false, m_dirty = true;
};

// ---------------------------------------------------------------------------
class CTimeLimitWindow : public CLevelEditorWindow
{
public:
    CTimeLimitWindow() : CLevelEditorWindow("Time limit") {}

protected:
    void OnGui() override
    {
        EditorLevel& L = g_editorLevel;
        Heading("Time limit");
        Toggle("Enabled", L.timeLimit);
        if (!L.timeLimit) return;
        IntField("Minutes", L.timeMinutes, 1, 999, 5);
        int expire = L.loseOnExpire ? 1 : 0;
        if (Choice("On expire", expire, m_expire)) L.loseOnExpire = expire == 1;
    }

private:
    const std::vector<std::string> m_expire = { "win", "lose" };
};

// ---------------------------------------------------------------------------
class CTeamsWindow : public CLevelEditorWindow
{
public:
    CTeamsWindow() : CLevelEditorWindow("Teams") {}

protected:
    void OnGui() override
    {
        static const std::vector<std::string> teams = { "blue", "green" };
        static const char* const turrets[5] = { "Cannon", "Anti-air", "Plasma", "Rotary", "Defragmentator" };
        static const char* const aircraft[5] = { "Fighters", "Bombers", "Triplers", "Carryalls", "Meteors" };

        Choice("Team", m_team, teams);
        EditorTeam& t = g_editorLevel.teams[m_team];
        Heading("Resources");
        IntField("Credits", t.credits, 0, 999999, 500);
        IntField("Research points", t.researchPoints, 0, 999999, 100);
        IntField("Upgrade rate", t.upgradeRate, 0, 10000, 10);
        Toggle("Engineers disabled", t.engineersDisabled);
        Heading("Can build turrets");
        for (int i = 0; i < 5; ++i) Toggle(turrets[i], t.canBuild[i]);
        Heading("Starting aircraft");
        for (int i = 0; i < 5; ++i) IntField(aircraft[i], t.aircraft[i], 0, 99);
    }

private:
    int m_team = 0;
};
}

void RegisterDefaultEditorWindows()
{
    LevelEditor_AddWindow(new CUnitsWindow);
    LevelEditor_AddWindow(new CMapWindow);
    LevelEditor_AddWindow(new CCollidersWindow);
    LevelEditor_AddWindow(new COverlayWindow);
    LevelEditor_AddWindow(new CTimeLimitWindow);
    LevelEditor_AddWindow(new CTeamsWindow);
}
