// LevelEditor.cpp - level editor screen, see LevelEditor.h
#include "LevelEditor.h"
#include "TextUi.h"
#include "JpegLoader.h"
#include "CoreInit.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "SowGlobals.h"
#include "Building.h"
#include "ModLoader.h"
#include <cmath>
#include <cstring>
#include <cstdio>
#include <memory>

EditorLevel g_editorLevel;

using namespace UiStyle;

static const int kBarH = 44, kTabsW = 190, kPanelW = 380, kTabH = 34;
static const float kMinZoom = 0.02f, kMaxZoom = 4.f;

static std::vector<std::unique_ptr<CLevelEditorWindow>> s_windows;
static bool s_defaultsAdded = false;
static int  s_active = 0;
static int  s_tabScroll = 0;                          // first window shown in the list
static EditorMapView s_view;
static Gfx::Texture* s_mapTex;
static bool s_fitPending = true;                      // fit the view once the map area is known
static bool s_panning = false;
static int  s_lastMX = 0, s_lastMY = 0;

static std::string s_status;                         // top bar message
static int s_statusTicks = 0;

static void SetStatus(const std::string& text)
{
    s_status = text;
    s_statusTicks = 60 * 6;
}

// ---- unit types ----
std::vector<EditorUnitCategory>& EditorUnitCategories()
{
    static std::vector<EditorUnitCategory> s_categories = {
        { "Buildings", { 100, 101, 102, 103, 104, 105, 106, 107, 108 } },
        { "Towers",    { 25, 26, 27, 28, 29 } },
        { "Units",     { 7, 8, 9, 1, 2, 3, 4, 5, 6, 13, 14, 15, 10, 11, 12, 40, 41, 42, 43, 44, 45, 46 } },
    };
    return s_categories;
}

std::map<int, std::vector<int>>& EditorProductionTable()
{
    // tier 1 / 2 / 3: tank, antiair, artillery, special, flamer
    static std::map<int, std::vector<int>> s_table = {
        { 100, {} },                                                             // HQ
        { 101, { 7, 1, 4, 13, 10 } },                                            // small factory
        { 102, { 7, 1, 4, 13, 10, 8, 2, 5, 14, 11 } },                           // medium factory
        { 103, { 7, 1, 4, 13, 10, 8, 2, 5, 14, 11, 9, 3, 6, 15, 12 } },          // big factory
        { 104, { 32, 30, 33, 34, 31 } },                                         // radar: fighter, bomber, tripler, meteor, carryall
        { 105, { 16, 17, 18 } },                                                 // gold mine
        { 106, { 19, 20, 21 } },                                                 // research station
        { 107, { 22, 23, 24 } },                                                 // wind turbine
        { 108, { 41, 42, 43, 44, 45, 46 } },                                     // robot factory: 5 robots + NAB
    };
    return s_table;
}

const std::vector<int>& EditorBuildingProducts(int buildingType)
{
    static const std::vector<int> s_none;
    const auto& table = EditorProductionTable();
    const auto it = table.find(buildingType);
    return it != table.end() ? it->second : s_none;
}

int EditorMaxUpgrades(int buildingType)
{
    return buildingType == 102 ? 1 : buildingType == 103 ? 2 : 0;
}

bool EditorIsBuilding(int type)
{
    return BuildingFootprint(type, nullptr, nullptr) != nullptr;
}

EditorFootprint EditorUnitFootprint(int type)
{
    EditorFootprint f;
    int w = 1, h = 1;
    const char* mask = BuildingFootprint(type, &w, &h);
    if (mask && w > 0 && h > 0 && (int)strlen(mask) >= w * h) {
        f.w = w;
        f.h = h;
        f.mask = mask;
    }
    return f;
}

// ---- map view ----
RECT EditorMapView::TileRect(int tx, int ty) const
{
    return RECT{ ToScreenX((float)tx * kEditorTilePx), ToScreenY((float)ty * kEditorTilePx),
                 ToScreenX((float)(tx + 1) * kEditorTilePx), ToScreenY((float)(ty + 1) * kEditorTilePx) };
}

bool EditorMapView::MouseInside() const
{
    return TextUi_Hit(area, g_mouse.x, g_mouse.y);
}

bool EditorMapView::MouseTile(int& tx, int& ty) const
{
    if (!MouseInside()) return false;
    tx = (int)std::floor(ToLevelX(g_mouse.x) / kEditorTilePx);
    ty = (int)std::floor(ToLevelY(g_mouse.y) / kEditorTilePx);
    return tx >= 0 && ty >= 0 && tx < g_editorLevel.tilesW && ty < g_editorLevel.tilesH;
}

void EditorMapView::VisibleTiles(int& x0, int& y0, int& x1, int& y1) const
{
    x0 = max(0, (int)std::floor(ToLevelX(area.left) / kEditorTilePx));
    y0 = max(0, (int)std::floor(ToLevelY(area.top) / kEditorTilePx));
    x1 = min(g_editorLevel.tilesW, (int)std::floor(ToLevelX(area.right) / kEditorTilePx) + 1);
    y1 = min(g_editorLevel.tilesH, (int)std::floor(ToLevelY(area.bottom) / kEditorTilePx) + 1);
}

static void FitView()
{
    const EditorLevel& L = g_editorLevel;
    const float aw = (float)(s_view.area.right - s_view.area.left);
    const float ah = (float)(s_view.area.bottom - s_view.area.top);
    if (L.imageW <= 0 || L.imageH <= 0 || aw <= 0 || ah <= 0) return;
    s_view.zoom = max(kMinZoom, min(kMaxZoom, 0.95f * min(aw / L.imageW, ah / L.imageH)));
    s_view.originX = L.imageW / 2.f - aw / 2.f / s_view.zoom;
    s_view.originY = L.imageH / 2.f - ah / 2.f / s_view.zoom;
}

// ---- windows ----
void LevelEditor_AddWindow(CLevelEditorWindow* w)
{
    if (w) s_windows.emplace_back(w);
}

// Default windows first, then any added by mods before the editor opened
static void EnsureWindows()
{
    if (s_defaultsAdded) return;
    s_defaultsAdded = true;
    auto added = std::move(s_windows);
    s_windows.clear();
    RegisterDefaultEditorWindows();
    for (auto& w : added) s_windows.push_back(std::move(w));
}

static void SelectWindow(int i)
{
    if (i == s_active || i < 0 || i >= (int)s_windows.size()) return;
    s_windows[s_active]->OnClose();
    s_active = i;
    s_windows[s_active]->OnOpen();
}

// ---- level ----
void LevelEditor_NewLevel()
{
    const int revision = g_editorLevel.revision;
    g_editorLevel = EditorLevel();
    g_editorLevel.revision = revision + 1;
    Gfx::FreeTexture(s_mapTex);
    Mods_EditorLoad(nullptr);
}

void EditorResizeMap(EditorLevel& L, int tw, int th)
{
    if (tw == L.tilesW && th == L.tilesH) return;
    std::vector<uint8_t> tiles((size_t)tw * th, 0);
    for (int y = 0; y < min(th, L.tilesH); ++y)
        for (int x = 0; x < min(tw, L.tilesW); ++x)
            tiles[(size_t)y * tw + x] = L.tiles[(size_t)y * L.tilesW + x];
    std::vector<uint8_t> overlay((size_t)tw * th * kEditorTilePx * kEditorTilePx, 0);
    const int ow = tw * kEditorTilePx, oldW = L.OverlayW();
    if (!L.overlay.empty())
        for (int y = 0; y < min(th, L.tilesH) * kEditorTilePx; ++y)
            for (int x = 0; x < min(tw, L.tilesW) * kEditorTilePx; ++x)
                overlay[(size_t)y * ow + x] = L.overlay[(size_t)y * oldW + x];
    for (size_t i = L.units.size(); i-- > 0;) {
        const EditorFootprint f = EditorUnitFootprint(L.units[i].type);
        if (L.units[i].tileX + f.w > tw || L.units[i].tileY + f.h > th) L.units.erase(L.units.begin() + i);
    }
    L.tilesW = tw;
    L.tilesH = th;
    L.tiles = std::move(tiles);
    L.overlay = std::move(overlay);
}

bool LevelEditor_ImportMap(const char* path, std::string& error)
{
    std::vector<uint8_t> bytes;
    FILE* f = nullptr;
    if (!(f = SowFopen(path, "rb"))) { error = "Cannot open the file"; return false; }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size > 0) {
        bytes.resize(size);
        if (fread(bytes.data(), 1, size, f) != (size_t)size) bytes.clear();
    }
    fclose(f);

    std::vector<DWORD> px;
    int w = 0, h = 0;
    if (bytes.empty() || !DecodeJpegBgra(bytes.data(), (int)bytes.size(), px, w, h)) {
        error = "Not a valid JPEG image";
        return false;
    }
    if (w < kEditorTilePx || h < kEditorTilePx || w > 16384 || h > 16384) {
        error = "Image must be 32 to 16384 px wide and high";
        return false;
    }

    EditorLevel& L = g_editorLevel;
    EditorResizeMap(L, (w + kEditorTilePx - 1) / kEditorTilePx, (h + kEditorTilePx - 1) / kEditorTilePx);
    L.mapJpg = std::move(bytes);
    L.imageW = w;
    L.imageH = h;
    ++L.revision;

    Gfx::FreeTexture(s_mapTex);
    s_mapTex = Gfx::CreateTextureBGRA(px.data(), w, h);
    FitView();
    return true;
}

void LevelEditor_LevelLoaded()
{
    ++g_editorLevel.revision;
    g_editorLevel.bakedTrees = GrowTrees(g_editorLevel.trees);   // saved levels are baked already
    Gfx::FreeTexture(s_mapTex);
    s_fitPending = true;
}

// Terrain texture, rebuilt from the JPEG after a device reset or on return to the editor
static void EnsureMapTexture()
{
    const EditorLevel& L = g_editorLevel;
    if (L.mapJpg.empty() || Gfx::IsValid(s_mapTex)) return;
    Gfx::FreeTexture(s_mapTex);
    std::vector<DWORD> px;
    int w = 0, h = 0;
    if (DecodeJpegBgra(L.mapJpg.data(), (int)L.mapJpg.size(), px, w, h))
        s_mapTex = Gfx::CreateTextureBGRA(px.data(), w, h);
}

// ---- frame ----
static bool KeyDown(BYTE dik) { return (g_keys[dik] & 0x80) != 0; }

static bool BarButton(const RECT& r, const char* text, int font = Font, DWORD color = Text)
{
    const bool hover = TextUi_Hit(r, g_mouse.x, g_mouse.y);
    TextUi_Box(r, hover ? Hover : Widget, Edge);
    Gfx::Text(text, r, font, color, DT_CENTER);
    return hover && g_mouse.clicked;
}

static void UpdateMapView(CLevelEditorWindow* win)
{
    const int mx = g_mouse.x, my = g_mouse.y;
    const bool inside = s_view.MouseInside();

    // wheel: zoom around the cursor
    if (inside && g_mouse.wheel) {
        const float lx = s_view.ToLevelX(mx), ly = s_view.ToLevelY(my);
        s_view.zoom = max(kMinZoom, min(kMaxZoom, s_view.zoom * std::pow(1.25f, (float)g_mouse.wheel)));
        s_view.originX = lx - (mx - s_view.area.left) / s_view.zoom;
        s_view.originY = ly - (my - s_view.area.top) / s_view.zoom;
    }

    // arrows: pan
    const float step = UiWindow_Typing() ? 0.f : 900.f * max(0, g_ticks) / 60.f / s_view.zoom;
    if (KeyDown(DIK_LEFT))  s_view.originX -= step;
    if (KeyDown(DIK_RIGHT)) s_view.originX += step;
    if (KeyDown(DIK_UP))    s_view.originY -= step;
    if (KeyDown(DIK_DOWN))  s_view.originY += step;

    // space + left drag: pan
    const bool space = KeyDown(DIK_SPACE);
    if (space && inside && g_mouse.clicked) s_panning = true;
    if (!g_mouse.down) s_panning = false;
    if (s_panning) {
        s_view.originX -= (mx - s_lastMX) / s_view.zoom;
        s_view.originY -= (my - s_lastMY) / s_view.zoom;
    }
    s_lastMX = mx;
    s_lastMY = my;

    if (inside && !space && !s_panning && g_editorLevel.HasMap()) win->OnMapInput(s_view);
}

static void DrawMapView(CLevelEditorWindow* win)
{
    const EditorLevel& L = g_editorLevel;
    const RECT& a = s_view.area;
    if (!L.HasMap()) {
        Gfx::Text("No map yet: open the Map window and import a .jpg", a, Font + 2, Dim, DT_CENTER);
        return;
    }
    const RECT img = { s_view.ToScreenX(0), s_view.ToScreenY(0),
                       s_view.ToScreenX((float)L.imageW), s_view.ToScreenY((float)L.imageH) };
    EnsureMapTexture();
    if (Gfx::IsValid(s_mapTex)) Gfx::Draw(s_mapTex, img);
    if (win->ShowColliders()) EditorDrawColliders(s_view, g_editorLayers.colliderBit);
    if (win->ShowGrid()) EditorDrawGrid(s_view);
    EditorDrawUnits(s_view);
    win->OnMapDraw(s_view);

    // status line
    char line[160];
    int tx = 0, ty = 0, n = 0;
    if (s_view.MouseTile(tx, ty)) n = snprintf(line, sizeof line, "Tile %d, %d    ", tx, ty);
    snprintf(line + n, sizeof line - n, "Zoom %d%%    Wheel: zoom   Arrows / Space+drag: pan",
              (int)(s_view.zoom * 100 + 0.5f));
    const RECT status = { a.left, a.bottom - 24, a.right, a.bottom };
    Gfx::Fill(status, Gfx::Rgba(0x11, 0x11, 0x11, 200));
    Gfx::Text(line, RECT{ status.left + Pad, status.top, status.right, status.bottom }, Font - 2, Dim, DT_LEFT);
}

static void Leave()
{
    if (!s_windows.empty()) s_windows[s_active]->OnClose();
    Gfx::FreeTexture(s_mapTex);
    s_fitPending = true;
    SetGameState(28);
}

// Esc that cancelled a typed number must not also leave the editor
static bool s_escEaten = false;

void LevelEditor_Char(unsigned ch)
{
    if (UiWindow_Char(ch) && ch == 0x1B) s_escEaten = true;
}

void LevelEditor_StateHandler()
{
    if (g_49FBAC) {                                    // first frame
        g_49FBAC = false;
        if (!theApp.GetGameFrame()->UpdateRenderSize()) return;
        SetFrameEvent();
        EnsureWindows();
        if (s_windows.empty()) { SetGameState(28); return; }
        s_active = max(0, min((int)s_windows.size() - 1, s_active));
        s_windows[s_active]->OnOpen();
    }

    const RECT full  = { 0, 0, g_screenW, g_screenH };
    const RECT bar   = { 0, 0, g_screenW, kBarH };
    const RECT tabs  = { 0, kBarH, kTabsW, g_screenH };
    const RECT panel = { g_screenW - kPanelW, kBarH, g_screenW, g_screenH };
    s_view.area = { kTabsW, kBarH, g_screenW - kPanelW, g_screenH };
    if (s_fitPending) { s_fitPending = false; FitView(); }

    CLevelEditorWindow* win = s_windows[s_active].get();
    Gfx::Fill(full, Gfx::Rgba(0x11, 0x11, 0x11), Gfx::BLEND_OPAQUE);
    UpdateMapView(win);
    DrawMapView(win);

    // panels on top of the map
    TextUi_Box(bar, Panel, Edge);
    char title[300];
    snprintf(title, sizeof title, "LEVEL EDITOR  -  %s", g_editorLevel.name.c_str());
    Gfx::Text(title, RECT{ Pad * 2, 0, g_screenW / 3, kBarH }, Font + 3, Accent, DT_LEFT | DT_END_ELLIPSIS);
    const int bw = 150, bh = kBarH - 12;
    const RECT backBtn   = TextUi_Rect(g_screenW - Pad - bw, 6, bw, bh);
    const RECT exportBtn = TextUi_Rect(backBtn.left - Pad - bw, 6, bw, bh);
    const int sw = 90, sh = bh - 8;                    // small button
    const RECT edtBtn    = TextUi_Rect(exportBtn.left - Pad - sw, 10, sw, sh);
    const RECT importBtn = TextUi_Rect(edtBtn.left - Pad - bw, 6, bw, bh);
    static const char kFilter[] = "OpenSOW level (*.sowlvl)\0*.sowlvl\0All files\0*.*\0";
    static const char kImportFilter[] = "Levels (*.sowlvl;*.edt;*.map;*.srf;*.tmi;*.til)\0*.sowlvl;*.edt;*.map;*.srf;*.tmi;*.til\0"
                                        "OpenSOW level (*.sowlvl)\0*.sowlvl\0"
                                        "Original level parts (*.edt;*.map;*.srf;*.tmi;*.til)\0*.edt;*.map;*.srf;*.tmi;*.til\0"
                                        "All files\0*.*\0";
    static const char kEdtFilter[] = "Original level (*.edt)\0*.edt\0";
    std::string path, error, warning;
    if (BarButton(importBtn, "Import level") && LevelEditor_PickFile(false, kImportFilter, "sowlvl", path)) {
        const size_t dot = path.find_last_of('.');
        const bool sowlvl = dot != std::string::npos && _stricmp(path.c_str() + dot, ".sowlvl") == 0;
        std::string found;
        if (sowlvl) SetStatus(LevelEditor_LoadFile(path.c_str(), error) ? "Loaded " + path : "Import failed: " + error);
        else SetStatus(LevelEditor_ImportOriginal(path, error, found) ? "Imported " + found + ": " + path
                                                                      : "Import failed: " + error);
    }
    if (BarButton(exportBtn, "Export .sowlvl") && LevelEditor_PickFile(true, kFilter, "sowlvl", path))
        SetStatus(LevelEditor_SaveFile(path.c_str(), error) ? "Saved " + path : "Export failed: " + error);
    if (BarButton(edtBtn, "Export .edt", Font - 2, Dim) && LevelEditor_PickFile(true, kEdtFilter, "edt", path)) {
        if (!LevelEditor_ExportOriginal(path, error, warning)) SetStatus("Export failed: " + error);
        else SetStatus(warning.empty() ? "Saved .edt .map .tmi .til .srf: " + path : "Saved, but " + warning);
    }
    const bool leave = BarButton(backBtn, "Back to menu");
    if (s_statusTicks > 0) {
        s_statusTicks -= max(0, g_ticks);
        Gfx::Text(s_status.c_str(), RECT{ g_screenW / 3, 0, importBtn.left - Pad, kBarH }, Font, Dim,
                  DT_RIGHT | DT_END_ELLIPSIS);
    }

    TextUi_Box(tabs, Panel, Edge);
    const int count = (int)s_windows.size(), rows = max(1, (g_screenH - kBarH - Pad) / (kTabH + 4));
    if (g_mouse.wheel && TextUi_Hit(tabs, g_mouse.x, g_mouse.y)) s_tabScroll -= g_mouse.wheel;
    s_tabScroll = max(0, min(count - rows, s_tabScroll));
    if (count > rows) {                                // scroll bar
        const int h = g_screenH - kBarH - 2, thumbH = h * rows / count;
        const int y = kBarH + 1 + (h - thumbH) * s_tabScroll / (count - rows);
        Gfx::Fill(RECT{ kTabsW - 5, y, kTabsW - 1, y + thumbH }, Gfx::Rgb(Dim));
    }
    for (int i = s_tabScroll; i < min(count, s_tabScroll + rows); ++i) {
        const RECT r = TextUi_Rect(Pad, kBarH + Pad + (i - s_tabScroll) * (kTabH + 4), kTabsW - 2 * Pad, kTabH);
        const bool hover = TextUi_Hit(r, g_mouse.x, g_mouse.y);
        TextUi_Box(r, i == s_active ? Active : hover ? Hover : Widget, Edge);
        Gfx::Text(s_windows[i]->Title(), RECT{ r.left + Pad, r.top, r.right - 4, r.bottom },
                  Font, Text, DT_LEFT | DT_END_ELLIPSIS);
        if (hover && g_mouse.clicked) SelectWindow(i);
    }

    s_windows[s_active]->Run(panel);

    if (!KeyDown(DIK_ESCAPE)) s_escEaten = false;
    if (leave || (KeyDown(DIK_ESCAPE) && !s_escEaten && !UiWindow_Typing())) Leave();
    UiWindow_NewFrame();
}
