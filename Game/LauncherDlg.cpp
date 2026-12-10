// LauncherDlg.cpp - start window (616x353), plain Win32 modal dialog drawn with GDI (Windows only for now)
#include "LauncherDlg.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "Sound.h"
#include "AssetBuilder.h"
#include "Renderer.h"
#include "Ini.h"
#include <windowsx.h>
#include <wincodec.h>
#include <wrl/client.h>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "msimg32.lib")

using Microsoft::WRL::ComPtr;

#define IDR_LAUNCHER_BG   129
#define WM_APP_BUILD_DONE (WM_APP + 1)
#define IDC_GPU           1001

static const int   kWndW = 616, kWndH = 353;
static const char* kClick = "data\\sounds\\sfx\\cinky2\\tt-click.wav";
static const char* kLabels[] = { "LAUNCH", "BUILD ASSETS", "GITHUB", "EXIT" };
static const char* kGithubUrl = "https://github.com/yozozchomutova/OpenSOW/tree/main";
static const char* kGpuAuto = "Auto (high performance)";
static const RECT  kGpuRect = { kWndW - 266, kWndH - 28, kWndW - 6, kWndH - 6 };

// Embedded RCDATA image (jpg/png/bmp) -> 32-bit top-down DIB section
static HBITMAP LoadImageResource(int id)
{
    HRSRC res = FindResourceA(theApp.m_hInstance, MAKEINTRESOURCEA(id), (LPCSTR)RT_RCDATA);
    HGLOBAL mem = res ? LoadResource(theApp.m_hInstance, res) : NULL;
    BYTE* data = mem ? (BYTE*)LockResource(mem) : NULL;
    const DWORD size = res ? SizeofResource(theApp.m_hInstance, res) : 0;
    if (!data || !size) return NULL;

    const HRESULT hrCo = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    HBITMAP result = NULL;
    {
        ComPtr<IWICImagingFactory> fac;
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> dec;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> conv;
        UINT w = 0, h = 0;
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac))) &&
            SUCCEEDED(fac->CreateStream(&stream)) &&
            SUCCEEDED(stream->InitializeFromMemory(data, size)) &&
            SUCCEEDED(fac->CreateDecoderFromStream(stream.Get(), NULL, WICDecodeMetadataCacheOnDemand, &dec)) &&
            SUCCEEDED(dec->GetFrame(0, &frame)) &&
            SUCCEEDED(fac->CreateFormatConverter(&conv)) &&
            SUCCEEDED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone,
                                       NULL, 0.0, WICBitmapPaletteTypeCustom)) &&
            SUCCEEDED(conv->GetSize(&w, &h))) {
            BITMAPINFO bi = {};
            bi.bmiHeader = { sizeof bi.bmiHeader, (LONG)w, -(LONG)h, 1, 32 };
            void* bits = NULL;
            result = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
            if (result && FAILED(conv->CopyPixels(NULL, w * 4, w * h * 4, (BYTE*)bits))) {
                DeleteObject(result);
                result = NULL;
            }
        }
    }
    if (SUCCEEDED(hrCo)) CoUninitialize();
    return result;
}

static HFONT MakeFont(int h, int weight, DWORD quality, const char* face)
{
    return CreateFontA(-h, 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, quality, DEFAULT_PITCH, face);
}

static void DrawShadowText(HDC dc, const char* s, RECT r, UINT fmt, COLORREF col, int off)
{
    RECT sh = r;
    OffsetRect(&sh, off, off);
    SetTextColor(dc, RGB(40, 40, 40));
    DrawTextA(dc, s, -1, &sh, fmt);
    SetTextColor(dc, col);
    DrawTextA(dc, s, -1, &r, fmt);
}

// Shadowed label blended over dc at `alpha` (0..255)
static void DrawFadedText(HDC dc, HFONT font, const char* s, const RECT& r, COLORREF col, BYTE alpha)
{
    const UINT fmt = DT_CENTER | DT_VCENTER | DT_SINGLELINE;
    const int w = r.right - r.left, h = r.bottom - r.top;
    HDC tmp = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    HGDIOBJ oldBmp = SelectObject(tmp, bmp), oldFont = SelectObject(tmp, font);
    BitBlt(tmp, 0, 0, w, h, dc, r.left, r.top, SRCCOPY);
    SetBkMode(tmp, TRANSPARENT);
    DrawShadowText(tmp, s, RECT{ 0, 0, w, h }, fmt, col, 3);
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, alpha, 0 };
    AlphaBlend(dc, r.left, r.top, w, h, tmp, 0, 0, w, h, bf);
    SelectObject(tmp, oldFont);
    SelectObject(tmp, oldBmp);
    DeleteObject(bmp);
    DeleteDC(tmp);
}

CLauncherDlg::~CLauncherDlg()
{
    for (HGDIOBJ o : { (HGDIOBJ)m_bg, (HGDIOBJ)m_font, (HGDIOBJ)m_small })
        if (o) DeleteObject(o);
}

INT_PTR CLauncherDlg::DoModal()
{
    return DialogBoxParamA(theApp.m_hInstance, MAKEINTRESOURCEA(IDD_LAUNCHER), NULL, DlgProc, (LPARAM)this);
}

INT_PTR CALLBACK CLauncherDlg::DlgProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    CLauncherDlg* self = (CLauncherDlg*)GetWindowLongPtrA(h, DWLP_USER);
    if (msg == WM_INITDIALOG) {
        self = (CLauncherDlg*)lp;
        self->m_hWnd = h;
        SetWindowLongPtrA(h, DWLP_USER, (LONG_PTR)self);
        self->OnInit();
        return TRUE;
    }
    if (!self) return FALSE;
    const POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    switch (msg) {
    case WM_PAINT:       self->OnPaint(); return TRUE;
    case WM_MOUSEMOVE:   self->OnMouseMove(pt); return TRUE;
    case WM_MOUSELEAVE:  self->m_tracking = false; self->OnMouseMove(POINT{ -1, -1 }); return TRUE;
    case WM_LBUTTONDOWN: self->OnClick(pt); return TRUE;
    case WM_APP_BUILD_DONE: self->OnBuildDone(); return TRUE;
    case WM_CLOSE:       if (!self->m_building) EndDialog(h, IDCANCEL); return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) == IDC_GPU && HIWORD(wp) == CBN_SELCHANGE) { self->OnGpuChanged(); return TRUE; }
        if (LOWORD(wp) != IDOK && LOWORD(wp) != IDCANCEL) return FALSE;
        if (!self->m_building) EndDialog(h, LOWORD(wp));
        return TRUE;
    case WM_ERASEBKGND:
    case WM_SETCURSOR:
        if (msg == WM_SETCURSOR) SetCursor(LoadCursor(NULL, self->m_hover >= 0 ? IDC_HAND : IDC_ARROW));
        SetWindowLongPtrA(h, DWLP_MSGRESULT, TRUE);
        return TRUE;
    }
    return FALSE;
}

void CLauncherDlg::OnInit()
{
    HICON icon = theApp.LoadIcon(128);
    SendMessageA(m_hWnd, WM_SETICON, ICON_BIG,   (LPARAM)icon);
    SendMessageA(m_hWnd, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    SetWindowTextA(m_hWnd, "OpenSOW");
    for (HWND c = GetWindow(m_hWnd, GW_CHILD); c; ) {   // drop template controls
        HWND next = GetWindow(c, GW_HWNDNEXT);
        DestroyWindow(c);
        c = next;
    }

    m_bg    = LoadImageResource(IDR_LAUNCHER_BG);
    m_font  = MakeFont(40, FW_BOLD, ANTIALIASED_QUALITY, "Arial");
    m_small = MakeFont(11, FW_NORMAL, CLEARTYPE_QUALITY, "Segoe UI");

    InitGpuList();

    const int w = 420, h = 56, gap = 2, x = (kWndW - w) / 2;
    for (int i = 0, y = 96; i < BTN_COUNT; ++i, y += h + gap)
        SetRect(&m_btn[i], x, y, x + w, y + h);

    // client area kWndW x kWndH, centred on the work area
    RECT rc = { 0, 0, kWndW, kWndH }, work = {};
    AdjustWindowRectEx(&rc, (DWORD)GetWindowLongA(m_hWnd, GWL_STYLE), FALSE, (DWORD)GetWindowLongA(m_hWnd, GWL_EXSTYLE));
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    SetWindowPos(m_hWnd, NULL, work.left + ((work.right - work.left) - (rc.right - rc.left)) / 2, work.top + ((work.bottom - work.top) - (rc.bottom - rc.top)) / 2,
                 (rc.right - rc.left), (rc.bottom - rc.top), SWP_NOZORDER);
}

int CLauncherDlg::HitTest(POINT pt) const
{
    for (int i = 0; i < BTN_COUNT; ++i)
        if (PtInRect(&m_btn[i], pt)) return i;
    return -1;
}

void CLauncherDlg::OnPaint()
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(m_hWnd, &ps);
    HDC buf = CreateCompatibleDC(dc);                // double-buffered
    HBITMAP bb = CreateCompatibleBitmap(dc, kWndW, kWndH);
    HGDIOBJ oldBB = SelectObject(buf, bb);

    RECT full = { 0, 0, kWndW, kWndH };
    FillRect(buf, &full, (HBRUSH)GetStockObject(BLACK_BRUSH));
    if (m_bg) {
        HDC mem = CreateCompatibleDC(dc);
        HGDIOBJ old = SelectObject(mem, m_bg);
        BitBlt(buf, 0, 0, kWndW, kWndH, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteDC(mem);
    }
    SetBkMode(buf, TRANSPARENT);

    // hovered: white and opaque, others: grey at 60%
    HGDIOBJ oldFont = SelectObject(buf, m_font);
    for (int i = 0; i < BTN_COUNT; ++i) {
        const char* label = i == BTN_BUILD && m_building ? "BUILDING..." : kLabels[i];
        if (i == m_hover && !m_building)
            DrawShadowText(buf, label, m_btn[i], DT_CENTER | DT_VCENTER | DT_SINGLELINE, RGB(255, 255, 255), 3);
        else
            DrawFadedText(buf, m_font, label, m_btn[i], m_building ? RGB(110, 110, 110) : RGB(200, 200, 200), 153);
    }

    SelectObject(buf, m_small);
    RECT vr = { 6, kWndH - 20, kWndW / 2, kWndH - 4 };
    DrawShadowText(buf, "v" SOW_PROJECT_VERSION, vr, DT_LEFT | DT_BOTTOM | DT_SINGLELINE, RGB(220, 220, 220), 1);
    RECT gr = { kGpuRect.left - 40, kGpuRect.top, kGpuRect.left - 6, kGpuRect.bottom };
    DrawShadowText(buf, "GPU", gr, DT_RIGHT | DT_VCENTER | DT_SINGLELINE, RGB(220, 220, 220), 1);
    SelectObject(buf, oldFont);

    BitBlt(dc, 0, 0, kWndW, kWndH, buf, 0, 0, SRCCOPY);
    SelectObject(buf, oldBB);
    DeleteObject(bb);
    DeleteDC(buf);
    EndPaint(m_hWnd, &ps);
}

void CLauncherDlg::OnMouseMove(POINT pt)
{
    if (!m_tracking && pt.x >= 0) {
        TRACKMOUSEEVENT tme = { sizeof tme, TME_LEAVE, m_hWnd, 0 };
        m_tracking = TrackMouseEvent(&tme) != FALSE;
    }
    const int hover = HitTest(pt);
    if (hover != m_hover) {
        m_hover = hover;
        InvalidateRect(m_hWnd, NULL, FALSE);
    }
}

void CLauncherDlg::OnClick(POINT pt)
{
    const int btn = m_building ? -1 : HitTest(pt);  // no input while building
    if (btn < 0) return;
    g_Sound.PlayFile(kClick);
    switch (btn) {
    case BTN_LAUNCH:
        if (theApp.m_bAssetsReady) EndDialog(m_hWnd, IDOK);
        else MessageBoxA(m_hWnd, ("OpenSOWData has not been built yet:\n" + g_strCDRoot +
                         "\n\nUse \"Build assets\" first.").c_str(), "Launch", MB_OK | MB_ICONEXCLAMATION);
        break;
    case BTN_BUILD:  StartBuild(); break;
    case BTN_GITHUB: SowOpenUrl(kGithubUrl); break;
    case BTN_EXIT:   SDL_Delay(100); EndDialog(m_hWnd, IDCANCEL); break;
    }
}

// Build assets: original Data\ -> OpenSOWData\ (Config\ and SaveGame\ are kept).
// The only place that reads Data\.
void CLauncherDlg::StartBuild()
{
    const std::string root = SowOriginalDataRoot();
    if (root.empty()) {
        MessageBoxA(m_hWnd, "The original Data folder (with Data\\generic.file) was not found next to "
                    "the game or OpenSOWData.", "Build assets", MB_OK | MB_ICONERROR);
        return;
    }
    const std::string msg = "Export the original game data into open formats?\n\n"
                        "From: " + root + "Data\\\nTo: " + g_strCDRoot + "\n\n"
                        "Existing files there will be overwritten (settings and savegames are kept).";
    if (MessageBoxA(m_hWnd, msg.c_str(), "Build assets", MB_YESNO | MB_ICONQUESTION) != IDYES) return;

    m_buildRoot = root;
    m_building = true;
    m_hover = -1;
    InvalidateRect(m_hWnd, NULL, FALSE);
    auto worker = [](void* p) -> int {
        CLauncherDlg* self = (CLauncherDlg*)p;
        AssetBuildResult r = BuildAssets(self->m_buildRoot, g_strCDRoot);
        self->m_buildOk = r.ok;
        self->m_buildMsg = r.message;
        PostMessageA(self->m_hWnd, WM_APP_BUILD_DONE, 0, 0);
        return 0;
    };
    if (SDL_Thread* t = SDL_CreateThread(worker, "BuildAssets", this)) { SDL_DetachThread(t); return; }
    m_building = false;
    MessageBoxA(m_hWnd, "Cannot start the build.", "Build assets", MB_OK | MB_ICONERROR);
}

void CLauncherDlg::OnBuildDone()
{
    m_building = false;
    theApp.RecheckAssets();                          // Launch works once the marker is there
    InvalidateRect(m_hWnd, NULL, FALSE);
    const std::string text = (m_buildOk ? "Assets built successfully.\n\n" : "Building assets failed.\n\n") + m_buildMsg;
    MessageBoxA(m_hWnd, text.c_str(), "Build assets", MB_OK | (m_buildOk ? MB_ICONINFORMATION : MB_ICONERROR));
}

// GPU used by the game: [Display] Gpu in SOWApp.ini, empty = high performance GPU
void CLauncherDlg::InitGpuList()
{
    SetWindowLongA(m_hWnd, GWL_STYLE, GetWindowLongA(m_hWnd, GWL_STYLE) | WS_CLIPCHILDREN);
    m_gpu = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | CBS_DROPDOWNLIST,
                            kGpuRect.left, kGpuRect.top, kGpuRect.right - kGpuRect.left, 200,
                            m_hWnd, (HMENU)IDC_GPU, theApp.m_hInstance, NULL);
    SendMessageA(m_gpu, WM_SETFONT, (WPARAM)m_small, FALSE);
    const std::string cur = IniGetString(SowIniPath(), "Display", "Gpu");
    SendMessageA(m_gpu, CB_ADDSTRING, 0, (LPARAM)kGpuAuto);
    int sel = 0;
    for (const std::string& name : Gfx::Adapters()) {
        const int i = (int)SendMessageA(m_gpu, CB_ADDSTRING, 0, (LPARAM)name.c_str());
        if (name == cur) sel = i;
    }
    SendMessageA(m_gpu, CB_SETCURSEL, sel, 0);
}

void CLauncherDlg::OnGpuChanged()
{
    const int sel = (int)SendMessageA(m_gpu, CB_GETCURSEL, 0, 0);
    char name[256] = {};
    if (sel > 0) SendMessageA(m_gpu, CB_GETLBTEXT, sel, (LPARAM)name);
    IniSetString(SowIniPath(), "Display", "Gpu", name);
}
