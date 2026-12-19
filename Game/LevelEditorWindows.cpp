// LevelEditorWindows.cpp - the default level editor windows.
// Code mods add theirs with ModHost::AddEditorPanel (Mod.h).
#include "LevelEditor.h"
#include "SowLevel.h"
#include "TextUi.h"
#include "Building.h"
#include "Unit.h"
#include "JpegLoader.h"
#include "LoadingScreen.h"
#include <algorithm>
#include <climits>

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

// Sprite frame scaled onto the map, hotspot at level pixel (x, y); false if not loaded
bool DrawLevelSprite(const EditorMapView& v, SowFrame f, int x, int y, Gfx::Color tint)
{
    if (!f) return false;
    Gfx::Texture* t = Gfx::SpriteTexture(f);
    if (!t) return false;
    const SowFrameHeader* h = (const SowFrameHeader*)f;
    const float l = (float)(x - h->hotX), top = (float)(y - h->hotY);
    Gfx::Draw(t, RECT{ v.ToScreenX(l), v.ToScreenY(top), v.ToScreenX(l + Gfx::Width(t)), v.ToScreenY(top + Gfx::Height(t)) },
              nullptr, tint);
    return true;
}

// Sprite icon of a type scaled to fit box; false if no sprite loaded
bool DrawTypeIcon(int type, int team, const RECT& box)
{
    struct Part { SowFrame f; int x, y; };
    Part parts[3];
    int n = 0, ox = 0, oy = 0, dy = 0;
    if (SowFrame f = BuildingPreviewSprite(type, team, &ox, &oy)) parts[n++] = { f, ox, oy };
    const int unitType = EditorIsBuilding(type) ? SentryTurretType(type, &dy) : type;
    UnitPreview p;
    if (unitType && GetUnitPreview(unitType, team, p)) {
        if (p.body) parts[n++] = { p.body, 16, dy * kEditorTilePx + 16 + p.bodyOffY };
        if (p.gun)  parts[n++] = { p.gun,  16, dy * kEditorTilePx + 16 + p.gunOffY };
    }
    // bounds of all parts in level pixels
    int l = INT_MAX, t = INT_MAX, r = INT_MIN, b = INT_MIN, drawn = 0;
    Gfx::Texture* tex[3] = {};
    for (int i = 0; i < n; ++i) {
        tex[i] = Gfx::SpriteTexture(parts[i].f);
        if (!tex[i]) continue;
        const SowFrameHeader* h = (const SowFrameHeader*)parts[i].f;
        parts[i].x -= h->hotX;
        parts[i].y -= h->hotY;
        l = min(l, parts[i].x); t = min(t, parts[i].y);
        r = max(r, parts[i].x + Gfx::Width(tex[i])); b = max(b, parts[i].y + Gfx::Height(tex[i]));
        ++drawn;
    }
    if (!drawn || r <= l || b <= t) return false;
    const float s = min((float)(box.right - box.left) / (r - l), (float)(box.bottom - box.top) / (b - t));
    const float cx = (box.left + box.right) / 2.f - (r - l) * s / 2.f, cy = (box.top + box.bottom) / 2.f - (b - t) * s / 2.f;
    for (int i = 0; i < n; ++i) {
        if (!tex[i]) continue;
        const float x0 = cx + (parts[i].x - l) * s, y0 = cy + (parts[i].y - t) * s;
        Gfx::Draw(tex[i], RECT{ (int)x0, (int)y0, (int)(x0 + Gfx::Width(tex[i]) * s), (int)(y0 + Gfx::Height(tex[i]) * s) });
    }
    return true;
}

// Building / sentry turret / unit sprites of a type placed at tile (x, y); false if none drawn
bool DrawTypeSprites(const EditorMapView& v, int type, int team, int x, int y, Gfx::Color tint)
{
    bool drawn = false;
    int ox = 0, oy = 0, dy = 0;
    if (SowFrame f = BuildingPreviewSprite(type, team, &ox, &oy))
        drawn |= DrawLevelSprite(v, f, x * kEditorTilePx + ox, y * kEditorTilePx + oy, tint);
    const int unitType = EditorIsBuilding(type) ? SentryTurretType(type, &dy) : type;
    UnitPreview p;
    if (unitType && GetUnitPreview(unitType, team, p)) {
        const int cx = x * kEditorTilePx + 16, cy = (y + dy) * kEditorTilePx + 16;
        drawn |= DrawLevelSprite(v, p.body, cx, cy + p.bodyOffY, tint);
        drawn |= DrawLevelSprite(v, p.gun, cx, cy + p.gunOffY, tint);
    }
    return drawn;
}

// Footprint cells filled, bounding box outlined, optional short name
void DrawFootprint(const EditorMapView& v, int type, int x, int y, Gfx::Color fill, Gfx::Color edge, bool label)
{
    const EditorFootprint f = EditorUnitFootprint(type);
    for (int dy = 0; dy < f.h; ++dy)
        for (int dx = 0; dx < f.w; ++dx)
            if (f.Covers(dx, dy)) Gfx::Fill(v.TileRect(x + dx, y + dy), fill);
    const RECT a = v.TileRect(x, y), b = v.TileRect(x + f.w - 1, y + f.h - 1);
    const RECT r = { a.left, a.top, b.right, b.bottom };
    Outline(r, edge);
    const int tilePx = (int)(v.zoom * kEditorTilePx);
    if (label && tilePx * f.w >= 24)
        Gfx::Text(SowTypeName(type).substr(0, f.w > 1 ? 12 : 4).c_str(), r, min(14, tilePx / 2),
                  RGB(255, 255, 255), DT_CENTER | DT_END_ELLIPSIS);
}

// Production slot icons in a row above the cursor, up to the first empty slot; locked ones half transparent
void DrawProductionIcons(const EditorMapView& v, const EditorUnit& u)
{
    const int kIcon = 48, kGap = 4, kAbove = 12, kBelow = 28;
    int n = 0;
    while (n < 5 && u.production[n].product > 0) ++n;
    if (!n) return;
    const int w = n * (kIcon + kGap) - kGap;
    const int left = max((int)v.area.left, min((int)v.area.right - w, g_mouse.x - w / 2));
    int top = g_mouse.y - kAbove - kIcon;
    if (top < v.area.top) top = g_mouse.y + kBelow;    // no room above
    for (int i = 0; i < n; ++i) {
        const EditorProduct& p = u.production[i];
        if (p.product >= (int)(sizeof g_spr_ikony / sizeof g_spr_ikony[0]) || !g_spr_ikony[p.product]) continue;
        Gfx::Texture* t = Gfx::SpriteTexture(g_spr_ikony[p.product]);
        if (!t) continue;
        const int tw = Gfx::Width(t), th = Gfx::Height(t);
        const float s = min(1.f, (float)kIcon / max(1, max(tw, th)));
        const int iw = (int)(tw * s), ih = (int)(th * s);
        const int x = left + i * (kIcon + kGap) + (kIcon - iw) / 2, y = top + (kIcon - ih) / 2;
        Gfx::Draw(t, RECT{ x, y, x + iw, y + ih }, nullptr, Gfx::Color{ 1, 1, 1, p.unlocked ? 1.f : 0.5f });
    }
}

// Gun range ring around a cell, same test as CMobileUnit target search
static void DrawRange(const EditorMapView& v, int type, int x, int y)
{
    // towers fire from their turret (see CBuilding sentry spawn)
    switch (type) {
    case 25: type = 0x6D; break;
    case 26: type = 0x6E; break;
    case 27: type = 0x6F; break;
    case 28: type = 0x70; ++y; break;
    case 29: type = 0x71; ++y; break;
    }
    int rMin, rMax;
    if (!GetUnitRange(type, rMin, rMax)) return;
    const int minD2 = rMin * rMin, maxD2 = rMax == 1 ? 2 : rMax * rMax;
    const Gfx::Color fill = Gfx::Rgba(230, 40, 40, 55);
    for (int dy = -rMax; dy <= rMax; ++dy)
        for (int dx = -rMax; dx <= rMax; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 >= minD2 && d2 <= maxD2) Gfx::Fill(v.TileRect(x + dx, y + dy), fill);
        }
}

// ---------------------------------------------------------------------------
// Units: place units / buildings by category, edit production and parameters
class CUnitsWindow : public CLevelEditorWindow
{
public:
    CUnitsWindow() : CLevelEditorWindow("Unit building") {}

    void OnClose() override { m_build = false; m_dragging = false; m_rDragging = false; m_confirmClear = false; }

protected:
    void OnGui() override
    {
        EditorLevel& L = g_editorLevel;
        const auto& cats = EditorUnitCategories();
        if (m_selected >= (int)L.units.size()) m_selected = -1;

        if (Button(m_build ? "Build mode  (RMB: stop, RMB drag: remove)" : "Build", 0, m_build)) m_build = !m_build;
        if (Button(m_confirmClear ? "Click again to remove all units" : "Remove all units", 0)) {
            if (m_confirmClear) { L.units.clear(); m_selected = -1; }
            m_confirmClear = !m_confirmClear;
        }
        if (!m_build) {
            Label("LMB: select / drag   RMB: delete", Dim);
            Heading("Selected");
            if (m_selected < 0) { Label("Nothing selected", Dim); return; }
            EditorUnit& u = L.units[m_selected];
            UnitParams(u, true);
            Space();
            if (Button("Delete unit")) { L.units.erase(L.units.begin() + m_selected); m_selected = -1; }
            return;
        }

        Label("LMB: place   Not on ground-blocked tiles", Dim);
        if (!cats.empty()) {
            std::vector<std::string> catNames;
            for (const auto& c : cats) catNames.push_back(c.name);
            if (Choice("Category", m_cat, catNames)) { m_type = 0; m_typeScroll = 0; }
            const std::vector<int>& types = cats[m_cat].types;
            const int team = m_template.team;
            ListBox(m_type, TypeNames(types), 6, m_typeScroll,
                    [&](int i, const RECT& box) { DrawTypeIcon(types[i], team, box); }, 44);
        }
        const int type = PaletteType();
        if (m_template.type != type) {                 // new type: drop products it can't make
            const int team = m_template.team;
            m_template = EditorUnit();
            m_template.type = type;
            m_template.team = team;
        }
        if (!type) return;
        Heading("New unit parameters");
        UnitParams(m_template, false);
    }

    void OnMapInput(const EditorMapView& v) override
    {
        EditorLevel& L = g_editorLevel;
        int tx, ty;
        if (!g_mouse.down) m_dragging = false;

        if (m_build) {
            // RMB click: leave build mode; RMB drag: remove units under the cursor
            if (g_mouse.rclicked) { m_rStartX = g_mouse.x; m_rStartY = g_mouse.y; m_rDragging = false; }
            if (g_mouse.rdown && (abs(g_mouse.x - m_rStartX) > 4 || abs(g_mouse.y - m_rStartY) > 4)) m_rDragging = true;
            if (m_rDragging && g_mouse.rdown && v.MouseTile(tx, ty)) {
                const int hit = UnitAt(tx, ty);
                if (hit >= 0) {
                    L.units.erase(L.units.begin() + hit);
                    if (m_selected == hit) m_selected = -1;
                    else if (m_selected > hit) --m_selected;
                }
            }
            if (g_mouse.rreleased) {
                if (!m_rDragging) m_build = false;
                m_rDragging = false;
                return;
            }
            if (g_mouse.clicked && v.MouseTile(tx, ty) && m_template.type && Fits(m_template.type, tx, ty, -1)) {
                EditorUnit u = m_template;
                u.tileX = tx;
                u.tileY = ty;
                L.units.push_back(u);
                m_selected = (int)L.units.size() - 1;
            }
            return;
        }

        if (!v.MouseTile(tx, ty)) return;
        const int hit = UnitAt(tx, ty);
        if (g_mouse.clicked) {
            m_selected = hit;
            if (hit >= 0) {
                m_dragging = true;
                m_grabX = tx - L.units[hit].tileX;
                m_grabY = ty - L.units[hit].tileY;
            }
        } else if (m_dragging && m_selected >= 0 && m_selected < (int)L.units.size()) {
            EditorUnit& u = L.units[m_selected];
            if (Fits(u.type, tx - m_grabX, ty - m_grabY, m_selected)) {
                u.tileX = tx - m_grabX;
                u.tileY = ty - m_grabY;
            }
        }

        if (g_mouse.rclicked && hit >= 0) {
            L.units.erase(L.units.begin() + hit);
            if (m_selected == hit) m_selected = -1;
            else if (m_selected > hit) --m_selected;
            m_dragging = false;
        }
    }

    void OnMapDraw(const EditorMapView& v) override
    {
        const EditorLevel& L = g_editorLevel;
        // units are drawn by EditorDrawUnits on every page; here only the selection
        if (m_selected >= 0 && m_selected < (int)L.units.size()) {
            const EditorUnit& u = L.units[m_selected];
            DrawRange(v, u.type, u.tileX, u.tileY);
            DrawFootprint(v, u.type, u.tileX, u.tileY, Gfx::Rgba(255, 255, 255, 50), Gfx::White, false);
        }

        // placement preview: sprite where it fits, red footprint where not
        int tx, ty;
        const int type = m_template.type;
        if (m_build && type && v.MouseTile(tx, ty)) {
            DrawRange(v, type, tx, ty);
            const bool drawn = DrawTypeSprites(v, type, m_template.team, tx, ty, Gfx::Color{ 1, 1, 1, 0.6f });
            if (!Fits(type, tx, ty, -1))
                DrawFootprint(v, type, tx, ty, Gfx::Rgba(230, 60, 60, 110), Gfx::Rgba(255, 80, 80, 200), false);
            else if (!drawn)
                DrawFootprint(v, type, tx, ty, Gfx::Rgba(0, 0, 0, 0), Gfx::Rgba(255, 255, 255, 160), true);
        }

        if (v.MouseTile(tx, ty)) {
            const int hover = UnitAt(tx, ty);
            if (hover >= 0) DrawProductionIcons(v, L.units[hover]);
        }
    }

private:
    // Parameters of a placed unit (showPlace) or of the build template
    void UnitParams(EditorUnit& u, bool showPlace)
    {
        const EditorLevel& L = g_editorLevel;
        const auto& cats = EditorUnitCategories();
        const EditorFootprint f = EditorUnitFootprint(u.type);
        const int c = CategoryOf(u.type);
        if (showPlace && c >= 0) {
            int t = IndexOf(cats[c].types, u.type);
            if (Choice("Type", t, TypeNames(cats[c].types))) u.type = cats[c].types[t];
        } else {
            Label(SowTypeName(u.type).c_str());
        }
        char size[32];
        snprintf(size, sizeof size, "Size: %d x %d tiles", f.w, f.h);
        Label(size, Dim);
        if (Choice("Team", u.team, kTeamNames)) u.health = u.team == 2 ? 49 : 100;   // neutral starts damaged
        if (showPlace) {
            IntField("Tile X", u.tileX, 0, max(0, L.tilesW - f.w));
            IntField("Tile Y", u.tileY, 0, max(0, L.tilesH - f.h));
        }
        IntField("Health %", u.health, 1, 100, 5);

        if (EditorIsBuilding(u.type)) Toggle("Shoots infiltrators", u.shootsInfiltrators);
        if (u.type < 100) return;
        Heading("Production");
        const std::vector<int>& allowed = EditorBuildingProducts(u.type);
        for (int i = 0; i < 5; ++i) {
            EditorProduct& p = u.production[i];
            // allowed products, plus the current one marked when not allowed (old files)
            std::vector<int> ids = allowed;
            std::vector<std::string> names = TypeNames(ids, "(empty)");
            if (p.product && IndexOf(ids, p.product) < 0) {
                ids.push_back(p.product);
                names.push_back(SowTypeName(p.product) + " (not allowed)");
            }
            if (ids.empty() && !p.product) {
                if (i == 0) Label("Produces nothing", Dim);
                break;
            }
            char label[16];
            snprintf(label, sizeof label, "Slot %d", i + 1);
            int idx = p.product ? IndexOf(ids, p.product) + 1 : 0;
            if (Choice(label, idx, names)) p.product = idx ? ids[idx - 1] : 0;
            if (!p.product) continue;
            Toggle("Unlocked", p.unlocked);
        }
    }

    int PaletteType() const
    {
        const auto& cats = EditorUnitCategories();
        if (m_cat < 0 || m_cat >= (int)cats.size()) return 0;
        const auto& types = cats[m_cat].types;
        return (m_type >= 0 && m_type < (int)types.size()) ? types[m_type] : 0;
    }

    static int CategoryOf(int type)
    {
        const auto& cats = EditorUnitCategories();
        for (int i = 0; i < (int)cats.size(); ++i)
            if (IndexOf(cats[i].types, type) >= 0) return i;
        return -1;
    }

    // unit whose footprint covers the tile (topmost first)
    static int UnitAt(int tx, int ty)
    {
        const auto& units = g_editorLevel.units;
        for (int i = (int)units.size() - 1; i >= 0; --i)
            if (EditorUnitFootprint(units[i].type).Covers(tx - units[i].tileX, ty - units[i].tileY)) return i;
        return -1;
    }

    // footprint inside the map, on ground tiles and over no other unit (ignore = unit index to skip)
    static bool Fits(int type, int x, int y, int ignore)
    {
        const EditorLevel& L = g_editorLevel;
        const EditorFootprint f = EditorUnitFootprint(type);
        if (x < 0 || y < 0 || x + f.w > L.tilesW || y + f.h > L.tilesH) return false;
        for (int dy = 0; dy < f.h; ++dy)
            for (int dx = 0; dx < f.w; ++dx) {
                if (!f.Covers(dx, dy)) continue;
                if (L.tiles[(size_t)(y + dy) * L.tilesW + x + dx] & MAPTILE_GROUND_BLOCKED) return false;
                const int hit = UnitAt(x + dx, y + dy);
                if (hit >= 0 && hit != ignore) return false;
            }
        return true;
    }

    EditorUnit m_template;                            // parameters for new units in build mode
    bool m_build = false, m_rDragging = false, m_confirmClear = false;
    int  m_rStartX = 0, m_rStartY = 0;
    int  m_cat = 0, m_type = 0, m_typeScroll = 0, m_selected = -1;
    int  m_grabX = 0, m_grabY = 0;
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
            if (LevelEditor_PickFile(false, "JPEG images (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0All files\0*.*\0", "jpg", path))
                m_status = LevelEditor_ImportMap(path.c_str(), error) ? "Imported " + path : "Error: " + error;
        }
        if (!m_status.empty()) Label(m_status.c_str(), Dim);
        Label("32 px per tile, the size sets the map size", Dim);

        Heading("Size");
        char line[64];
        snprintf(line, sizeof line, "Picture: %d x %d px", L.imageW, L.imageH);
        Label(line);
        snprintf(line, sizeof line, "Tiles: %d x %d", L.tilesW, L.tilesH);
        Label(line);
        IntField("Camera X", L.cameraX, 0, 1 << 20, 32);
        IntField("Camera Y", L.cameraY, 0, 1 << 20, 32);

        Heading("Level");
        if (Button(m_confirmNew ? "Click again to clear everything" : "New level")) {
            if (m_confirmNew) { LevelEditor_NewLevel(); m_status.clear(); }
            m_confirmNew = !m_confirmNew;
        }
    }

    void OnClose() override { m_confirmNew = false; }

private:
    std::string m_status;
    bool m_confirmNew = false;
};

// ---------------------------------------------------------------------------
// Colliders: paint the MAPTILE_* bits of the tile grid
class CCollidersWindow : public CLevelEditorWindow
{
public:
    CCollidersWindow() : CLevelEditorWindow("Colliders") {}

    bool ShowGrid() const override { return m_grid; }
    bool ShowColliders() const override { return true; }

protected:
    void OnGui() override
    {
        Heading("Layer");
        Choice("", m_layer, m_layerNames);
        Label("LMB: block   RMB: clear", Dim);
        IntField("Brush size", m_brush, 1, 15);
        Toggle("Show tile grid", m_grid);
        Toggle("Show colliders outside", g_editorLayers.collidersOutside);
        g_editorLayers.colliderBit = kBits[m_layer];
        Space();
        if (Button("Fill layer", ContentWidth() / 2 - 2)) SetAll(true);
        SameLine();
        if (Button("Clear layer")) SetAll(false);

        Heading("Autogenerate (ground blocked)");
        Label("Tiles near rock / tree colours get blocked", Dim);
        Slider("Sensitivity", m_sensitivity, 0, 100);
        if (Button("Autogenerate")) Autogenerate();
        if (!m_autoStatus.empty()) Label(m_autoStatus.c_str(), Dim);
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
        int tx, ty;
        if (v.MouseTile(tx, ty)) {
            const int r0 = (m_brush - 1) / 2;
            const RECT a = v.TileRect(tx - r0, ty - r0), b = v.TileRect(tx - r0 + m_brush - 1, ty - r0 + m_brush - 1);
            Outline(RECT{ a.left, a.top, b.right, b.bottom }, Gfx::White);
        }
    }

private:
    // Whole map walkable, then ground blocked where a tile's average colour (3x3 samples)
    // is near one of kBlockColors. Sensitivity = max RGB distance.
    void Autogenerate()
    {
        static const int kBlockColors[][3] = {
            { 0x00, 0x95, 0x13 }, { 0x41, 0xAD, 0x5F }, { 0x6D, 0x63, 0x5A },
            { 0x60, 0x57, 0x52 }, { 0x82, 0x79, 0x72 },
        };
        static const int kSamples[3] = { 5, 16, 26 };
        EditorLevel& L = g_editorLevel;
        std::vector<DWORD> px;
        int w = 0, h = 0;
        if (L.mapJpg.empty() || !DecodeJpegBgra(L.mapJpg.data(), (int)L.mapJpg.size(), px, w, h)) {
            m_autoStatus = "Import a map first";
            return;
        }
        const int maxDist2 = m_sensitivity * m_sensitivity;
        int blocked = 0;
        for (int ty = 0; ty < L.tilesH; ++ty)
            for (int tx = 0; tx < L.tilesW; ++tx) {
                int r = 0, g = 0, b = 0, n = 0;
                for (int sy : kSamples)
                    for (int sx : kSamples) {
                        const int x = tx * kEditorTilePx + sx, y = ty * kEditorTilePx + sy;
                        if (x >= w || y >= h) continue;
                        const DWORD c = px[(size_t)y * w + x];
                        r += (c >> 16) & 0xFF; g += (c >> 8) & 0xFF; b += c & 0xFF;
                        ++n;
                    }
                bool match = false;
                if (n) {
                    r /= n; g /= n; b /= n;
                    for (const auto& k : kBlockColors) {
                        const int dr = r - k[0], dg = g - k[1], db = b - k[2];
                        if (dr * dr + dg * dg + db * db <= maxDist2) { match = true; break; }
                    }
                }
                uint8_t& t = L.tiles[(size_t)ty * L.tilesW + tx];
                t = (uint8_t)(match ? (t | MAPTILE_GROUND_BLOCKED) : (t & ~MAPTILE_GROUND_BLOCKED));
                blocked += match;
            }
        char buf[64];
        snprintf(buf, sizeof buf, "Blocked %d of %d tiles", blocked, L.tilesW * L.tilesH);
        m_autoStatus = buf;
    }

    void SetAll(bool on)
    {
        const uint8_t bit = kBits[m_layer];
        for (uint8_t& t : g_editorLevel.tiles) t = (uint8_t)(on ? (t | bit) : (t & ~bit));
    }

    // fog and building handles aren't level data
    const uint8_t kBits[4] = { MAPTILE_GROUND_BLOCKED, MAPTILE_AIR_BLOCKED, MAPTILE_NO_LANDING, MAPTILE_NO_BUILD };
    const std::vector<std::string> m_layerNames = { "Ground blocked", "Air blocked", "No landing / AI placement",
                                                    "No sentry building" };
    int  m_layer = 0, m_brush = 1, m_sensitivity = 25;
    bool m_grid = true;
    std::string m_autoStatus;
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
        const int W = L.OverlayW(), H = L.OverlayH();
        for (int y = max(0, cy - r); y <= min(H - 1, cy + r); ++y)
            for (int x = max(0, cx - r); x <= min(W - 1, cx + r); ++x)
                if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r)
                    L.overlay[(size_t)y * W + x] = value;
        m_dirty = true;
    }

    void OnMapDraw(const EditorMapView& v) override
    {
        const EditorLevel& L = g_editorLevel;
        if (L.revision != m_revision) { m_revision = L.revision; m_dirty = true; }
        if (m_dirty || !Gfx::IsValid(m_tex)) RebuildPreview();

        const RECT img = { v.ToScreenX(0), v.ToScreenY(0), v.ToScreenX((float)L.OverlayW()), v.ToScreenY((float)L.OverlayH()) };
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
        const int w = L.OverlayW() / kStep, h = L.OverlayH() / kStep;
        std::vector<DWORD> px((size_t)w * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                px[(size_t)y * w + x] = L.overlay[(size_t)(y * kStep) * L.OverlayW() + x * kStep] ? 0xFFFFFFFFu : 0;
        m_tex = Gfx::CreateTextureBGRA(px.data(), w, h);
    }

    Gfx::Texture* m_tex = nullptr;
    int  m_radius = 32, m_revision = -1;
    bool m_maskOnly = false, m_dirty = true;
};

// ---------------------------------------------------------------------------
// Map objects: trees grown from painted masks, one mask per tree set
class CMapObjectsWindow : public CMaskEditorWindow
{
public:
    CMapObjectsWindow() : CMaskEditorWindow("Map objects") {}

    void OnMapDraw(const EditorMapView& v) override
    {
        CMaskEditorWindow::OnMapDraw(v);
        if (!m_preview || MaskOnly()) return;
        for (const MapTree& t : m_trees) {
            const RECT src = TreeRect(t.kind);
            const int w = src.right - src.left, h = src.bottom - src.top;
            const RECT r = { v.ToScreenX((float)(t.x - w / 2)), v.ToScreenY((float)(t.y - h)),
                             v.ToScreenX((float)(t.x - w / 2 + w)), v.ToScreenY((float)t.y) };
            if (r.right > v.area.left && r.left < v.area.right && r.bottom > v.area.top && r.top < v.area.bottom)
                Gfx::Draw(TreeTexture(), r, &src);
        }
    }

protected:
    void OnGui() override
    {
        EditorLevel& L = g_editorLevel;
        Heading("Trees");
        std::vector<std::string> sets;
        for (const TreeSet& s : kTreeSets) sets.push_back(s.title);
        Choice("Set", m_set, sets);
        TreeLayer& t = L.trees[m_set];
        MaskGui(t.mask, kTreeSets[m_set].color);

        Heading("Generation");
        IntField("Spacing px", t.spacing, kMinTreeSpacing, kMaxTreeSpacing, 4);
        IntField("Seed", t.seed, 1, 9999);
        Toggle("Show trees", m_preview);

        std::vector<unsigned> source;
        for (TreeLayer& layer : L.trees) {
            if (L.HasMap()) layer.mask.Fit(L.OverlayW(), L.OverlayH());
            source.insert(source.end(), { layer.mask.Stamp(), (unsigned)layer.spacing, (unsigned)layer.seed });
        }
        if (source != m_source) {
            m_source = source;
            m_trees = GrowTrees(L.trees);
            EditorBakeTrees(m_trees);
        }
        const TreeSet& set = kTreeSets[m_set];
        const int count = (int)std::count_if(m_trees.begin(), m_trees.end(), [&](const MapTree& tree) {
            return tree.kind >= set.firstKind && tree.kind < set.firstKind + set.kinds; });
        char line[64];
        snprintf(line, sizeof line, "%d trees, %d in all sets", count, (int)m_trees.size());
        Label(line, Dim);
    }

private:
    std::vector<MapTree> m_trees;
    std::vector<unsigned> m_source;                   // what m_trees was grown from
    int  m_set = 0;                                   // in kTreeSets
    bool m_preview = true;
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
        Toggle("Advancers disabled", t.advancersDisabled);
        Heading("Can build turrets");
        for (int i = 0; i < 5; ++i) Toggle(turrets[i], t.canBuild[i]);
        Heading("Starting aircraft");
        for (int i = 0; i < 5; ++i) IntField(aircraft[i], t.aircraft[i], 0, 99);
        Heading("Neutral team");
        Toggle("Neutral advancers disabled", g_editorLevel.neutralAdvancersDisabled);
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
    LevelEditor_AddWindow(new CMapObjectsWindow);
    LevelEditor_AddWindow(new CTimeLimitWindow);
    LevelEditor_AddWindow(new CTeamsWindow);
}

// ---- map layers drawn on every page ----
EditorMapLayers g_editorLayers;

void EditorDrawColliders(const EditorMapView& v, uint8_t bit)
{
    EditorLevel& L = g_editorLevel;
    int x0, y0, x1, y1;
    v.VisibleTiles(x0, y0, x1, y1);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            if (*L.Tile(x, y) & bit) Gfx::Fill(v.TileRect(x, y), Gfx::Rgba(230, 40, 40, 110));
}

void EditorDrawGrid(const EditorMapView& v) { DrawGrid(v); }

void EditorDrawUnits(const EditorMapView& v)
{
    const EditorLevel& L = g_editorLevel;
    // back to front by the footprint's bottom row
    std::vector<int> order(L.units.size());
    for (int i = 0; i < (int)order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return L.units[a].tileY + EditorUnitFootprint(L.units[a].type).h <
               L.units[b].tileY + EditorUnitFootprint(L.units[b].type).h;
    });
    for (int i : order) {
        const EditorUnit& u = L.units[i];
        if (!DrawTypeSprites(v, u.type, u.team, u.tileX, u.tileY, Gfx::White))
            DrawFootprint(v, u.type, u.tileX, u.tileY, TeamColor(u.team, 190), Gfx::Rgba(0, 0, 0, 200), true);
    }
}
