// LevelEditor.h - level editor screen (game state STATE_LEVEL_EDITOR, opened from the main menu).
// The editor shows a map view and a list of windows (CLevelEditorWindow); mods can add their own.
#pragma once
#include "UiWindow.h"
#include <cstdint>

static const int STATE_LEVEL_EDITOR = 31;
static const int kEditorTilePx = 32;                  // terrain pixels per tile

// Level being edited; exported later as .sowlvl (see SowLevel.h)
struct EditorProduct
{
    int  product = 0;                                 // type id, 0 = empty slot
    bool unlocked = true;
    int  maxUpgrades = 0;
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
    bool engineersDisabled = false;
    bool canBuild[5] = { true, true, true, true, true };   // cannon, antiair, plasma, rotary, defragmentator
    int  aircraft[5] = {};                                // fighters, bombers, triplers, carryalls, meteors
};

struct EditorLevel
{
    std::string name = "New level", author;
    std::vector<uint8_t> mapJpg;                      // terrain picture as imported
    int imageW = 0, imageH = 0;                       // terrain size in pixels
    int tilesW = 0, tilesH = 0;
    std::vector<uint8_t> tiles;                       // MAPTILE_* bits, row by row
    std::vector<uint8_t> overlay;                     // imageW * imageH, 1 = units hidden
    std::vector<EditorUnit> units;
    EditorTeam teams[2];                              // blue, green
    bool timeLimit = false;
    int  timeMinutes = 30;
    bool loseOnExpire = false;
    int  gameMode = 0;
    int  revision = 0;                                // bumped when the terrain is replaced

    bool HasMap() const { return tilesW > 0 && tilesH > 0; }
    uint8_t* Tile(int x, int y) { return (x >= 0 && y >= 0 && x < tilesW && y < tilesH) ? &tiles[y * tilesW + x] : nullptr; }
};
extern EditorLevel g_editorLevel;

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

// Editor window: panel UI plus optional drawing / input on the map view
class CLevelEditorWindow : public CUiWindow
{
public:
    using CUiWindow::CUiWindow;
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

void LevelEditor_StateHandler();
