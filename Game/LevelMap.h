// LevelMap.h – the level map object and the level loader.
//
// Level files in data\levels\ (NN = GetMapName(land), "m00".."m30"):
//   mNN.map   CArchive of CLevelMap, see below
//   mNN.tmi   depth-tile index per 32x32 cell
//   mNN.srf   the whole terrain as one JPEG, 32 px per cell (high detail)
//   mNN.srfa  the same at half size, stretched 2x when drawn (low detail)
//   mNN.til   .tsp frames of the depth tiles (up to 2000), stamped into the depth mask
//   mNN.edt   the mission script (CArchive) – not decoded yet
//
// .map layout (all little endian):
//   CString "VER7" (BYTE length + chars), must equal the string
//   int viewX, viewY            start camera of player 0 (pixels)
//   int w, h                    size in 32x32 cells (at most 128x128)
//   w*h cells, x outer, y inner, 17 bytes each:
//     WORD  id        (x << 8) | y
//     DWORD ground    0 or 0x00FFFFFD  (copied into the ground occupancy grids)
//     DWORD air       0 or 0x00FFFFFD  (copied into the air occupancy grids)
//     BYTE  b0, b1, b2
//     DWORD d3
//   BYTE  hasPlayers            1: int count + per player {BYTE on, int x8, x14, x54, x48, x60, x6C}
//   int   objectCount           then objectCount x CMapObject (0x20 bytes)
//   (all shipped maps have hasPlayers = 0 and objectCount = 0)
#pragma once
#include "SowCommon.h"
#include "Sprites.h"
#include <vector>

enum { MAP_MAX = 128, MAP_CELL = 32, MAX_TILES = MAP_MAX * MAP_MAX };   // originally 2000 tiles

class CLevelMap                                        // CObject, CRuntimeClass
{
public:
    CLevelMap();

    // Serialize (only the loading side is used by the game)
    bool Load(SowArchive& ar);
    // open a .map file and Serialize it
    bool LoadMap(const std::string& path);
    // read the .tmi depth-tile index
    bool LoadTmi(const std::string& path);
    // Map from a .sowlvl mapTiles block (MAPTILE_* bits, row by row)
    bool LoadTiles(int w, int h, int camX, int camY, const std::vector<uint8_t>& tiles);
    // free the map objects
    void FreeObjects();

    // ScrollBy(dx, dy, player)  (the original adds the delta twice)
    bool ScrollBy(int dx, int dy, int player);
    // ScrollTo(x, y, player)
    bool ScrollTo(int x, int y, int player);
    // SetHome(x, y, player): the view centred on (x, y), clamped
    // stored as the player's home view (+0x04 on, +0x08 x, +0x14 y)
    void SetHome(int x, int y, int player);
    // Camera shake: n/2 random kicks for every player, strength by distance from (x, y)
    void StartShake(int n, int x, int y);
    // One shake step per game tick (kick, then undo kicks one by one)
    void UpdateShake(int player);
    // Draw: background + depth tiles when the view moved
    void Draw();

    // m_maxScrollX/Y from the map and the view size
    void UpdateScrollLimits();
    // rebuild the 7 occupancy grids from the map layers
    void BuildGrids();

    BYTE  m_playerOn[3];                               // +0x04  home view set
    int   m_p08[3];                                    // +0x08  home view x
    int   m_p14[3];                                    // +0x14  home view y
    int   m_viewX[3];                                  // +0x20
    int   m_viewY[3];                                  // +0x2C
    int   m_maxScrollX;                                // +0x38  w*32 - screenW
    int   m_maxScrollY;                                // +0x3C  h*32 - screenH
    int   m_w;                                         // +0x40
    int   m_h;                                         // +0x44
    int   m_p48[3], m_p54[3], m_p60[3], m_p6C[3];      // +0x48 .. +0x74  shake: step, kicks left, source x/y
    std::vector<POINT> m_shakeKicks[3];                // shake kicks done, undone later
    int   m_dirty;                                     // +0xB4  >0: redraw the background
    int   m_objectCount;                               // +0xC0  (array +0xBC, not reconstructed)

    WORD  m_id    [MAP_MAX][MAP_MAX];                  // +0x000CC
    DWORD m_ground[MAP_MAX][MAP_MAX];                  // +0x080CC
    DWORD m_air   [MAP_MAX][MAP_MAX];                  // +0x180CC
    BYTE  m_b0    [MAP_MAX][MAP_MAX];                  // +0x280CC
    BYTE  m_b1    [MAP_MAX][MAP_MAX];                  // +0x2C0CC
    BYTE  m_b2    [MAP_MAX][MAP_MAX];                  // +0x300CC
    DWORD m_d3    [MAP_MAX][MAP_MAX];                  // +0x340CC
    WORD  m_tile  [MAP_MAX][MAP_MAX];                  // +0x440CC  (.tmi)
};

extern CLevelMap g_Map;

// In-game zoom (GPU only): screen px per world px, ZOOM_MIN .. ZOOM_MAX
const float ZOOM_MIN = 0.5f, ZOOM_MAX = 3.f;
extern float g_zoom;
int  ViewW();                                          // visible world size
int  ViewH();
int  MouseWorldX();                                    // world point under the cursor
int  MouseWorldY();
// Zoom by wheel notches, keeping the world point under (sx, sy) in place
void ZoomView(int notches, int sx, int sy, int player);
// World draws between these are scaled; g_screenW/H are the view size meanwhile
void BeginWorldView();
void EndWorldView();
extern int  g_mapW, g_mapH;
extern int  g_lastLevel;                               // land whose gfx are loaded
extern SowSurface* g_pLevelPic;               // .srf / .srfa
extern SowFrame g_tilFrames[MAX_TILES];
extern int  g_tilCount;
extern BYTE g_depthStamp;
extern BYTE g_depthStamp2;

// Occupancy grids built by BuildGrids (copies of the ground / air layer + units)
extern DWORD g_gridGround0[MAP_MAX * MAP_MAX];
extern DWORD g_gridGround1[MAP_MAX * MAP_MAX];
extern DWORD g_gridGround2[MAP_MAX * MAP_MAX];
extern DWORD g_gridGround3[MAP_MAX * MAP_MAX];
extern DWORD g_gridAir0   [MAP_MAX * MAP_MAX];
extern DWORD g_gridAir1   [MAP_MAX * MAP_MAX];
extern DWORD g_gridAir2   [MAP_MAX * MAP_MAX];

// LoadLevel(land, saveName): script, map, gfx
bool LoadLevel(int land, const std::string& saveName);
// LoadLevelGfx(name): .tmi, .srf/.srfa, .til
bool LoadLevelGfx(const std::string& name);
// Custom level gfx: terrain JPEG + overlay mask (1 byte per pixel, 1 = units hidden) as depth tiles
bool LoadLevelGfxFromMemory(const std::vector<uint8_t>& jpg, const std::vector<uint8_t>& overlay, int overlayW, int overlayH);
// stamp a depth tile into g_pScreenBuf2 (value g_depthStamp)
void StampDepthTile(int x, int y, SowFrame f);
// clear a frame's pixels from the depth / shadow mask
void EraseDepthTile(int x, int y, SowFrame f);
// stamp a shadow frame into the shadow mask (g_pScreenBuf1, g_depthStamp2)
void StampShadowTile(int x, int y, SowFrame f);
void EraseShadowTile(int x, int y, SowFrame f);
