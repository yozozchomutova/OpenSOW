// LevelEditor.h - level editor screen (game state STATE_LEVEL_EDITOR, opened from the main menu).
// The editor shows a map view and a list of windows (CLevelEditorWindow); mods can add their own.
#pragma once
#include "UiWindow.h"
#include "BinJson.h"
#include <cstdint>
#include <map>

static const int STATE_LEVEL_EDITOR = 31;
static const int kEditorTilePx = 32;                  // terrain pixels per tile

// Level being edited, saved as .sowlvl (see SowLevel.h, LevelEditorIO.cpp)
struct EditorProduct
{
    int  product = 0;                                 // type id, 0 = empty slot
    bool unlocked = true;
};

struct EditorUnit
{
    int  type = 0, team = 0, tileX = 0, tileY = 0;
    int  health = 100;                                // percent
    bool shootsInfiltrators = false;
    EditorProduct production[5];
};

struct EditorTeam
{
    int  credits = 5000, researchPoints = 0, upgradeRate = 100;
    bool advancersDisabled = false;
    bool canBuild[5] = { true, true, true, true, true };   // cannon, antiair, plasma, rotary, defragmentator
    int  aircraft[5] = {};                                // fighters, bombers, triplers, carryalls, meteors
};

struct EditorLevel
{
    std::string name = "New level", author;
    int difficulty = 0;                               // 0 = not set
    std::vector<uint8_t> mapJpg;                      // terrain picture as imported
    int imageW = 0, imageH = 0;                       // terrain size in pixels
    int tilesW = 0, tilesH = 0;
    int cameraX = 0, cameraY = 0;                     // start camera (mapTiles cameraX / cameraY)
    std::vector<uint8_t> tiles;                       // MAPTILE_* bits, row by row
    std::vector<uint8_t> overlay;                     // OverlayW() * OverlayH(), 1 = units hidden
    std::vector<EditorUnit> units;
    EditorTeam teams[2];                              // blue, green
    bool timeLimit = false;
    int  timeMinutes = 30;
    bool loseOnExpire = false;
    int  gameMode = 0;
    int  revision = 0;                                // bumped when the terrain is replaced
    std::vector<BinJson> extraBlocks;                 // unknown level_data blocks, saved back as they were

    bool HasMap() const { return tilesW > 0 && tilesH > 0; }
    int  OverlayW() const { return tilesW * kEditorTilePx; }
    int  OverlayH() const { return tilesH * kEditorTilePx; }
    uint8_t* Tile(int x, int y) { return (x >= 0 && y >= 0 && x < tilesW && y < tilesH) ? &tiles[y * tilesW + x] : nullptr; }
};
extern EditorLevel g_editorLevel;

// Placeable types grouped for the unit list. Mods: push_back own categories.
struct EditorUnitCategory
{
    std::string name;
    std::vector<int> types;
};
std::vector<EditorUnitCategory>& EditorUnitCategories();

// Footprint of a type in tiles (1 x 1 for mobile units); mask row = y, '1' = occupied
struct EditorFootprint
{
    int w = 1, h = 1;
    std::string mask = "1";
    bool Covers(int dx, int dy) const { return dx >= 0 && dy >= 0 && dx < w && dy < h && mask[dy * w + dx] == '1'; }
};
EditorFootprint EditorUnitFootprint(int type);

// Products a building type may produce, in list order. Mods: edit the table; missing type = nothing.
std::map<int, std::vector<int>>& EditorProductionTable();
const std::vector<int>& EditorBuildingProducts(int buildingType);
bool EditorIsBuilding(int type);
int  EditorMaxUpgrades(int buildingType);           // medium factory 1, large factory 2, else 0

// Map view: pan / zoom over the terrain, level pixels <-> screen
struct EditorMapView
{
    RECT  area = {};                                  // on screen
    float zoom = 0.25f;                               // screen px per level px
    float originX = 0, originY = 0;                   // level px at area top-left

    int  ToScreenX(float px) const { return area.left + (int)((px - originX) * zoom); }
    int  ToScreenY(float py) const { return area.top + (int)((py - originY) * zoom); }
    float ToLevelX(int sx) const { return originX + (sx - area.left) / zoom; }
    float ToLevelY(int sy) const { return originY + (sy - area.top) / zoom; }
    RECT TileRect(int tx, int ty) const;
    bool MouseInside() const;
    bool MouseTile(int& tx, int& ty) const;           // false outside the map
    void VisibleTiles(int& x0, int& y0, int& x1, int& y1) const;   // [x0, x1) x [y0, y1)
};

// Map layers drawn on every page (LevelEditorWindows.cpp)
struct EditorMapLayers
{
    bool    collidersOutside = false;                 // colliders shown on other pages too
    uint8_t colliderBit = 0x01;                       // layer shown (MAPTILE_*)
};
extern EditorMapLayers g_editorLayers;
void EditorDrawColliders(const EditorMapView& v, uint8_t bit);
void EditorDrawGrid(const EditorMapView& v);
void EditorDrawUnits(const EditorMapView& v);

// Editor window: panel UI plus optional drawing / input on the map view
class CLevelEditorWindow : public CUiWindow
{
public:
    using CUiWindow::CUiWindow;
    virtual bool ShowGrid() const { return true; }
    virtual bool ShowColliders() const { return g_editorLayers.collidersOutside; }
    virtual void OnMapDraw(const EditorMapView&) {}
    virtual void OnMapInput(const EditorMapView&) {}   // mouse is over the map
};

// Window list. Mods: add windows in RegisterDefaultEditorWindows (LevelEditorWindows.cpp)
// or call LevelEditor_AddWindow from their own code; the editor owns them.
void LevelEditor_AddWindow(CLevelEditorWindow* w);
void RegisterDefaultEditorWindows();

// Terrain picture
bool LevelEditor_ImportMap(const char* path, std::string& error);
void LevelEditor_NewLevel();
void LevelEditor_LevelLoaded();                       // after g_editorLevel was replaced

// .sowlvl files (LevelEditorIO.cpp)
void EditorLevelToSowLevel(const EditorLevel& level, BinJson& out);
bool EditorLevelFromSowLevel(const BinJson& in, EditorLevel& level, std::string& error);
bool LevelEditor_SaveFile(const char* path, std::string& error);
bool LevelEditor_LoadFile(const char* path, std::string& error);
// Open / save file dialog; filter as for OPENFILENAME ("Name\0*.ext\0")
bool LevelEditor_PickFile(bool save, const char* filter, const char* defExt, std::string& path);

void LevelEditor_StateHandler();
void LevelEditor_Char(unsigned ch);                   // typed character
