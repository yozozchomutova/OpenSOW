// CoreInit.cpp – InitCore and helpers: data\generic.file, lookup tables
// config, game-state setter. The original's idle worker threads are gone.
#include "CoreInit.h"
#include "SowGlobals.h"
#include "Sound.h"
#include "SpritePack.h"
#include "OpenData.h"
#include "Ini.h"

// ===========================================================================
//  Frame ready flag (the original also signalled an idle cursor thread)
// ===========================================================================
void ResetFrameEvent() { g_bFrameReady = false; }
void SetFrameEvent()   { g_bFrameReady = true; }

// ===========================================================================
//  Data files
// ===========================================================================
static long GetFileSize_(const std::string& path)                // (-1 = missing)
{
    SDL_PathInfo info;
    return SDL_GetPathInfo(SowNativePath(path).c_str(), &info) ? (long)info.size : -1;
}

static BYTE* AllocForFile(const std::string& path)
{
    const long size = GetFileSize_(path);
    if (size < 0) {
        FatalError("Can't open '" + path + "' file!");
        return NULL;
    }
    if (size < 1) {
        FatalError("Wrong file size '" + path + "'");
        return NULL;
    }
    return (BYTE*)malloc(size);
}

static bool ReadWholeFile(const std::string& path, void* buf)
{
    FILE* f = SowFopen(path, "rb");
    if (!f) return FatalError("Unable to open file '" + path + "'");
    fread(buf, GetFileSize_(path), 1, f);
    fclose(f);
    return true;
}

// ===========================================================================
//  Lookup tables
// ===========================================================================
static int  g_squares[1000];

static void FillRandomTable()
{
    for (int i = 0; i < g_genericSize / 2 - 10; ++i)
        g_pRandom[i] = (WORD)rand();
    g_randomPos = 0;
}

static void InitSquaresTable()
{
    for (int i = 0; i < 1000; ++i) g_squares[i] = i * i;
}

// Not decoded yet (they only fill constant tables used by later game code):
static void InitTables_4316C0()   {}
static void InitFractionTable()   {}
static void InitSpriteOffsets()   {}
static void InitOffsetTables()    {}
static void InitKeyCharTable()    {}
static void InitDirectionTables() {}

void BuildColorTables()
{
    // original builds 64K-entry 16-bit colour conversion tables
    // for the detected pixel format. TODO: decode.
}

// Game + sound settings: [Game] / [Sound] in playerSettings.cfg (the original used "State of War.cfg")
void LoadDefaultConfig(SowSettings* s)
{
    s->clouds = 0;
    s->radar = s->hwCursor = s->vblank = true;
    s->shakes = 5;
    s->mouseScroll = 3;
    s->keyScroll   = 5;
    s->width  = 640;
    s->height = 480;
}

static const char* kGame = "Game";
static const char* kSnd  = "Sound";

// also applies the sound part to g_Sound
bool LoadConfig(SowSettings* s)
{
    const std::string ini = SowIniPath();
    LoadDefaultConfig(s);
    if (IniGetString(ini, kGame, "Width").empty()) {
        SowLog("Settings not found, using defaults");
        g_Sound.LoadDefaults();
        return true;
    }
    s->clouds      = IniGetInt(ini, kGame, "Clouds", s->clouds);
    s->mouseScroll = IniGetInt(ini, kGame, "MouseScroll", s->mouseScroll);
    s->keyScroll   = IniGetInt(ini, kGame, "KeyScroll", s->keyScroll);
    s->width       = IniGetInt(ini, kGame, "Width", s->width);
    s->height      = IniGetInt(ini, kGame, "Height", s->height);
    s->radar       = IniGetInt(ini, kGame, "Radar", s->radar) != 0;
    s->shakes      = (BYTE)min(10, max(0, IniGetInt(ini, kGame, "Shakes", s->shakes)));
    s->hwCursor    = IniGetInt(ini, kGame, "HwCursor", s->hwCursor) != 0;
    s->vblank      = IniGetInt(ini, kGame, "VBlank", s->vblank) != 0;

    g_Sound.SetMusicVolume(IniGetInt(ini, kSnd, "MusicVolume", 100));
    g_Sound.SetVoiceVolume(IniGetInt(ini, kSnd, "VoiceVolume", 100));
    g_Sound.SetSfxVolume(IniGetInt(ini, kSnd, "SfxVolume", 100));
    g_Sound.SetMusicEnabled(IniGetInt(ini, kSnd, "Music", 1) != 0);
    g_Sound.m_bVoiceOn = IniGetInt(ini, kSnd, "Voice", 1) != 0;
    g_Sound.m_bSfxOn   = IniGetInt(ini, kSnd, "Sfx", 1) != 0;
    return true;
}

bool SaveConfig(const SowSettings* s)
{
    const std::string ini = SowIniPath();
    bool ok = IniSetInt(ini, kGame, "Clouds", s->clouds);
    ok &= IniSetInt(ini, kGame, "MouseScroll", s->mouseScroll);
    ok &= IniSetInt(ini, kGame, "KeyScroll", s->keyScroll);
    ok &= IniSetInt(ini, kGame, "Width", s->width);
    ok &= IniSetInt(ini, kGame, "Height", s->height);
    ok &= IniSetInt(ini, kGame, "Radar", s->radar ? 1 : 0);
    ok &= IniSetInt(ini, kGame, "Shakes", s->shakes);
    ok &= IniSetInt(ini, kGame, "HwCursor", s->hwCursor ? 1 : 0);
    ok &= IniSetInt(ini, kGame, "VBlank", s->vblank ? 1 : 0);
    ok &= IniSetInt(ini, kSnd, "MusicVolume", g_Sound.m_volMusic);
    ok &= IniSetInt(ini, kSnd, "VoiceVolume", g_Sound.m_volVoice);
    ok &= IniSetInt(ini, kSnd, "SfxVolume", g_Sound.m_volSfx);
    ok &= IniSetInt(ini, kSnd, "Music", g_Sound.m_bMusicOn ? 1 : 0);
    ok &= IniSetInt(ini, kSnd, "Voice", g_Sound.m_bVoiceOn ? 1 : 0);
    ok &= IniSetInt(ini, kSnd, "Sfx", g_Sound.m_bSfxOn ? 1 : 0);
    if (!ok) return FatalError("UnableToOpenFile '" + ini + "'");
    return true;
}

// ===========================================================================
// InitCore
// ===========================================================================
bool InitCore()
{
    ResetFrameEvent();

    // sprite package: the original opens data\sprites.info + .data
    // here the sprites come from <dataset>\Sprites + UnitData
    if (!g_SpritePack.Open("data/sprites.inf")) return false;

    const std::string generic = ResolveDataPath("data/generic.file");
    g_pGeneric = AllocForFile(generic);
    g_pRandom  = (WORD*)AllocForFile(generic);
    if (!g_pGeneric || !g_pRandom) return false;
    if (!ReadWholeFile(generic, g_pGeneric))
        FatalError("File corrupted: '" + generic + "' ");
    g_genericSize = GetFileSize_(generic);
    SowLog("%s: %ld bytes", generic.c_str(), g_genericSize);

    FillRandomTable();
    InitTables_4316C0();
    InitFractionTable();
    InitSquaresTable();
    InitSpriteOffsets();
    InitOffsetTables();
    InitKeyCharTable();
    InitDirectionTables();

    // original also resets 3 profile objects, two CPtrArrays and ~25 global game
    // arrays here; in this reconstruction they start zeroed.

    return LoadConfig(&g_settings[g_curProfile]);
}

void ShutdownCore()
{
    free(g_pGeneric); g_pGeneric = NULL;
    free(g_pRandom);  g_pRandom  = NULL;
}

// ===========================================================================
// SetGameState / GetGameState
// ===========================================================================
void SetGameState(int s)
{
    g_49FBAC = true;
    if (s != 20 && s != 12 && s != 13 && s != 14 && s != 7) {
        g_prevSelection = -1;
        g_71CEFB = false;
    }
    if (s == 11)                g_525544 = 1;
    else if (g_gameState == 11) g_525544 = 2;
    g_gameState = s;
    if (s == 6) { g_71CEFB = true;     g_gameState = 7; }
    if (s == 5) { g_prevSelection = 0; g_gameState = 7; }
    SowLog("Game state -> %d", g_gameState);
}

int GetGameState() { return g_gameState; }

// ===========================================================================
// Random(n): next entry of the random table (data\generic.file) mod n
// ===========================================================================
WORD Random(WORD n)
{
    if (n == 0) return 0;
    if (!g_pRandom) return (WORD)(rand() % n);          // NOT original: table not loaded
    WORD v = g_pRandom[g_randomPos++];
    if (g_randomPos > 0xC346) g_randomPos = 0;
    return (WORD)(v % n);
}
