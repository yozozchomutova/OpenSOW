// OpenSOWApp.cpp - entry point, data folder lookup, main loop and global helpers
#include "OpenSOWApp.h"
#include "SowGlobals.h"
#include "NetGame.h"
#include "Timer.h"
#include "GameFrame.h"
#include "LauncherDlg.h"
#include "Datasets.h"
#include "ModLoader.h"
#include "CoreInit.h"
#include "LoadingScreen.h"
#include <cstdarg>

COpenSOWApp theApp;                                   // main() is in Main.cpp (the game) / OpenSOWServer.cpp

// ---------------------------------------------------------------------------
// Logging and errors
// ---------------------------------------------------------------------------

static FILE* s_log;

// Debugger + OpenSOWData\clientLog.txt (kept open: reopening per line hitches)
void SowLog(const char* fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof buf - 1, fmt, ap);
    buf[sizeof buf - 1] = 0;
    va_end(ap);
    SowDebugOutput(buf);
    SowDebugOutput("\n");
    if (g_dedicated) printf("%s\n", buf);              // server console
    if (s_log) {
        fprintf(s_log, "[%8lu] %s\n", (unsigned long)SDL_GetTicks(), buf);
        fflush(s_log);
    }
}

std::string StrFormat(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n <= 0) return std::string();
    std::string s(n, '\0');
    va_start(ap, fmt);
    vsnprintf(&s[0], n + 1, fmt, ap);
    va_end(ap);
    return s;
}

static SDL_Window* MainWindow() { return theApp.m_pMainWnd ? theApp.m_pMainWnd->m_window : NULL; }

int SowMessageBox(const char* text, UINT type)
{
    if (g_dedicated) {                                 // no dialogs on the server
        SowLog("%s", text);
        return (type & MB_TYPEMASK) == MB_OK ? IDOK : IDNO;
    }
    if (!(type & MB_ICONMASK)) type |= (type & MB_TYPEMASK) == MB_OK ? MB_ICONEXCLAMATION : MB_ICONQUESTION;
    return SowShowMessageBox(MainWindow(), "OpenSOW", text, type);
}

bool FatalError(const std::string& msg)
{
    SowLog("ERROR: %s", msg.c_str());
    if (g_dedicated) return false;
    SowShowMessageBox(MainWindow(), "Error", ("OpenSOW: " + msg).c_str(), MB_ICONEXCLAMATION);
    return false;
}

static bool HrError(const char* api, const std::string& msg, HRESULT hr)
{
    if (SUCCEEDED(hr)) return false;
    return FatalError(StrFormat("%s\n%s error 0x%08lX", msg.c_str(), api, (unsigned long)hr));
}
bool GfxError(const std::string& msg, HRESULT hr) { return HrError("Graphics", msg, hr); }

bool FileExists(const std::string& p)
{
    SDL_PathInfo info;
    return !p.empty() && SDL_GetPathInfo(SowNativePath(p).c_str(), &info);
}

bool ReadFileBytes(const std::string& path, std::vector<BYTE>& out)
{
    out.clear();
    FILE* f = SowFopen(path, "rb");
    if (!f) return false;
    BYTE buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.insert(out.end(), buf, buf + n);
    fclose(f);
    return true;
}

bool WriteFileBytes(const std::string& path, const void* data, size_t n)
{
    FILE* f = SowFopen(path, "wb");
    if (!f) return false;
    const bool ok = fwrite(data, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

void ResetGameTimer() { g_dwStartTime = SowTimeUs(); }

bool RequestQuit()
{
    SDL_Event e = {};
    e.type = SDL_EVENT_QUIT;
    return SDL_PushEvent(&e);
}

// ---------------------------------------------------------------------------
// Data folders. The game runs from OpenSOWData (built by "Build assets") found
// next to the exe, in a parent folder or in the current directory.
// g_strCDRoot = OpenSOWData with trailing '\', also the current directory.
// ---------------------------------------------------------------------------

static std::string FullPath(std::string c)
{
    while (!c.empty() && (c.back() == '\\' || c.back() == '/')) c.pop_back();
    return c;
}

// OpenSOWData under dir, or dir itself
static bool CheckOpenData(const std::string& dir, std::string& out)
{
    std::string c = FullPath(dir);
    if (c.empty()) return false;
    if (FileExists(c + "/OpenSOWData/" SOW_DATA_MARKER)) { out = c + "/OpenSOWData"; return true; }
    if (!_stricmp((c.substr((int)c.find_last_of("\\/") + 1)).c_str(), "OpenSOWData") && FileExists(c + "/" SOW_DATA_MARKER)) {
        out = c;
        return true;
    }
    return false;
}

// Folder holding the original Data\ (only for "Build assets")
static bool CheckOriginalData(const std::string& dir, std::string& out)
{
    std::string c = FullPath(dir);
    if (c.empty() || !FileExists(c + "/Data/generic.file")) return false;
    out = c;
    return true;
}

// dir, its parents, then the current directory
static bool Search(bool (*check)(const std::string&, std::string&), std::string& out)
{
    for (std::string dir = SowExeDir();;) {
        if (check(dir, out)) return true;
        int slash = (int)dir.find_last_of("\\/");
        if (slash <= 0) break;
        dir = dir.substr(0, slash);
    }
    return check(SowCurrentDir(), out);
}

bool COpenSOWApp::LocateGameFolder()
{
    std::string found;
    m_bAssetsReady = Search(CheckOpenData, found);
    if (!m_bAssetsReady) {
        std::string orig;                            // not built yet: next to the original data
        if (!Search(CheckOriginalData, orig)) return false;
        found = orig + "/OpenSOWData";
    }
    g_strCDRoot = found + "/";
    if (m_bAssetsReady) SowSetCurrentDir(found);
    return true;
}

bool COpenSOWApp::RecheckAssets()
{
    m_bAssetsReady = FileExists(g_strCDRoot + SOW_DATA_MARKER);
    if (m_bAssetsReady) SowSetCurrentDir(g_strCDRoot);
    Datasets_Load();
    return m_bAssetsReady;
}

// Original Data\ root with trailing '\', empty if not found
std::string SowOriginalDataRoot()
{
    std::string orig;
    if (Search(CheckOriginalData, orig)) return orig + "/";
    std::string parent = g_strCDRoot.substr(0, (int)g_strCDRoot.size() - 1);
    parent = parent.substr(0, (int)parent.find_last_of("\\/") + 1);
    if (!parent.empty() && CheckOriginalData(parent, orig)) return orig + "/";
    return std::string();
}

static std::string UserDir(const char* sub)
{
    std::string d = g_strCDRoot + sub;
    if (SowIsDir(g_strCDRoot)) SowMakeDirs(d);
    return d + "/";
}
std::string SowSaveGameDir()      { return UserDir("SaveGame"); }
std::string SowIniPath()          { return g_strCDRoot + "playerSettings.cfg"; }
std::string SowCampaignSavePath() { return g_strCDRoot + "campaignSave.cfg"; }

// ---------------------------------------------------------------------------
// Startup and main loop
// ---------------------------------------------------------------------------

void COpenSOWApp::ParseOptions()
{
    for (int i = 1; i < m_argc; ++i) {
        const char* a = m_argv[i];
        if (!_stricmp(a, "-window"))          g_opt.displayMode = DM_WINDOWED;
        else if (!_stricmp(a, "-fullwindow")) g_opt.displayMode = DM_BORDERLESS;
        else if (!_stricmp(a, "-fullscreen")) g_opt.displayMode = DM_FULLSCREEN;
    }
}

BOOL COpenSOWApp::InitInstance()
{
    if (!LocateGameFolder()) g_strCDRoot = SowExeDir() + "/OpenSOWData/";
    SowMakeDirs(g_strCDRoot);
    s_log = SowFopen(g_strCDRoot + "clientLog.txt", "w");
    const int sdlVer = SDL_GetVersion();
    SowLog("SDL %d.%d.%d", SDL_VERSIONNUM_MAJOR(sdlVer), SDL_VERSIONNUM_MINOR(sdlVer), SDL_VERSIONNUM_MICRO(sdlVer));
    ParseOptions();
    Datasets_Load();

    SDL_SetAppMetadata("OpenSOW", SOW_PROJECT_VERSION, "com.opensow.game");
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON, "128");          // sow.ico
    SDL_SetHint(SDL_HINT_WINDOWS_INTRESOURCE_ICON_SMALL, "128");
    if (!SDL_Init(SDL_INIT_VIDEO)) return FatalError(std::string("SDL_Init failed: ") + SDL_GetError());
    g_bStarted = true;

    if (CLauncherDlg().DoModal() != IDOK) return FALSE;
    SDL_Delay(500);                                  // let the click sound finish

    m_pMainWnd = new CGameFrame;
    return TRUE;
}

// Dedicated server: game data, core tables and sprites; no window, launcher or sound
bool COpenSOWApp::InitDedicated()
{
    g_dedicated = true;
    if (!LocateGameFolder()) g_strCDRoot = SowExeDir() + "/OpenSOWData/";
    s_log = SowFopen(g_strCDRoot + "serverLog.txt", "w");
    if (!m_bAssetsReady) return FatalError("Game data not found (run the game once to build OpenSOWData): " + g_strCDRoot);
    Datasets_Load();
    if (!SDL_Init(0)) return FatalError(std::string("SDL_Init failed: ") + SDL_GetError());
    Mods_PreLoad();
    if (!InitCore()) return FatalError("Core init failed");
    if (!LoadGameSprites()) return FatalError("Cannot load the game sprites");
    Mods_PostLoad();
    g_prevSelection = -1;
    SowLog("Game data loaded from %s", g_strCDRoot.c_str());
    return true;
}

int COpenSOWApp::Run()
{
    CGameFrame* frame = GetGameFrame();
    Mods_PreLoad();
    if (!frame->Init()) {
        SowLog("Init failed");
        frame->Shutdown();
        return 1;
    }
    SowLog("Init OK (%dx%d)", g_screenW, g_screenH);
    ResetGameTimer();

    for (SDL_Event e;;) {
        const bool paused = g_pauseWhenMinimized && !NetGame_Active() && (SDL_GetWindowFlags(frame->m_window) & SDL_WINDOW_MINIMIZED);
        if (paused) SDL_WaitEvent(NULL);
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) {
                frame->Shutdown();
                return 0;
            }
            frame->HandleEvent(e);
        }
        if (!paused && !frame->Tick()) RequestQuit();
    }
}

void COpenSOWApp::ExitInstance()
{
    Mods_Exit();                                     // server (the game: CGameFrame::Shutdown)
    delete m_pMainWnd;
    m_pMainWnd = NULL;
    if (s_log) { fclose(s_log); s_log = NULL; }
    SDL_Quit();
}

CGameFrame* COpenSOWApp::GetGameFrame()
{
    if (!m_pMainWnd) FatalError("FATAL ERROR: failed to GetGameFrame. (try to reboot and run the game again.)");
    return m_pMainWnd;
}
