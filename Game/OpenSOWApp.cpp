// OpenSOWApp.cpp - entry point, data folder lookup, main loop and global helpers
#include "OpenSOWApp.h"
#include "SowGlobals.h"
#include "Timer.h"
#include "GameFrame.h"
#include "LauncherDlg.h"
#include <cstdarg>

COpenSOWApp theApp;

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int)
{
    theApp.m_hInstance = hInst;
    return theApp.InitInstance() ? theApp.Run() : 0;
}

// ---------------------------------------------------------------------------
// Logging and errors
// ---------------------------------------------------------------------------

static FILE* s_log;

// Debugger + OpenSOWData\OpenSOW_Log.txt (kept open: reopening per line hitches)
void SowLog(const char* fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof buf - 1, fmt, ap);
    buf[sizeof buf - 1] = 0;
    va_end(ap);
    OutputDebugStringA(buf);
    OutputDebugStringA("\n");
    if (s_log) {
        fprintf(s_log, "[%8lu] %s\n", GetTickCount(), buf);
        fflush(s_log);
    }
}

static HWND MainHwnd() { return theApp.m_pMainWnd ? theApp.m_pMainWnd->m_hWnd : NULL; }

int AfxMessageBox(const char* text, UINT type)
{
    if (!(type & MB_ICONMASK)) type |= (type & MB_TYPEMASK) == MB_OK ? MB_ICONEXCLAMATION : MB_ICONQUESTION;
    return MessageBoxA(MainHwnd() ? MainHwnd() : GetActiveWindow(), text, "OpenSOW", type);
}

bool FatalError(const CString& msg)
{
    SowLog("ERROR: %s", (LPCSTR)msg);
    MessageBoxA(MainHwnd(), "OpenSOW: " + msg, "Error", MB_ICONEXCLAMATION);
    return false;
}

static bool HrError(const char* api, const CString& msg, HRESULT hr)
{
    if (SUCCEEDED(hr)) return false;
    CString s;
    s.Format("%s\n%s error 0x%08lX", (LPCSTR)msg, api, (unsigned long)hr);
    return FatalError(s);
}
bool GfxError(const CString& msg, HRESULT hr) { return HrError("Graphics", msg, hr); }
bool DIError(const CString& msg, HRESULT hr)  { return HrError("Input", msg, hr); }
bool DSError(const CString& msg, HRESULT hr)  { return HrError("Audio (XAudio2)", msg, hr); }

bool FileExists(const CString& p)
{
    struct _stat st;
    return _stat(p, &st) == 0;
}

void ResetGameTimer() { g_dwStartTime = SowTimeUs(); }

bool RequestQuit()
{
    if (HWND h = MainHwnd()) return PostMessageA(h, WM_CLOSE, 0, 0) != 0;
    PostQuitMessage(0);
    return false;
}

// ---------------------------------------------------------------------------
// Data folders. The game runs from OpenSOWData (built by "Build assets") found
// next to the exe, in a parent folder or in the current directory.
// g_strCDRoot = OpenSOWData with trailing '\', also the current directory.
// ---------------------------------------------------------------------------

static CString ExeDir()
{
    char exe[MAX_PATH];
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    CString dir(exe);
    return dir.Left(dir.ReverseFind('\\'));
}

static CString CurrentDir()
{
    char cwd[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, cwd);
    return cwd;
}

static CString FullPath(CString c)
{
    c.TrimRight("\\/");
    char full[MAX_PATH];
    if (c.IsEmpty() || !GetFullPathNameA(c, MAX_PATH, full, NULL)) return CString();
    c = full;
    c.TrimRight("\\/");
    return c;
}

// OpenSOWData under dir, or dir itself
static bool CheckOpenData(const CString& dir, CString& out)
{
    CString c = FullPath(dir);
    if (c.IsEmpty()) return false;
    if (FileExists(c + "\\OpenSOWData\\" SOW_DATA_MARKER)) { out = c + "\\OpenSOWData"; return true; }
    if (!_stricmp(c.Mid(c.ReverseFind('\\') + 1), "OpenSOWData") && FileExists(c + "\\" SOW_DATA_MARKER)) {
        out = c;
        return true;
    }
    return false;
}

// Folder holding the original Data\ (only for "Build assets")
static bool CheckOriginalData(const CString& dir, CString& out)
{
    CString c = FullPath(dir);
    if (c.IsEmpty() || !FileExists(c + "\\Data\\generic.file")) return false;
    out = c;
    return true;
}

// dir, its parents, then the current directory
static bool Search(bool (*check)(const CString&, CString&), CString& out)
{
    for (CString dir = ExeDir();;) {
        if (check(dir, out)) return true;
        int slash = dir.ReverseFind('\\');
        if (slash <= 0) break;
        dir = dir.Left(slash);
    }
    return check(CurrentDir(), out);
}

bool COpenSOWApp::LocateGameFolder()
{
    CString found;
    m_bAssetsReady = Search(CheckOpenData, found);
    if (!m_bAssetsReady) {
        CString orig;                                // not built yet: next to the original data
        if (!Search(CheckOriginalData, orig)) return false;
        found = orig + "\\OpenSOWData";
    }
    g_strCDRoot = found + "\\";
    if (m_bAssetsReady) SetCurrentDirectoryA(found);
    return true;
}

bool COpenSOWApp::RecheckAssets()
{
    m_bAssetsReady = FileExists(g_strCDRoot + SOW_DATA_MARKER);
    if (m_bAssetsReady) SetCurrentDirectoryA(g_strCDRoot);
    return m_bAssetsReady;
}

// Original Data\ root with trailing '\', empty if not found
CString SowOriginalDataRoot()
{
    CString orig;
    if (Search(CheckOriginalData, orig)) return orig + "\\";
    CString parent = g_strCDRoot.Left(g_strCDRoot.GetLength() - 1);
    parent = parent.Left(parent.ReverseFind('\\') + 1);
    if (!parent.IsEmpty() && CheckOriginalData(parent, orig)) return orig + "\\";
    return CString();
}

static CString UserDir(const char* sub)
{
    CString d = g_strCDRoot + sub;
    if (GetFileAttributesA(g_strCDRoot) != INVALID_FILE_ATTRIBUTES) CreateDirectoryA(d, NULL);
    return d + "\\";
}
CString SowConfigDir()   { return UserDir("Config"); }
CString SowSaveGameDir() { return UserDir("SaveGame"); }
CString SowIniPath()     { return SowConfigDir() + "SOWApp.ini"; }

// ---------------------------------------------------------------------------
// Startup and main loop
// ---------------------------------------------------------------------------

void COpenSOWApp::ParseOptions()
{
    for (int i = 1; i < __argc; ++i) {
        const char* a = __argv[i];
        if (!_stricmp(a, "-window"))          g_opt.displayMode = DM_WINDOWED;
        else if (!_stricmp(a, "-fullwindow")) g_opt.displayMode = DM_BORDERLESS;
        else if (!_stricmp(a, "-fullscreen")) g_opt.displayMode = DM_FULLSCREEN;
    }
}

BOOL COpenSOWApp::InitInstance()
{
    if (!LocateGameFolder()) g_strCDRoot = ExeDir() + "\\OpenSOWData\\";
    CreateDirectoryA(g_strCDRoot, NULL);
    s_log = fopen(g_strCDRoot + "OpenSOW_Log.txt", "w");
    ParseOptions();
    g_bStarted = true;

    if (CLauncherDlg().DoModal() != IDOK) return FALSE;
    Sleep(500);                                      // let the click sound finish

    m_pMainWnd = new CGameFrame;
    m_pMainWnd->ShowWindow(SW_SHOWNORMAL);
    return TRUE;
}

int COpenSOWApp::Run()
{
    CGameFrame* frame = GetGameFrame();
    if (!frame->Init()) {
        SowLog("Init failed");
        frame->Shutdown();
        if (::IsWindow(frame->m_hWnd)) frame->DestroyWindow();
        return 1;
    }
    SowLog("Init OK (%dx%d)", g_screenW, g_screenH);
    ResetGameTimer();

    for (MSG msg;;) {
        if (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return (int)msg.wParam;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        else if (g_pauseWhenMinimized && frame->IsIconic())
            WaitMessage();
        else if (!frame->Tick())
            RequestQuit();
    }
}

CGameFrame* COpenSOWApp::GetGameFrame()
{
    if (!m_pMainWnd) FatalError("FATAL ERROR: failed to GetGameFrame. (try to reboot and run the game again.)");
    return (CGameFrame*)m_pMainWnd;
}
