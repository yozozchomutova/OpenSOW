// Application object, entry point, data folder lookup and global helpers
#include "OpenSOWApp.h"
#include "SowGlobals.h"
#include "Timer.h"
#include "GameFrame.h"
#include "GpuPresent.h"
#include "LauncherDlg.h"
#include <d3d11.h>
#include <cstdarg>

COpenSOWApp theApp;

static CString ExeDir()
{
    char exe[MAX_PATH];
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    CString dir(exe);
    return dir.Left(dir.ReverseFind('\\'));
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int)
{
    theApp.m_hInstance = hInst;
    char exe[MAX_PATH];
    GetModuleFileNameA(NULL, exe, MAX_PATH);
    CString name(exe);
    name = name.Mid(name.ReverseFind('\\') + 1);
    int dot = name.ReverseFind('.');
    theApp.m_exeName = dot > 0 ? name.Left(dot) : name;
    if (!theApp.InitInstance()) return 0;
    return theApp.Run();
}

int AfxMessageBox(const char* text, UINT type)
{
    HWND owner = theApp.m_pMainWnd ? theApp.m_pMainWnd->m_hWnd : GetActiveWindow();
    if (!(type & MB_ICONMASK)) type |= (type & MB_TYPEMASK) == MB_OK ? MB_ICONEXCLAMATION : MB_ICONQUESTION;
    return MessageBoxA(owner, text, theApp.m_exeName, type);
}

// Log to debugger and OpenSOWData\SOWApp_log.txt (file kept open: reopening per line hitches)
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
    static FILE* s_log = NULL;
    if (!s_log && !g_strCDRoot.IsEmpty())
        s_log = fopen(g_strCDRoot + "SOWApp_log.txt", "a");
    if (s_log) {
        fprintf(s_log, "[%8lu] %s\n", GetTickCount(), buf);
        fflush(s_log);
    }
}

void COpenSOWApp::ParseOptions()
{
    const int argc = __argc;
    char** argv = __argv;
    auto is = [&](int i, const char* opt, int args) { return !_stricmp(argv[i], opt) && i + args < argc; };
    for (int i = 1; i < argc; ++i) {
        if (is(i, "-window", 0))          g_opt.displayMode = 0;
        else if (is(i, "-fullwindow", 0)) g_opt.displayMode = 1;
        else if (is(i, "-fullscreen", 0)) g_opt.displayMode = 2;
        else if (is(i, "-nolauncher", 0)) g_opt.noLauncher = true;
        else if (is(i, "-frames", 1))     g_opt.quitAfter = atoi(argv[++i]);
        else if (is(i, "-shot", 1))       g_opt.shotPath = argv[++i];
        else if (is(i, "-click", 3)) {
            if (g_opt.numClicks < 16) {
                SowOptions::Click& c = g_opt.clicks[g_opt.numClicks++];
                c.frame = atoi(argv[i + 1]); c.x = atoi(argv[i + 2]); c.y = atoi(argv[i + 3]);
            }
            i += 3;
        }
        else if (is(i, "-mouse", 2)) {
            g_opt.mouseX = atoi(argv[++i]);
            g_opt.mouseY = atoi(argv[++i]);
        }
    }
}

// ---------------------------------------------------------------------------
// Data folders. The game runs from OpenSOWData (built by "Build assets") found
// next to the exe, in a parent folder or in the current directory.
// g_strCDRoot = OpenSOWData folder with trailing '\', also the current directory.
// ---------------------------------------------------------------------------

static CString FullPath(CString c)
{
    c.TrimRight("\\/");
    if (c.IsEmpty()) return c;
    char full[MAX_PATH];
    if (!GetFullPathNameA(c, MAX_PATH, full, NULL)) return CString();
    c = full;
    c.TrimRight("\\/");
    return c;
}

// OpenSOWData under dir, or dir itself
static bool CheckOpenDataFolder(const CString& dirIn, CString& out)
{
    CString c = FullPath(dirIn);
    if (c.IsEmpty()) return false;
    if (FileExists(c + "\\OpenSOWData\\" SOW_DATA_MARKER)) { out = c + "\\OpenSOWData"; return true; }
    CString name = c.Mid(c.ReverseFind('\\') + 1);
    if (!_stricmp(name, "OpenSOWData") && FileExists(c + "\\" SOW_DATA_MARKER)) { out = c; return true; }
    return false;
}

// Folder holding the original Data\ (only for "Build assets")
static bool CheckOriginalData(const CString& dirIn, CString& out)
{
    CString c = FullPath(dirIn);
    if (c.IsEmpty() || !FileExists(c + "\\Data\\generic.file")) return false;
    out = c;
    return true;
}

static bool SearchUp(CString dir, bool (*check)(const CString&, CString&), CString& out)
{
    for (;;) {
        if (check(dir, out)) return true;
        int slash = dir.ReverseFind('\\');
        if (slash <= 0) return false;
        dir = dir.Left(slash);
    }
}

bool COpenSOWApp::LocateGameFolder()
{
    char cwd[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, cwd);
    CString found;
    m_bAssetsReady = SearchUp(ExeDir(), CheckOpenDataFolder, found) || CheckOpenDataFolder(cwd, found);
    if (!m_bAssetsReady) {
        // not built yet: OpenSOWData goes next to the original Data\ folder
        CString orig;
        if (!SearchUp(ExeDir(), CheckOriginalData, orig) && !CheckOriginalData(cwd, orig))
            return false;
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

// Original Data\ root (with trailing '\'), empty if not found
CString SowOriginalDataRoot()
{
    CString orig;
    if (SearchUp(ExeDir(), CheckOriginalData, orig)) return orig + "\\";
    CString parent = g_strCDRoot.Left(g_strCDRoot.GetLength() - 1);
    parent = parent.Left(parent.ReverseFind('\\') + 1);
    if (!parent.IsEmpty() && CheckOriginalData(parent, orig)) return orig + "\\";
    return CString();
}

static CString UserDir(const char* sub)
{
    CString d = g_strCDRoot + sub;
    if (GetFileAttributesA(g_strCDRoot) != INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesA(d) == INVALID_FILE_ATTRIBUTES)
        CreateDirectoryA(d, NULL);
    return d + "\\";
}
CString SowConfigDir()   { return UserDir("Config"); }
CString SowSaveGameDir() { return UserDir("SaveGame"); }
CString SowIniPath()     { return SowConfigDir() + "SOWApp.ini"; }

// ---------------------------------------------------------------------------
// Startup and main loop
// ---------------------------------------------------------------------------

BOOL COpenSOWApp::InitInstance()
{
    ParseOptions();
    m_bActive  = false;
    g_bStarted = true;

    bool haveFolder = LocateGameFolder();
    SowLog("---- OpenSOW start, OpenSOWData: %s%s", haveFolder ? (LPCSTR)g_strCDRoot : "(not found)",
           haveFolder && !m_bAssetsReady ? " (not built yet)" : "");
    if (!haveFolder) {
        AfxMessageBox("Game data not found.\n\nThe OpenSOWData folder must be in the game's folder or "
                      "one of its parent folders. To create it, put the original Data folder there and "
                      "use \"Build assets\" in the launcher.", MB_OK | MB_ICONERROR);
        return FALSE;
    }
    if (!m_bAssetsReady && g_opt.noLauncher) {
        AfxMessageBox("OpenSOWData has not been built yet.\n\nStart the game without -nolauncher and "
                      "use \"Build assets\".", MB_OK | MB_ICONERROR);
        return FALSE;
    }

    if (!g_opt.noLauncher) {
        CLauncherDlg dlg(NULL);
        if (dlg.DoModal() == IDCANCEL) return FALSE;
    }

    Sleep(500);
    CGameFrame* pFrame = new CGameFrame;
    m_pMainWnd = pFrame;
    pFrame->ShowWindow(SW_SHOWNORMAL);
    return TRUE;
}

// Create the D3D11 device up front. Frames are still drawn on the CPU and only
// presented through D3D11; GDI is the fallback when this fails.
void COpenSOWApp::InitGpu()
{
    if (!GpuPresent_Init(m_pMainWnd->m_hWnd)) {
        SowLog("D3D11 unavailable, using GDI present");
        return;
    }
    ID3D11Device* dev = GpuPresent_Device();
    IDXGIDevice* dxgi = NULL;
    IDXGIAdapter* adapter = NULL;
    DXGI_ADAPTER_DESC desc = {};
    if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgi)) &&
        SUCCEEDED(dxgi->GetAdapter(&adapter)))
        adapter->GetDesc(&desc);
    if (adapter) adapter->Release();
    if (dxgi) dxgi->Release();
    SowLog("D3D11 ready: %ls, feature level %x", desc.Description, (unsigned)dev->GetFeatureLevel());
}

int COpenSOWApp::Run()
{
    if (!GetGameFrame()->Init()) {
        SowLog("Init failed");
        GetGameFrame()->Shutdown();
        if (m_pMainWnd && ::IsWindow(m_pMainWnd->m_hWnd))
            m_pMainWnd->DestroyWindow();
        return 1;
    }
    SowLog("Init OK (%dx%d, pixel format %s)", g_screenW, g_screenH, g_pixelFormat == 1 ? "555" : "565");
    InitGpu();

    SetActive();
    ::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_NORMAL);
    ResetGameTimer();

    MSG msg;
    for (;;) {
        if (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT)
                return m_exitCode = (int)msg.wParam;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        else if (m_bActive) {
            if (!GetGameFrame()->Tick()) {
                SetInactive();
                RequestQuit();
            }
        }
        else
            WaitMessage();
    }
}

CGameFrame* COpenSOWApp::GetGameFrame()
{
    if (!m_pMainWnd) {
        MessageBeep(MB_ICONQUESTION);
        FatalError("FATAL ERROR: failed to GetGameFrame. (try to reboot and run the game again.)");
    }
    return (CGameFrame*)m_pMainWnd;
}

// ---------------------------------------------------------------------------
// Global helpers
// ---------------------------------------------------------------------------

void ResetGameTimer()
{
    g_dwStartTime = SowTimeUs();
}

bool RequestQuit()
{
    if (theApp.m_pMainWnd)
        return PostMessageA(theApp.m_pMainWnd->m_hWnd, WM_CLOSE, 0, 0) != 0;
    PostQuitMessage(0);
    return false;
}

bool FileExists(const CString& p)
{
    struct _stat st;
    return _stat(p, &st) == 0;
}

bool FatalError(const CString& msg)
{
    SowLog("ERROR: %s", (LPCSTR)msg);
    HWND h = theApp.m_pMainWnd ? theApp.m_pMainWnd->m_hWnd : NULL;
    MessageBoxA(h, "OpenSOW: " + msg, "Error", MB_ICONEXCLAMATION);
    return false;
}

// Reports the HRESULT code (originals mapped each code to a sentence)
static bool HrError(const char* api, const CString& msg, HRESULT hr)
{
    if (SUCCEEDED(hr)) return true;
    CString s;
    s.Format("%s\n%s error 0x%08lX", (LPCSTR)msg, api, (unsigned long)hr);
    return FatalError(s);
}
bool GfxError(const CString& msg, HRESULT hr) { HrError("Graphics", msg, hr); return false; }
bool DIError(const CString& msg, HRESULT hr)  { HrError("Input", msg, hr); return false; }
bool DSError(const CString& msg, HRESULT hr)  { HrError("Audio (XAudio2)", msg, hr); return false; }
