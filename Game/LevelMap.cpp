// LevelMap.cpp – the level map object and the level loader
// LoadLevel LoadLevelGfx
// CLevelMap::LoadMap CLevelMap::Serialize
// CLevelMap::LoadTmi CLevelMap::FreeObjects
// ScrollBy ScrollTo
// CLevelMap::Draw StampDepthTile
// grids
#include "LevelMap.h"
#include "OpenData.h"
#include "InGameUI.h"
#include "SowGlobals.h"
#include "CoreInit.h"
#include "JpegLoader.h"
#include "LoadMission.h"
#include "Script.h"
#include "SaveArchive.h"
#include "SowLevel.h"
#include "Renderer.h"
#include "Surface.h"
#include <map>

CLevelMap g_Map;
int  g_mapW, g_mapH;
int  g_lastLevel = -1;
SowSurface* g_pLevelPic = NULL;
SowFrame g_tilFrames[MAX_TILES];
static BYTE* s_tilData = NULL;                         // the .til file block
int  g_tilCount;
BYTE g_depthStamp;
BYTE g_depthStamp2;

DWORD g_gridGround0[MAP_MAX * MAP_MAX];
DWORD g_gridGround1[MAP_MAX * MAP_MAX];
DWORD g_gridGround2[MAP_MAX * MAP_MAX];
DWORD g_gridGround3[MAP_MAX * MAP_MAX];
DWORD g_gridAir0   [MAP_MAX * MAP_MAX];
DWORD g_gridAir1   [MAP_MAX * MAP_MAX];
DWORD g_gridAir2   [MAP_MAX * MAP_MAX];
static int g_gridDirty[7];

// fopen(path, mode) (the original falls back to the CD copy)
static FILE* OpenDataFile(const std::string& pathIn, const char* mode)
{
    return SowFopen(ResolveDataPath(pathIn), mode);       // NOT original: OpenSOWData
}

static const char kMapVersion[] = "VER7";              // (a CString set at startup)

CLevelMap::CLevelMap()
{
    memset(m_playerOn, 0, sizeof m_playerOn);
    memset(m_p08, 0, sizeof m_p08); memset(m_p14, 0, sizeof m_p14);
    memset(m_viewX, 0, sizeof m_viewX); memset(m_viewY, 0, sizeof m_viewY);
    m_maxScrollX = m_maxScrollY = 0;
    m_w = m_h = 0;
    m_dirty = 0;
    m_objectCount = 0;
}

// ===========================================================================
// Serialize – loading side
// ===========================================================================
bool CLevelMap::Load(SowArchive& ar)
{
    std::string ver;
    ar >> ver;
    if (ver != kMapVersion) {                          // _mbscmp
        SowMessageBox("Wrong map version!!!");
        throw ArchiveError("Wrong map version.");
    }
    for (int i = 0; i < 3; ++i) { m_viewX[i] = 0; m_viewY[i] = 0; }  // the loop
    ar >> m_viewX[0];                                  // +0x20
    ar >> m_viewY[0];                                  // +0x2C
    ar >> m_w;                                         // +0x40
    ar >> m_h;                                         // +0x44
    if (m_w > MAP_MAX || m_h > MAP_MAX || m_w < 0 || m_h < 0)   // NOT original: guard
        throw ArchiveError("Invalid archive format.");
    UpdateScrollLimits();

    for (int y = 0; y < m_h; ++y)                      // outer: h, inner: w (x major in memory)
        for (int x = 0; x < m_w; ++x) {
            ar >> m_id[x][y];
            ar >> m_ground[x][y];
            ar >> m_air[x][y];
            ar >> m_b0[x][y];
            ar >> m_b1[x][y];
            ar >> m_b2[x][y];
            ar >> m_d3[x][y];
        }

    BuildGrids();

    BYTE hasPlayers;
    ar >> hasPlayers;
    if (hasPlayers == 1) {
        int n; ar >> n;
        for (int i = 0; i < n && i < 3; ++i) {         // the original writes past [2] if n > 3
            BYTE on; ar >> on;
            m_playerOn[i] = on != 0;                   // +0x04
            ar >> m_p08[i];                            // +0x08
            ar >> m_p14[i];                            // +0x14
            ar >> m_p54[i];                            // +0x54
            ar >> m_p48[i];                            // +0x48
            ar >> m_p60[i];                            // +0x60
            ar >> m_p6C[i];                            // +0x6C
            // on the 0x14-byte member at +0x78 + i*0x14 (not reconstructed)
        }
    } else {
        for (int i = 0; i < 3; ++i) {
            m_playerOn[i] = 0;
            m_p08[i] = m_p14[i] = m_p54[i] = m_p48[i] = m_p60[i] = m_p6C[i] = 0;
        }
    }

    int objects; ar >> objects;
    if (objects > 0) {
        // Each object: new CMapObject (0x20 bytes), ->Serialize(ar)
        // appended to the array at +0xB8. No shipped map has any.
        SowLog("Map: %d map objects not supported yet", objects);
        throw ArchiveError("Unsupported object in the archive.");
    }
    m_objectCount = 0;

    g_mapW = m_w;
    g_mapH = m_h;
    return true;
}

// ===========================================================================
// LoadMap(path)
// ===========================================================================
bool CLevelMap::LoadMap(const std::string& pathIn)
{
    std::string path = ResolveDataPath(pathIn);        // NOT original: OpenSOWData
    SowArchive ar(false);
    if (!ar.LoadFile(path)) {
        return FatalError("UnableToOpenFile '" + path + "'");
    }
    bool ok = true;
    try {
        Load(ar);                                      // vtbl +8
    }
    catch (const std::exception& e) {
        ok = false;                                    // NOT original: the original lets it propagate
        SowLog("Map: error reading %s (%s)", path.c_str(), e.what());
    }
    m_dirty = 1;                                       // +0xB4
    return ok;
}

bool CLevelMap::LoadTiles(int w, int h, int camX, int camY, const std::vector<uint8_t>& tiles)
{
    if (w <= 0 || h <= 0 || w > MAP_MAX || h > MAP_MAX || tiles.size() < (size_t)w * h) return false;
    for (int i = 0; i < 3; ++i) {
        m_playerOn[i] = 0;
        m_viewX[i] = m_viewY[i] = 0;
        m_p08[i] = m_p14[i] = m_p54[i] = m_p48[i] = m_p60[i] = m_p6C[i] = 0;
    }
    m_viewX[0] = camX;
    m_viewY[0] = camY;
    m_w = w;
    m_h = h;
    UpdateScrollLimits();
    memset(m_ground, 0, sizeof m_ground);
    memset(m_air, 0, sizeof m_air);
    memset(m_b0, 0, sizeof m_b0);
    memset(m_b1, 0, sizeof m_b1);
    memset(m_b2, 0, sizeof m_b2);
    memset(m_d3, 0, sizeof m_d3);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t t = tiles[(size_t)y * w + x];
            m_id[x][y]     = (WORD)((x << 8) | y);
            m_ground[x][y] = (t & MAPTILE_GROUND_BLOCKED) ? 0xFFFFFD : 0;
            m_air[x][y]    = (t & MAPTILE_AIR_BLOCKED) ? 0xFFFFFD : 0;
            m_b0[x][y]     = (t & MAPTILE_B0) ? 1 : 0;
            m_b1[x][y]     = (t & MAPTILE_B1) ? 1 : 0;
            m_b2[x][y]     = (t & MAPTILE_B2) ? 1 : 0;
            m_d3[x][y]     = (t & MAPTILE_D3) ? 1 : 0;
        }
    BuildGrids();
    m_objectCount = 0;
    g_mapW = m_w;
    g_mapH = m_h;
    m_dirty = 1;
    return true;
}

// ===========================================================================
// LoadTmi(path)
// ===========================================================================
bool CLevelMap::LoadTmi(const std::string& path)
{
    FILE* f = OpenDataFile(path, "rb");                // (data dir, then CD)
    if (!f) return false;
    // NOT "fgetc(f) | fgetc(f) << 8": the two calls' order is unspecified (Release swapped them)
    int lo, hi;
    lo = fgetc(f); hi = fgetc(f);
    int cnt0 = (short)((lo & 0xFF) | (hi << 8));       // inner count (x)
    lo = fgetc(f); hi = fgetc(f);
    int cnt1 = (short)((lo & 0xFF) | (hi << 8));       // outer count (y)
    for (int y = 0; y < cnt1; ++y)
        for (int x = 0; x < cnt0; ++x) {
            WORD v = (WORD)(fgetc(f) & 0xFF);
            v |= (WORD)(fgetc(f) << 8);
            if (x < MAP_MAX && y < MAP_MAX)            // NOT original: bounds check
                m_tile[x][y] = v;
        }
    fclose(f);
    return true;
}

// ===========================================================================
// FreeObjects – deletes the map objects (+0xBC, count +0xC0)
// ===========================================================================
void CLevelMap::FreeObjects()
{
    m_objectCount = 0;
}

// ===========================================================================
// occupancy grids
//  Each one copies a layer and then stamps the units of every player (lists at
// 1000 per player) with their id (+0x3C), or 0xFFFFFD
//  when the unit's flag +0x2C is set. Ground grids take units with +0x4B == 0,
//  air grids units with +0x4B != 0. Cells: x = unit +0x14 >> 5, y = +0x18 >> 5
// or the unit's target cell +0x6C/+0x70
// or +0x74/+0x78.
//  No units exist in the reconstruction yet, so only the copies are made.
// ===========================================================================
void CLevelMap::BuildGrids()
{
    memcpy(g_gridGround0, m_ground, sizeof g_gridGround0);
    memcpy(g_gridGround1, m_ground, sizeof g_gridGround1);
    memcpy(g_gridGround2, m_ground, sizeof g_gridGround2);
    memcpy(g_gridGround3, m_ground, sizeof g_gridGround3);
    memcpy(g_gridAir0,    m_air,    sizeof g_gridAir0);
    memcpy(g_gridAir1,    m_air,    sizeof g_gridAir1);
    memcpy(g_gridAir2,    m_air,    sizeof g_gridAir2);
    for (int i = 0; i < 7; ++i) g_gridDirty[i] = 1;
}

// ===========================================================================
// ScrollBy(dx, dy, player)
// ===========================================================================
bool CLevelMap::ScrollBy(int dx, int dy, int player)
{
    m_viewX[player] += dx; m_viewY[player] += dy;
    m_viewX[player] += dx; m_viewY[player] += dy;      // sic: applied twice
    if (m_viewX[player] < 0) m_viewX[player] = 0;
    if (m_viewY[player] < 0) m_viewY[player] = 0;
    if (m_viewX[player] > m_maxScrollX) m_viewX[player] = m_maxScrollX;
    if (m_viewY[player] > m_maxScrollY) m_viewY[player] = m_maxScrollY;
    if (player == g_curProfile) {
        g_scrollX = m_viewX[player];
        g_scrollY = m_viewY[player];
        if (dx || dy) m_dirty = 1;
    }
    return true;
}

// Camera shake
static int ShakeRnd(int n) { return n ? rand() % n : 0; }

void CLevelMap::StartShake(int n, int x, int y)
{
    for (int p = 0; p <= 0; ++p) {                     // single game: player 0 only
        m_shakeKicks[p].clear();                       // dropped, not undone (original quirk)
        m_p48[p] = 0;
        m_p54[p] = n / 2;
        m_p60[p] = x;
        m_p6C[p] = y;
    }
}

void CLevelMap::UpdateShake(int p)
{
    if (!g_settings[p].shakes) {
        m_p48[p] = 0;
        m_p54[p] = 0;
        m_shakeKicks[p].clear();
        return;
    }
    for (int t = 0; t < g_ticks; ++t) {
        if (m_p54[p] <= 0 && m_shakeKicks[p].empty()) return;
        if (--m_p48[p] > 0) continue;
        m_p48[p] = 1;
        if (--m_p54[p] >= 0) {
            const double dx = m_p60[p] - (g_scrollX + ViewW() / 2);
            const double dy = m_p6C[p] - (g_scrollY + ViewH() / 2);
            const int a = max(0, 9 - (int)sqrt(dx * dx + dy * dy) / 256);
            const int half = a / 2;
            POINT k;
            k.x = ShakeRnd(2) == 1 ? ShakeRnd(half) + 2 : -2 - ShakeRnd(half);
            k.y = ShakeRnd(2) == 1 ? ShakeRnd(half) + 2 : -2 - ShakeRnd(half);
            m_shakeKicks[p].push_back(k);
            ScrollBy(k.x, k.y, p);
        } else {
            const int i = ShakeRnd((int)m_shakeKicks[p].size());
            const POINT k = m_shakeKicks[p][i];
            m_shakeKicks[p].erase(m_shakeKicks[p].begin() + i);
            ScrollBy(-k.x, -k.y, p);
        }
    }
}

void CLevelMap::UpdateScrollLimits()
{
    m_maxScrollX = max(0, m_w * MAP_CELL - ViewW());   // (NOT original: >= 0)
    m_maxScrollY = max(0, m_h * MAP_CELL - ViewH());
}

// ===========================================================================
// In-game zoom
// ===========================================================================
float g_zoom = 1.f;
static bool s_inWorld;
static int  s_realW, s_realH;                          // screen size during BeginWorldView

static int ScreenW() { return s_inWorld ? s_realW : g_screenW; }
static int ScreenH() { return s_inWorld ? s_realH : g_screenH; }
int ViewW() { return (int)ceilf(ScreenW() / g_zoom); }
int ViewH() { return (int)ceilf(ScreenH() / g_zoom); }
int MouseWorldX() { return g_scrollX + (int)(g_mouse.x / g_zoom); }
int MouseWorldY() { return g_scrollY + (int)(g_mouse.y / g_zoom); }

void ZoomView(int notches, int sx, int sy, int player)
{
    const float z = max(ZOOM_MIN, min(ZOOM_MAX, g_zoom * powf(1.25f, (float)notches)));
    if (z == g_zoom || !Gfx::Ready()) return;
    const float wx = g_scrollX + sx / g_zoom, wy = g_scrollY + sy / g_zoom;
    g_zoom = fabsf(z - 1.f) < 0.01f ? 1.f : z;         // snap back to 1:1
    g_Map.UpdateScrollLimits();
    g_Map.ScrollTo((int)(wx - sx / g_zoom), (int)(wy - sy / g_zoom), player);
    g_Map.m_dirty = 1;
}

void BeginWorldView()
{
    if (s_inWorld) return;
    if (!Gfx::Ready()) g_zoom = 1.f;                   // CPU path draws 1:1
    s_realW = g_screenW; s_realH = g_screenH;
    s_inWorld = true;
    g_screenW = ViewW(); g_screenH = ViewH();
    Gfx::SetWorldScale(g_zoom);
}

void EndWorldView()
{
    if (!s_inWorld) return;
    s_inWorld = false;
    g_screenW = s_realW; g_screenH = s_realH;
    Gfx::SetWorldScale(1.f);
}

// ===========================================================================
// ScrollTo(x, y, player)
// ===========================================================================
bool CLevelMap::ScrollTo(int x, int y, int player)
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > m_maxScrollX) x = m_maxScrollX;
    if (y > m_maxScrollY) y = m_maxScrollY;
    if (player == g_curProfile) {
        g_scrollX = x;
        g_scrollY = y;
        if (x != m_viewX[player] || y != m_viewY[player]) m_dirty = 1;
    }
    m_viewX[player] = x;
    m_viewY[player] = y;
    return true;
}

// ===========================================================================
// SetHome(x, y, player)
// ===========================================================================
void CLevelMap::SetHome(int x, int y, int player)
{
    x -= ViewW() / 2;
    y -= ViewH() / 2;
    if (x < 0) x = 0;
    if (x > m_maxScrollX) x = m_maxScrollX;
    if (y < 0) y = 0;
    if (y > m_maxScrollY) y = m_maxScrollY;
    m_playerOn[player] = 1;
    m_p08[player] = x;
    m_p14[player] = y;
}

// ===========================================================================
// StampDepthTile(x, y, frame)
//  The .til frames use the .tsp row format, but copy runs carry no pixels: each
//  covered byte of the depth mask (g_pScreenBuf2, pitch) gets g_depthStamp.
// ===========================================================================
// The span walk shared (stamp) and
// (erase): every opaque span of the frame writes `value` into the mask `buf`
// (on the GPU: sets / clears `gpuBit` of the stencil mask).
static void MaskTile(BYTE* buf, int gpuBit, int x, int y, SowFrame f, BYTE value, bool set);

void StampDepthTile(int x, int y, SowFrame f) { MaskTile(g_pScreenBuf2, Gfx::MASK_DEPTH, x, y, f, (BYTE)g_depthStamp, true); }
// a shadow frame stamped into the shadow mask with (units
// drawn over it are darkened)
void StampShadowTile(int x, int y, SowFrame f) { MaskTile(g_pScreenBuf1, Gfx::MASK_SHADOW, x, y, f, (BYTE)g_depthStamp2, true); }
// the depth mask (pitch) under the frame -> 0
void EraseDepthTile(int x, int y, SowFrame f) { MaskTile(g_pScreenBuf2, Gfx::MASK_DEPTH, x, y, f, 0, false); }
// the shadow mask (pitch) under the frame -> 0
void EraseShadowTile(int x, int y, SowFrame f) { MaskTile(g_pScreenBuf1, Gfx::MASK_SHADOW, x, y, f, 0, false); }

// set: stamp, else erase (the GPU stamps don't use the stamp counters)
static void MaskTile(BYTE* buf, int gpuBit, int x, int y, SowFrame f, BYTE value, bool set)
{
    if (!f) return;
    const SowFrameHeader* h = (const SowFrameHeader*)f;
    int x0 = x - (h->hotX + g_scrollX);
    int y0 = y - (h->hotY + g_scrollY);
    if (Gfx::Ready()) { Gfx::StampMask(f, x0, y0, gpuBit, set); return; }
    if (!buf) return;
    const WORD* p = (const WORD*)f;
    int w = (WORD)h->w, rows = (WORD)h->h;
    const int maxX = g_screenW, maxY = g_screenH;
    if (x0 + w < 0 || x0 > maxX) return;
    if (y0 + rows < 0 || y0 > maxY) return;
    int skip = 0;
    if (y0 < 0) { skip = -y0; rows += y0; y0 = 0; }
    if (y0 + rows > maxY) rows = maxY - y0;
    bool clip = !(x0 >= 0 && x0 + w <= maxX);

    const DWORD* rowOfs = (const DWORD*)(f + 0x10);
    DWORD pos = rowOfs[skip];                          // rows follow each other from here
    BYTE* line = buf + g_screenW * y0;                 // pitch = screen width
    for (int r = 0; r < rows; ++r, line += g_screenW) {
        int segs = p[pos], type = p[pos + 1];
        pos += 2;
        int dx = x0;
        for (int s = 0; s < segs; ++s) {
            int n = p[pos++];
            if (type == 1) {
                for (int i = 0; i < (short)n; ++i, ++dx)
                    if (!clip || (unsigned)dx < (unsigned)maxX)
                        line[dx] = value;
                type = 0;
            } else if (type == 0) {
                dx += n;
                type = 1;
            } else
                return;                                // corrupt frame
        }
    }
}

// ===========================================================================
// Draw
//  When the view changed (+0xB4 > 0): bump the depth stamp values (clearing the
//  masks at 250), copy the visible part of the terrain
//  picture into the back buffer, stamp the depth tiles of the visible cells,
//  then draw the map objects and the decal list.
//  Otherwise only the decal list is updated.
// ===========================================================================
// Terrain picture as a GPU texture, uploaded once per picture
static Gfx::Texture* s_levelTex;
static bool s_levelTexFailed;

static void ForgetLevelTexture()
{
    Gfx::FreeTexture(s_levelTex);
    s_levelTexFailed = false;
}

static void DrawTerrainGpu()
{
    if (!g_pLevelPic) return;
    if (!Gfx::IsValid(s_levelTex) && !s_levelTexFailed) {   // new picture or device
        Gfx::FreeTexture(s_levelTex);
        s_levelTex = Gfx::CreateTexture(g_pLevelPic);
        s_levelTexFailed = !s_levelTex;
        if (s_levelTexFailed) SowLog("Level gfx: %dx%d too big for the GPU", g_pLevelPic->Width(), g_pLevelPic->Height());
    }
    // the visible part, clipped to the picture (black past its edge)
    const RECT src = { max(g_scrollX, 0), max(g_scrollY, 0),
                       min(g_scrollX + g_screenW, g_pLevelPic->Width()), min(g_scrollY + g_screenH, g_pLevelPic->Height()) };
    if (src.right <= src.left || src.bottom <= src.top) return;
    const RECT dst = { src.left - g_scrollX, src.top - g_scrollY, src.right - g_scrollX, src.bottom - g_scrollY };
    Gfx::Draw(s_levelTex, dst, &src, Gfx::White, Gfx::BLEND_OPAQUE);
}

void CLevelMap::Draw()
{
    if (m_dirty <= 0) return;                          // decal list: not reconstructed
    m_dirty--;

    // GPU: terrain texture, the masks are the stencil (cleared every frame)
    const bool gpu = Gfx::Ready();
    if (gpu) DrawTerrainGpu();
    if (!gpu && ++g_depthStamp > 250) {
        g_depthStamp = 1;
        if (g_pScreenBuf2) memset(g_pScreenBuf2, 0, g_screenW * g_screenH);
    }
    if (!gpu && ++g_depthStamp2 > 250) {               // (the other mask)
        g_depthStamp2 = 1;
        if (g_pScreenBuf1) memset(g_pScreenBuf1, 0, g_screenW * g_screenH);
    }

    if (!gpu && g_pLevelPic && g_pBackBuffer) {
        HRESULT hr;
        // NOT original: OpenSOWData has only the full-size picture (no .srfa),
        // so it is drawn 1:1 in both detail modes
        if (true) {                                    // .srf, 1:1
            RECT src = { g_scrollX, g_scrollY, g_scrollX + g_screenW, g_scrollY + g_screenH };
            hr = g_pBackBuffer->BltFast(0, 0, g_pLevelPic, &src);
        } else {                                       // .srfa, half size stretched 2x
            RECT dst = { 0, 0, g_screenW, g_screenH };
            RECT src = { g_scrollX / 2, g_scrollY / 2,
                         g_scrollX / 2 + g_screenW / 2, g_scrollY / 2 + g_screenH / 2 };
            hr = g_pBackBuffer->Blt(&dst, g_pLevelPic, &src);
        }
        if (FAILED(hr)) GfxError("Can't draw a level", hr);   // (text not checked)
    }

    // depth tiles of the visible cells
    int cx0 = g_scrollX / MAP_CELL, cy0 = g_scrollY / MAP_CELL;
    int cx1 = cx0 + g_screenW / MAP_CELL, cy1 = cy0 + g_screenH / MAP_CELL;
    if (g_scrollX % MAP_CELL) cx1++;
    if (g_scrollY % MAP_CELL) cy1++;
    if (g_screenH % MAP_CELL) cy1++;
    if (cy1 > m_h) cy1 = m_h;
    if (cx1 > m_w) cx1 = m_w;
    for (int cy = cy0; cy < cy1; ++cy)
        for (int cx = cx0; cx < cx1; ++cx) {
            WORD t = m_tile[cx][cy];
            if (t < g_tilCount)                        // NOT original: bounds check
                StampDepthTile(cx * MAP_CELL, cy * MAP_CELL, g_tilFrames[t]);
        }
    // map objects, decals: not reconstructed
}

// ===========================================================================
// LoadLevelGfx(name)
// ===========================================================================
bool LoadLevelGfx(const std::string& name)
{
    ForgetLevelTexture();
    if (g_pLevelPic) { g_pLevelPic->Release(); g_pLevelPic = NULL; }

    if (!g_Map.LoadTmi("data/levels/" + name + ".tmi"))
        return FatalError("Can't load a level gfx");

    std::string pic = "data/levels/" + name + ".srf";   // NOT original: no .srfa in OpenSOWData
    int w = 0, h = 0;
    g_pLevelPic = LoadSrfToSurface(pic, &w, &h);
    if (!g_pLevelPic)
        return FatalError("Can't load a level gfx");
    SowLog("Level gfx: %s %dx%d", pic.c_str(), w, h);

    FreeTsp(g_tilFrames, MAX_TILES, &s_tilData);      // NOT original: a custom level may own them
    if (!LoadTsp("levels/" + name + ".til", g_tilFrames, MAX_TILES, &s_tilData, &g_tilCount))
        return FatalError("ERROR: Can't load the savegame!");   // sic
    return true;
}

// One depth frame (.til layout) for a 32x32 cell of the overlay; empty if no pixel is set
static std::vector<WORD> OverlayCellFrame(const std::vector<uint8_t>& ov, int ovW, int ovH, int cx, int cy)
{
    const int N = MAP_CELL;
    std::vector<WORD> f(8 + N * 2, 0);                 // header + row offsets (DWORD word index)
    f[0] = f[1] = f[4] = f[5] = (WORD)N;               // w, h, canvas w, h
    bool any = false;
    for (int r = 0; r < N; ++r) {
        const DWORD pos = (DWORD)f.size();
        f[8 + r * 2] = (WORD)(pos & 0xFFFF);
        f[8 + r * 2 + 1] = (WORD)(pos >> 16);
        const int py = cy * N + r;
        std::vector<WORD> runs;
        int type = 0, cur = -1, len = 0;
        for (int i = 0; i < N; ++i) {
            const int px = cx * N + i;
            const int on = (px < ovW && py < ovH && ov[(size_t)py * ovW + px]) ? 1 : 0;
            if (cur < 0) type = cur = on;
            if (on == cur) ++len;
            else { runs.push_back((WORD)len); cur = on; len = 1; }
            any |= on != 0;
        }
        if (cur == 1) runs.push_back((WORD)len);       // a trailing skip run is not needed
        f.push_back((WORD)runs.size());
        f.push_back((WORD)type);
        f.insert(f.end(), runs.begin(), runs.end());
    }
    if (!any) f.clear();
    return f;
}

bool LoadLevelGfxFromMemory(const std::vector<uint8_t>& jpg, const std::vector<uint8_t>& overlay, int overlayW, int overlayH)
{
    ForgetLevelTexture();
    if (g_pLevelPic) { g_pLevelPic->Release(); g_pLevelPic = NULL; }
    int w = 0, h = 0;
    g_pLevelPic = LoadJpegMemToSurface(jpg.data(), (int)jpg.size(), &w, &h);
    if (!g_pLevelPic) return false;

    // depth tiles: one frame per cell with hidden pixels, identical frames shared
    FreeTsp(g_tilFrames, MAX_TILES, &s_tilData);
    g_tilCount = 0;
    std::vector<WORD> all;
    std::vector<size_t> starts;
    std::map<std::vector<WORD>, int> unique;
    for (int cy = 0; cy < MAP_MAX; ++cy)
        for (int cx = 0; cx < MAP_MAX; ++cx) {
            g_Map.m_tile[cx][cy] = 0xFFFF;             // >= g_tilCount: nothing stamped
            if (cx >= g_Map.m_w || cy >= g_Map.m_h || overlay.size() < (size_t)overlayW * overlayH) continue;
            std::vector<WORD> f = OverlayCellFrame(overlay, overlayW, overlayH, cx, cy);
            if (f.empty()) continue;
            auto it = unique.find(f);
            if (it == unique.end()) {
                it = unique.emplace(f, (int)starts.size()).first;
                starts.push_back(all.size());
                all.insert(all.end(), f.begin(), f.end());
            }
            g_Map.m_tile[cx][cy] = (WORD)it->second;
        }
    if (!all.empty()) {
        s_tilData = (BYTE*)malloc(all.size() * sizeof(WORD));
        if (!s_tilData) return false;
        memcpy(s_tilData, all.data(), all.size() * sizeof(WORD));
        for (size_t i = 0; i < starts.size(); ++i)
            g_tilFrames[i] = s_tilData + starts[i] * sizeof(WORD);
        g_tilCount = (int)starts.size();
    }
    SowLog("Level gfx: custom %dx%d, %d depth tiles", w, h, g_tilCount);
    return true;
}

// ===========================================================================
// LoadLevel(land, saveName)
// ===========================================================================
bool LoadLevel(int land, const std::string& saveName)
{
    ResetFrameEvent();
    std::string name = GetMapName(land);
    CScript script;
    if (saveName.empty())
        script.Load("data/levels/" + name, 0);           // settings only
    else
        SowLog("LoadLevel: savegame %s not reconstructed", saveName.c_str());
    g_Map.FreeObjects();

    bool ok = g_Map.LoadMap("data/levels/" + name + ".map");
    if (ok && g_lastLevel != land) {                   // gfx stay loaded for the same land
        g_lastLevel = land;
        ok = LoadLevelGfx(name);
    }
    if (ok) {
        LevelInitPanels();                             // on the three panel records
    }
    SetFrameEvent();
    if (ok)
        SowLog("LoadLevel: %s %dx%d cells, view %d,%d, %d depth tiles",
               name.c_str(), g_Map.m_w, g_Map.m_h, g_Map.m_viewX[0], g_Map.m_viewY[0], g_tilCount);
    return ok;
}
