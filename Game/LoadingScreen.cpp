// LoadingScreen.cpp – game state 3 "LoadingScreen"
// state handler: adapting.srf + loading bar, all game sprites
// Everything is read from the sprite package (SpritePack.cpp).
#include "LoadingScreen.h"
#include "ModLoader.h"
#include "SpritePack.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "CoreInit.h"
#include "JpegLoader.h"
#include "LevelMap.h"
#include "Renderer.h"

SowFrame g_unitBlue [UNIT_KINDS][150];
SowFrame g_unitGreen[UNIT_KINDS][150];
SowFrame g_unitShadow[UNIT_KINDS][150];
SowFrame g_chBlue   [CH_KINDS][200];
SowFrame g_chGreen  [CH_KINDS][200];
SowFrame g_chBlueSmoke [CH_KINDS][40];
SowFrame g_chGreenSmoke[CH_KINDS][40];
SowFrame g_chBlueShadow[CH_KINDS][200];
SowFrame g_chSmokeShadow[CH_KINDS][200];
SowFrame g_boomBlue [BOOM_KINDS][80];
SowFrame g_boomGreen[BOOM_KINDS][80];
SowFrame g_unitFire [FIRE_KINDS][164];
SowFrame g_buildBlue  [BUILD_KINDS][30];
SowFrame g_buildGreen [BUILD_KINDS][30];
SowFrame g_buildMask  [BUILD_KINDS][30];
SowFrame g_buildShadow[BUILD_KINDS][30];

#define SPRITE_SET(id, path, max)               SowFrame g_spr_##id[max];
#define SPRITE_SET_DETAIL(id, hi, lo, max)      SowFrame g_spr_##id[max];
#include "SpriteSets.inc"
#undef SPRITE_SET
#undef SPRITE_SET_DETAIL

// The name lists are CStringArrays filled on the stack in the original.
const char* const kUnitNames[UNIT_KINDS] = {           // _blue/_gren 150 frames; muzzle data in g_unitPo1/g_unitPo2
    "Units/1AA", "Units/1A", "Units/1C", "Units/1F", "Units/1S",
    "Units/2AA", "Units/2A", "Units/2C", "Units/2F", "Units/2S",
    "Units/3AA", "Units/3A", "Units/3C", "Units/3F", "Units/3S",
    "Units/1I", "Units/tur_01", "Units/tur_02", "Units/tur_03", "Units/tur_05",
    "Units/5W1", "Units/5W2", "Units/5W3", "Units/5W4", "Units/5W5",
};
const char* const kChNames[CH_KINDS] = {               // _blue/_gren 200 frames + optional extras
    "Units/chA", "Units/chB", "Units/chC", "Units/chI1", "Units/chW", "Units/chN",
};
const char* const kBoomNames[BOOM_KINDS] = {           // _blueboom/_grenboom 80 frames
    "Units/1AA", "Units/1A", "Units/1C", "Units/1F", "Units/1S",
    "Units/2AA", "Units/2A", "Units/2C", "Units/2F", "Units/2S",
    "Units/3AA", "Units/3A", "Units/3C", "Units/3F", "Units/3S",
    "Units/5W1", "Units/5W2",
};
const char* const kFireNames[FIRE_KINDS] = {           // _fire 164 frames
    "Units/1A", "Units/1C", "Units/2A", "Units/2C", "Units/3A", "Units/3C",
    "Units/tur_01", "Units/tur_02", "Units/5W4",
};
const char* const kBuildNames[BUILD_KINDS] = {
    "_base", "_light", "_med", "_heavy", "_walker", "_air", "_mine", "_rlab", "_wind",
    "sentry01", "sentry02", "sentry03",
};

static BYTE* s_71D138 = NULL;                          // freed at the end (set elsewhere)

// The loader is synchronous: the screen is drawn and presented from the progress calls
static Gfx::Texture* s_bg;                             // adapting.srf
static std::string s_stage, s_detail;                  // status line, file being loaded
static DWORD s_lastShown;

static void DrawLoading()
{
    const int W = g_screenW, H = g_screenH;
    const RECT full = { 0, 0, W, H };
    const Gfx::Color black = Gfx::Rgba(0, 0, 0);
    if (Gfx::IsValid(s_bg)) Gfx::DrawImage(s_bg, full, false);
    else Gfx::Fill(full, black, Gfx::BLEND_OPAQUE);
    if (!g_loadingBar) return;
    // both lines sit above the bar now (detail used to land past the bottom of the screen)
    const RECT stage = { 8 * W / 640, 0x1A0 * H / 480, W - 8 * W / 640, 0x1C0 * H / 480 };
    const RECT detail = { stage.left, 0x1C0 * H / 480, stage.right, 0x1D0 * H / 480 };
    Gfx::Text(s_stage.c_str(), stage, MulDiv(28, H, 480), RGB(255, 255, 255), DT_CENTER | DT_END_ELLIPSIS);
    Gfx::Text(s_detail.c_str(), detail, MulDiv(16, H, 480), RGB(180, 180, 180), DT_CENTER | DT_END_ELLIPSIS);
    // the original byte scale (640 * 40347), over the whole screen width
    const DWORD maxBytes = 640u * 40347u;
    const int width = (int)((unsigned long long)min(g_loadedBytes, maxBytes) * W / maxBytes);
    const int top = 0x1D5 * H / 480;
    Gfx::Fill(RECT{ 0, top, width, max(top + 1, 0x1D8 * H / 480) }, Gfx::White, Gfx::BLEND_OPAQUE);
}

// force = always; otherwise at most every 50 ms (Present waits for vsync)
static void ShowLoading(bool force)
{
    const DWORD now = (DWORD)SDL_GetTicks();
    if (!force && now - s_lastShown < 50) return;
    s_lastShown = now;
    DrawLoading();
    theApp.GetGameFrame()->Present();
}

void LoadingSetStage(const char* stage)
{
    if (!g_loadingBar) return;
    s_stage = stage;
    s_detail.clear();
    ShowLoading(true);
}

// NOT original: the exact file being loaded
void LoadingSetDetail(const char* detail)
{
    if (!g_loadingBar) return;
    s_detail = detail;
    ShowLoading(false);
}

bool LoadBuildingSprites(int set)
{
    if (set == g_lastLevel)
        return true;
    for (int i = 0; i < BUILD_KINDS; ++i) {
        std::string n = kBuildNames[i];
        if (!LoadPs6("builds/blue/" + n, g_buildBlue[i], 30)) return false;
        if (!LoadPs6("builds/green/" + n, g_buildGreen[i], 30)) return false;
        if (!LoadPs6("builds/mask/" + n + ".msk", g_buildMask[i], 30)) return false;
        if (!LoadPs6("builds/shadow/" + n + ".sha", g_buildShadow[i], 30)) return false;
    }
    return true;
}

// body: every set in load order; false at the first failure
static bool LoadAllSprites()
{
    LoadingSetStage("Loading ground units...");
    for (int i = 0; i < UNIT_KINDS; ++i) {
        std::string n = kUnitNames[i];
        if (!LoadPs6(n + "_blue", g_unitBlue[i], 150)) return false;
        if (!LoadPs6(n + "_gren", g_unitGreen[i], 150)) return false;
        if (PackFileExists(n + "_blue.sha") &&
            !LoadPs6(n + "_blue.sha", g_unitShadow[i], 150)) return false;
    }
    LoadingSetStage("Loading aircraft...");
    for (int i = 0; i < CH_KINDS; ++i) {
        std::string n = kChNames[i];
        if (!LoadPs6(n + "_blue", g_chBlue[i], 200)) return false;
        if (!LoadPs6(n + "_gren", g_chGreen[i], 200)) return false;
        if (PackFileExists(n + "_bluesmoke" + ".ps6") &&
            !LoadPs6(n + "_bluesmoke", g_chBlueSmoke[i], 40)) return false;
        if (PackFileExists(n + "_grensmoke" + ".ps6") &&
            !LoadPs6(n + "_grensmoke", g_chGreenSmoke[i], 40)) return false;
        if (PackFileExists(n + "_blue.sha") &&
            !LoadPs6(n + "_blue.sha", g_chBlueShadow[i], 200)) return false;
        if (PackFileExists(n + "_bluesmoke.sha") &&
            !LoadPs6(n + "_bluesmoke.sha", g_chSmokeShadow[i], 200)) return false;
    }
    LoadingSetStage("Loading explosions...");
    for (int i = 0; i < BOOM_KINDS; ++i) {
        std::string n = kBoomNames[i];
        if (!LoadPs6(n + "_blueboom", g_boomBlue[i], 80)) return false;
        if (!LoadPs6(n + "_grenboom", g_boomGreen[i], 80)) return false;
    }
    LoadingSetStage("Loading fire effects...");
    for (int i = 0; i < FIRE_KINDS; ++i)
        if (!LoadPs6(std::string(kFireNames[i]) + "_fire", g_unitFire[i], 164)) return false;

    LoadingSetStage("Loading game effects...");
#define SPRITE_SET(id, path, max) \
    if (!LoadPs6(path, g_spr_##id, max)) return false;
#define SPRITE_SET_DETAIL(id, hi, lo, max) \
    if (!LoadPs6(g_bHighDetail ? hi : lo, g_spr_##id, max)) return false;
#include "SpriteSets.inc"
#undef SPRITE_SET
#undef SPRITE_SET_DETAIL
    return true;
}

bool LoadGameSprites()
{
    g_loadingBar = false;                              // nothing drawn
    return LoadAllSprites() && LoadBuildingSprites(1);
}

bool LoadingScreen_StateHandler()
{
    int w = 0, h = 0;
    SowSurface* pic = LoadSrfToSurface("data/pictures/adapting.srf", &w, &h);
    if (pic) {
        s_bg = Gfx::CreateTexture(pic);
        pic->Release();
    }
    g_loadedBytes = 0;
    g_loadingBar = true;

    DWORD t0 = (DWORD)SDL_GetTicks();
    LoadingSetStage("Loading game sprites...");
    bool ok = LoadAllSprites();
    if (ok) {
        LoadingSetStage("Loading buildings...");
        ok = LoadBuildingSprites(1);
    }
    SowLog("Loading screen: %s, %d package blocks, %lu bytes, %lu ms", ok ? "done" : "FAILED",
           (int)g_spriteBlocks.size(), g_loadedBytes, (DWORD)SDL_GetTicks() - t0);
    DrawLoading();                                     // this frame's picture
    Gfx::FreeTexture(s_bg);
    if (!ok) {
        g_loadingBar = false;
        SetGameState(28);                              // NOT original: avoids reloading every frame
        return false;
    }

    if (s_71D138) { free(s_71D138); s_71D138 = NULL; }
    g_loadingBar = false;
    Mods_PostLoad();
    SetGameState(23);                                  // intro logos, see Intro.cpp
    // CWnd::FromHandle(::SetActiveWindow(m_hWnd)); SetFocus()
    return true;
}
