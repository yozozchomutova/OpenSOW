// LauncherDlg.cpp - start window (616x353): SDL window + SDL renderer, text from Font.h
#include "LauncherDlg.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "Sound.h"
#include "AssetBuilder.h"
#include "Renderer.h"
#include "Font.h"
#include "Ini.h"
#include "Datasets.h"
#include "stb/stb_image.h"
#include "LauncherBcg.inc"                            // kLauncherBcg: the background JPEG

static const int   kWndW = 616, kWndH = 353;
static const int   kComboItemH = 18;
static const char* kClick = "data/sounds/sfx/cinky2/tt-click.wav";
static const char* kLabels[] = { "LAUNCH", "BUILD ASSETS", "MANAGE DS", "GITHUB", "EXIT" };
static const char* kGithubUrl = "https://github.com/yozozchomutova/OpenSOW/tree/main";
enum { COMBO_MONITOR, COMBO_GPU, COMBO_COUNT };      // drop-downs, lists open upwards
static const char* kComboLabel[COMBO_COUNT] = { "Monitor", "GPU" };
static const char* kComboAuto[COMBO_COUNT]  = { "Primary", "Auto (high performance)" };
static const RECT  kComboRect[COMBO_COUNT] = { { kWndW - 266, kWndH - 54, kWndW - 6, kWndH - 32 },
                                               { kWndW - 266, kWndH - 28, kWndW - 6, kWndH - 6 } };
static const int   kComboLabelW = 46;            // label left of the box
enum { DS_BODY, DS_UP, DS_DOWN, DS_TOGGLE, DS_DONE };   // parts of the dataset manager
static const int   kDsItemH = 46;
static const RECT  kDsList[2] = { { 8, 34, 304, 316 }, { 312, 34, 608, 316 } };   // enabled, disabled
static const RECT  kDsDone = { kWndW / 2 - 60, 322, kWndW / 2 + 60, 348 };
static const int   kDsVisible = (316 - 34) / kDsItemH;

static bool InRect(const RECT& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

static SDL_FRect FRect(const RECT& r)
{
    return SDL_FRect{ (float)r.left, (float)r.top, (float)(r.right - r.left), (float)(r.bottom - r.top) };
}

static void FillRect(SDL_Renderer* rd, const RECT& r, COLORREF c, BYTE a = 255)
{
    SDL_SetRenderDrawColor(rd, GetRValue(c), GetGValue(c), GetBValue(c), a);
    const SDL_FRect f = FRect(r);
    SDL_RenderFillRect(rd, &f);
}

static void FrameRect(SDL_Renderer* rd, const RECT& r, COLORREF c)
{
    SDL_SetRenderDrawColor(rd, GetRValue(c), GetGValue(c), GetBValue(c), 255);
    const SDL_FRect f = FRect(r);
    SDL_RenderRect(rd, &f);
}

// <dataset>\Launcher.jpg (mods), else the embedded picture
static SDL_Texture* LoadBackground(SDL_Renderer* rd)
{
    std::vector<BYTE> file;
    const BYTE* data = kLauncherBcg;
    int size = (int)sizeof kLauncherBcg;
    if (ReadFileBytes(Datasets_Resolve("Launcher.jpg"), file) && !file.empty()) { data = file.data(); size = (int)file.size(); }
    int w = 0, h = 0, n = 0;
    BYTE* px = stbi_load_from_memory(data, size, &w, &h, &n, 4);
    if (!px) return NULL;
    SDL_Texture* t = NULL;
    if (SDL_Surface* s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, px, w * 4)) {
        t = SDL_CreateTextureFromSurface(rd, s);
        SDL_DestroySurface(s);
    }
    stbi_image_free(px);
    return t;
}

CLauncherDlg::~CLauncherDlg()
{
    for (auto& t : m_texts) SDL_DestroyTexture(t.second);
    for (auto& t : m_icons) if (t.second) SDL_DestroyTexture(t.second);
    if (m_bg) SDL_DestroyTexture(m_bg);
    if (m_renderer) SDL_DestroyRenderer(m_renderer);
    if (m_window) SDL_DestroyWindow(m_window);
    if (m_hand) SDL_DestroyCursor(m_hand);
    if (m_arrow) SDL_DestroyCursor(m_arrow);
    Font_Free(m_font);
    Font_Free(m_small);
    Font_Free(m_bold);
}

bool CLauncherDlg::Create()
{
    m_window = SDL_CreateWindow("OpenSOW", kWndW, kWndH, SDL_WINDOW_BORDERLESS | SDL_WINDOW_HIDDEN);
    if (!m_window) return false;
    m_renderer = SDL_CreateRenderer(m_window, NULL);
    if (!m_renderer) return false;
    SDL_SetRenderLogicalPresentation(m_renderer, kWndW, kWndH, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_SetRenderVSync(m_renderer, 1);
    SDL_SetWindowPosition(m_window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_SetWindowHitTest(m_window, HitTestCb, this);   // drag the borderless window by its background

    m_bg    = LoadBackground(m_renderer);
    m_font  = Font_Create(-40, true, "Arial");
    m_small = Font_Create(-11, false, "Segoe UI");
    m_bold  = Font_Create(-13, true, "Segoe UI");
    m_hand  = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
    m_arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
    InitCombos();

    const int w = 420, h = 46, gap = 2, x = (kWndW - w) / 2;
    for (int i = 0, y = 88; i < BTN_COUNT; ++i, y += h + gap)
        SetRect(&m_btn[i], x, y, x + w, y + h);
    return true;
}

int CLauncherDlg::DoModal()
{
    if (!Create()) {                                 // no launcher: start straight away when possible
        SowLog("Launcher window failed: %s", SDL_GetError());
        return theApp.m_bAssetsReady ? IDOK : IDCANCEL;
    }
    Paint();
    SDL_ShowWindow(m_window);
    SDL_RaiseWindow(m_window);

    while (!m_result) {
        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, 50)) {
            do {
                SDL_ConvertEventToRenderCoordinates(m_renderer, &e);
                switch (e.type) {
                case SDL_EVENT_QUIT:
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                    if (m_dsOpen) CloseDatasets();
                    if (!m_building) m_result = IDCANCEL;
                    break;
                case SDL_EVENT_MOUSE_MOTION:
                    OnMouseMove((int)e.motion.x, (int)e.motion.y);
                    break;
                case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                    OnMouseMove(-1, -1);
                    break;
                case SDL_EVENT_MOUSE_BUTTON_DOWN:
                    if (e.button.button == SDL_BUTTON_LEFT) OnClick((int)e.button.x, (int)e.button.y);
                    break;
                case SDL_EVENT_MOUSE_WHEEL:
                    if (m_dsOpen) DsWheel((int)e.wheel.mouse_x, (int)e.wheel.mouse_y, e.wheel.y);
                    break;
                case SDL_EVENT_KEY_DOWN:
                    if (m_dsOpen) {
                        if (e.key.key == SDLK_ESCAPE) CloseDatasets();
                    } else if (e.key.key == SDLK_ESCAPE) {
                        if (m_comboOpen >= 0) m_comboOpen = -1;
                        else if (!m_building) m_result = IDCANCEL;
                    } else if (e.key.key == SDLK_RETURN && !m_building && theApp.m_bAssetsReady) {
                        m_result = IDOK;
                    }
                    break;
                }
            } while (!m_result && SDL_PollEvent(&e));
        }
        if (m_buildDone.exchange(false)) OnBuildDone();
        if (!m_result) Paint();
    }
    SDL_HideWindow(m_window);
    return m_result;
}

SDL_HitTestResult SDLCALL CLauncherDlg::HitTestCb(SDL_Window*, const SDL_Point* pt, void* user)
{
    const CLauncherDlg* self = (const CLauncherDlg*)user;
    if (self->m_building) return SDL_HITTEST_DRAGGABLE;
    if (self->m_dsOpen) return pt->y < kDsList[0].top - 2 ? SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
    for (const RECT& c : kComboRect) {
        const RECT r = { c.left - kComboLabelW, c.top, c.right, c.bottom };
        if (InRect(r, pt->x, pt->y)) return SDL_HITTEST_NORMAL;
    }
    if (self->m_comboOpen >= 0 || self->HitTest(pt->x, pt->y) >= 0) return SDL_HITTEST_NORMAL;
    return SDL_HITTEST_DRAGGABLE;
}

int CLauncherDlg::HitTest(int x, int y) const
{
    for (int i = 0; i < BTN_COUNT; ++i)
        if (InRect(m_btn[i], x, y)) return i;
    return -1;
}

int CLauncherDlg::ComboAt(int x, int y) const
{
    for (int c = 0; c < COMBO_COUNT; ++c)
        if (InRect(kComboRect[c], x, y)) return c;
    return -1;
}

int CLauncherDlg::ComboItemAt(int x, int y) const
{
    if (m_comboOpen < 0) return -1;
    const RECT& box = kComboRect[m_comboOpen];
    const int n = (int)m_combo[m_comboOpen].items.size();
    for (int i = 0; i < n; ++i) {
        const RECT r = { box.left, box.top - (n - i) * kComboItemH, box.right, box.top - (n - i - 1) * kComboItemH };
        if (InRect(r, x, y)) return i;
    }
    return -1;
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

void CLauncherDlg::DrawText(const char* s, const RECT& r, SowFont* font, COLORREF col, UINT fmt, BYTE alpha)
{
    if (!font || !s || !*s) return;
    const std::string key = StrFormat("%p|", (void*)font) + s;
    SDL_Texture*& t = m_texts[key];
    int w = 0, h = 0;
    if (!t) {
        const std::vector<BYTE> cov = Font_Coverage(font, Font_Unicode(s), 0, 0, w, h);
        std::vector<Uint32> px(cov.size());
        for (size_t i = 0; i < cov.size(); ++i) px[i] = (Uint32)cov[i] << 24 | 0xFFFFFF;
        t = SDL_CreateTexture(m_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, w, h);
        if (!t) return;
        SDL_UpdateTexture(t, NULL, px.data(), w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    }
    float fw = 0, fh = 0;
    SDL_GetTextureSize(t, &fw, &fh);
    w = (int)fw; h = (int)fh;
    int x = r.left, y = r.top;
    if (fmt & DT_CENTER)     x = (r.left + r.right - w) / 2;
    else if (fmt & DT_RIGHT) x = r.right - w;
    if (fmt & DT_VCENTER)     y = (r.top + r.bottom - h) / 2;
    else if (fmt & DT_BOTTOM) y = r.bottom - h;
    SDL_SetTextureColorMod(t, GetRValue(col), GetGValue(col), GetBValue(col));
    SDL_SetTextureAlphaMod(t, alpha);
    const SDL_FRect dst = { (float)x, (float)y, fw, fh };
    SDL_RenderTexture(m_renderer, t, NULL, &dst);
}

void CLauncherDlg::DrawShadowText(const char* s, const RECT& r, SowFont* font, COLORREF col, UINT fmt, int off, BYTE alpha)
{
    RECT sh = r;
    OffsetRect(&sh, off, off);
    DrawText(s, sh, font, RGB(40, 40, 40), fmt, alpha);
    DrawText(s, r, font, col, fmt, alpha);
}

void CLauncherDlg::Paint()
{
    if (m_texts.size() > 256) {                      // changing texts (build progress) pile up
        for (auto& t : m_texts) SDL_DestroyTexture(t.second);
        m_texts.clear();
    }
    SDL_SetRenderDrawBlendMode(m_renderer, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(m_renderer, 0, 0, 0, 255);
    SDL_RenderClear(m_renderer);
    if (m_bg) SDL_RenderTexture(m_renderer, m_bg, NULL, NULL);
    if (m_dsOpen) {
        PaintDatasets();
        SDL_RenderPresent(m_renderer);
        return;
    }

    // hovered: white and opaque, others: grey at 60%
    const UINT center = DT_CENTER | DT_VCENTER | DT_SINGLELINE;
    for (int i = 0; i < BTN_COUNT && !m_building; ++i) {   // the build progress takes their place
        if (i == m_hover) DrawShadowText(kLabels[i], m_btn[i], m_font, RGB(255, 255, 255), center, 3);
        else              DrawShadowText(kLabels[i], m_btn[i], m_font, RGB(200, 200, 200), center, 3, 153);
    }

    const RECT vr = { 6, kWndH - 20, kWndW / 2, kWndH - 4 };
    DrawShadowText("v" SOW_PROJECT_VERSION, vr, m_small, RGB(220, 220, 220), DT_LEFT | DT_BOTTOM | DT_SINGLELINE, 1);
    for (int c = 0; c < COMBO_COUNT; ++c) if (c != m_comboOpen) PaintCombo(c);
    if (m_comboOpen >= 0) PaintCombo(m_comboOpen);   // open list on top
    if (m_building) PaintBuild();
    SDL_RenderPresent(m_renderer);
}

void CLauncherDlg::PaintBuild()
{
    std::string item;
    int percent;
    {
        std::lock_guard<std::mutex> lock(m_buildLock);
        item = m_buildItem;
        percent = m_buildPercent;
    }
    const COLORREF white = RGB(255, 255, 255);
    const UINT center = DT_CENTER | DT_VCENTER | DT_SINGLELINE;
    FillRect(m_renderer, RECT{ 0, 0, kWndW, kWndH }, RGB(0, 0, 0), 128);

    DrawText("BUILDING ASSETS", RECT{ 0, 110, kWndW, 160 }, m_font, white, center);
    DrawText(StrFormat("%d%%", percent).c_str(), RECT{ 0, 160, kWndW, 210 }, m_font, white, center);
    const RECT bar = { 108, 216, kWndW - 108, 230 };
    FillRect(m_renderer, RECT{ bar.left, bar.top, bar.left + (bar.right - bar.left) * percent / 100, bar.bottom }, white);
    FrameRect(m_renderer, bar, white);
    const RECT ir = { 20, 238, kWndW - 20, 260 };
    DrawText(Font_Ellipsis(m_bold, item.c_str(), ir.right - ir.left).c_str(), ir, m_bold, white, center);
}

// drop-down: label, box with the choice and an arrow, the list opens upwards
void CLauncherDlg::PaintCombo(int c)
{
    const RECT& box = kComboRect[c];
    const Combo& cb = m_combo[c];
    const RECT lr = { box.left - kComboLabelW, box.top, box.left - 6, box.bottom };
    DrawShadowText(kComboLabel[c], lr, m_small, RGB(220, 220, 220), DT_RIGHT | DT_VCENTER | DT_SINGLELINE, 1);

    FillRect(m_renderer, box, RGB(25, 25, 25), 230);
    FrameRect(m_renderer, box, RGB(120, 120, 120));
    RECT tr = box;
    tr.left += 6; tr.right -= 20;
    const std::string cur = Font_Ellipsis(m_small, cb.items[cb.sel].c_str(), tr.right - tr.left);
    DrawText(cur.c_str(), tr, m_small, RGB(230, 230, 230), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    const float ax = (float)box.right - 12, ay = (float)(box.top + box.bottom) / 2;
    const SDL_FColor ac = { 0.85f, 0.85f, 0.85f, 1.f };
    const SDL_Vertex arrow[3] = { { { ax - 4, ay - 2 }, ac, { 0, 0 } }, { { ax + 4, ay - 2 }, ac, { 0, 0 } },
                                  { { ax, ay + 3 }, ac, { 0, 0 } } };
    SDL_RenderGeometry(m_renderer, NULL, arrow, 3, NULL, 0);
    if (c != m_comboOpen) return;

    const int n = (int)cb.items.size();
    const RECT list = { box.left, box.top - n * kComboItemH, box.right, box.top };
    FillRect(m_renderer, list, RGB(20, 20, 20), 245);
    for (int i = 0; i < n; ++i) {
        RECT r = { list.left, list.top + i * kComboItemH, list.right, list.top + (i + 1) * kComboItemH };
        if (i == m_comboHover) FillRect(m_renderer, r, RGB(60, 90, 60));
        r.left += 6; r.right -= 6;
        const std::string name = Font_Ellipsis(m_small, cb.items[i].c_str(), r.right - r.left);
        DrawText(name.c_str(), r, m_small, i == cb.sel ? RGB(160, 255, 160) : RGB(220, 220, 220),
                 DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
    FrameRect(m_renderer, list, RGB(120, 120, 120));
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

void CLauncherDlg::OnMouseMove(int x, int y)
{
    if (m_building) { SDL_SetCursor(m_arrow); return; }
    if (m_dsOpen) {
        m_dsHover = DsHitTest(x, y);
        SDL_SetCursor(m_dsHover.part >= DS_UP ? m_hand : m_arrow);
        return;
    }
    m_hover = m_comboOpen >= 0 ? -1 : HitTest(x, y);
    m_comboHover = ComboItemAt(x, y);
    const bool hand = m_hover >= 0 || m_comboHover >= 0 || ComboAt(x, y) >= 0;
    SDL_SetCursor(hand ? m_hand : m_arrow);
}

void CLauncherDlg::OnClick(int x, int y)
{
    if (m_building) return;                          // no input while building
    if (m_dsOpen) { DsClick(x, y); return; }
    if (m_comboOpen >= 0) {                          // any click closes the list
        const int item = ComboItemAt(x, y);
        const int c = m_comboOpen;
        m_comboOpen = -1;
        if (item >= 0) SelectItem(c, item);
        OnMouseMove(x, y);
        return;
    }
    if (const int c = ComboAt(x, y); c >= 0) {
        m_comboOpen = c;
        OnMouseMove(x, y);
        return;
    }
    const int btn = HitTest(x, y);
    if (btn < 0) return;
    g_Sound.PlayFile(kClick);
    switch (btn) {
    case BTN_LAUNCH:
        if (theApp.m_bAssetsReady) m_result = IDOK;
        else SowShowMessageBox(m_window, "Launch", ("OpenSOWData has not been built yet:\n" + g_strCDRoot +
                               "\n\nUse \"Build assets\" first.").c_str(), MB_OK | MB_ICONEXCLAMATION);
        break;
    case BTN_BUILD:  StartBuild(); break;
    case BTN_DATASETS: OpenDatasets(); break;
    case BTN_GITHUB: SowOpenUrl(kGithubUrl); break;
    case BTN_EXIT:   SDL_Delay(100); m_result = IDCANCEL; break;
    }
}

// Build assets: original Data\ -> OpenSOWData\Stock_DS\ (user files and mods are kept).
// The only place that reads Data\.
void CLauncherDlg::StartBuild()
{
    const std::string root = SowOriginalDataRoot();
    if (root.empty()) {
        SowShowMessageBox(m_window, "Build assets", "The original Data folder (with Data/generic.file) was not found next to "
                          "the game or OpenSOWData.", MB_OK | MB_ICONERROR);
        return;
    }
    const std::string msg = "Export the original game data into open formats?\n\n"
                        "From: " + root + "Data\\\nTo: " + Datasets_StockDir() + "\n\n"
                        "The Stock_DS folder is deleted and built again. Settings, savegames, custom levels and mods are kept.";
    if (SowShowMessageBox(m_window, "Build assets", msg.c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES) return;

    // game version: menu UI differs slightly between 1.3 and 1.6
    const SDL_MessageBoxButtonData verBtn[] = {
        { 0, 1, "1.3" },
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 2, "1.6" },
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel" },
    };
    const SDL_MessageBoxData verData = { SDL_MESSAGEBOX_INFORMATION | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT, m_window,
        "Build assets", "Which version of State of War is the original Data folder from?", 3, verBtn, NULL };
    int ver = 0;
    if (!SDL_ShowMessageBox(&verData, &ver) || ver == 0) return;
    m_buildVersion = ver == 1 ? "1.3" : "1.6";

    m_buildRoot = root;
    m_buildItem.clear();
    m_buildPercent = 0;
    m_building = true;
    m_hover = -1;
    auto worker = [](void* p) -> int {
        CLauncherDlg* self = (CLauncherDlg*)p;
        AssetBuildResult r = BuildAssets(self->m_buildRoot, g_strCDRoot, self->m_buildVersion,
            [self](const std::string& what, int percent) {
                std::lock_guard<std::mutex> lock(self->m_buildLock);
                self->m_buildItem = what;
                self->m_buildPercent = percent;
            });
        self->m_buildOk = r.ok;
        self->m_buildMsg = r.message;
        self->m_buildDone = true;
        return 0;
    };
    if (SDL_Thread* t = SDL_CreateThread(worker, "BuildAssets", this)) { SDL_DetachThread(t); return; }
    m_building = false;
    SowShowMessageBox(m_window, "Build assets", "Cannot start the build.", MB_OK | MB_ICONERROR);
}

void CLauncherDlg::OnBuildDone()
{
    m_building = false;
    theApp.RecheckAssets();                          // Launch works once the marker is there
    Paint();
    const std::string text = (m_buildOk ? "Assets built successfully.\n\n" : "Building assets failed.\n\n") + m_buildMsg;
    SowShowMessageBox(m_window, "Build assets", text.c_str(), MB_OK | (m_buildOk ? MB_ICONINFORMATION : MB_ICONERROR));
}

// [Display] in playerSettings.cfg: Monitor = 1-based display index (0 = primary),
// Gpu = adapter name (empty = high performance GPU)
void CLauncherDlg::InitCombos()
{
    for (int c = 0; c < COMBO_COUNT; ++c) {
        m_combo[c].items.assign(1, kComboAuto[c]);
        m_combo[c].sel = 0;
    }

    Combo& mon = m_combo[COMBO_MONITOR];
    int count = 0;
    if (SDL_DisplayID* ids = SDL_GetDisplays(&count)) {
        for (int i = 0; i < count; ++i) {
            const char* name = SDL_GetDisplayName(ids[i]);
            SDL_Rect b = {};
            SDL_GetDisplayBounds(ids[i], &b);
            mon.items.push_back(StrFormat("%d: %s (%dx%d)", i + 1, name ? name : "Display", b.w, b.h));
        }
        SDL_free(ids);
    }
    const int m = IniGetInt(SowIniPath(), "Display", "Monitor", 0);
    if (m > 0 && m < (int)mon.items.size()) mon.sel = m;

    Combo& gpu = m_combo[COMBO_GPU];
    const std::string cur = IniGetString(SowIniPath(), "Display", "Gpu");
    for (const std::string& name : Gfx::Adapters()) {
        if (name == cur) gpu.sel = (int)gpu.items.size();
        gpu.items.push_back(name);
    }
}

void CLauncherDlg::SelectItem(int c, int i)
{
    if (i < 0 || i >= (int)m_combo[c].items.size()) return;
    m_combo[c].sel = i;
    if (c == COMBO_MONITOR) IniSetInt(SowIniPath(), "Display", "Monitor", i);
    else IniSetString(SowIniPath(), "Display", "Gpu", i > 0 ? m_combo[c].items[i].c_str() : "");
}

// ---------------------------------------------------------------------------
// Manage DS: enabled datasets (left, top = highest priority) and disabled ones (right)
// ---------------------------------------------------------------------------

static RECT DsItemRect(int list, int visibleRow)
{
    const RECT& l = kDsList[list];
    const int top = l.top + visibleRow * kDsItemH;
    return RECT{ l.left, top, l.right, top + kDsItemH };
}

// hover buttons of an item: up / down (enabled list only) and enable / disable
static RECT DsPartRect(int list, const RECT& item, int part)
{
    const int r = item.right - 4, t = item.top;
    if (part == DS_UP)   return RECT{ r - 18, t + 4, r, t + 22 };
    if (part == DS_DOWN) return RECT{ r - 18, t + 24, r, t + 42 };
    return list == 0 ? RECT{ r - 42, t + 14, r - 24, t + 32 } : RECT{ r - 18, t + 14, r, t + 32 };
}

// filled triangle in r: 0 up, 1 down, 2 left, 3 right
static void DrawArrow(SDL_Renderer* rd, const RECT& r, int dir, COLORREF c)
{
    const float cx = (r.left + r.right) / 2.f, cy = (r.top + r.bottom) / 2.f, s = 4.f;
    SDL_FPoint p[3];
    switch (dir) {
    case 0:  p[0] = { cx - s, cy + s / 2 }; p[1] = { cx + s, cy + s / 2 }; p[2] = { cx, cy - s / 2 - 1 }; break;
    case 1:  p[0] = { cx - s, cy - s / 2 }; p[1] = { cx + s, cy - s / 2 }; p[2] = { cx, cy + s / 2 + 1 }; break;
    case 2:  p[0] = { cx + s / 2, cy - s }; p[1] = { cx + s / 2, cy + s }; p[2] = { cx - s / 2 - 1, cy }; break;
    default: p[0] = { cx - s / 2, cy - s }; p[1] = { cx - s / 2, cy + s }; p[2] = { cx + s / 2 + 1, cy }; break;
    }
    const SDL_FColor fc = { GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f, 1.f };
    const SDL_Vertex v[3] = { { p[0], fc, { 0, 0 } }, { p[1], fc, { 0, 0 } }, { p[2], fc, { 0, 0 } } };
    SDL_RenderGeometry(rd, NULL, v, 3, NULL, 0);
}

std::vector<int> CLauncherDlg::DsRows(int list) const
{
    std::vector<int> rows;
    const std::vector<SowDataset>& all = Datasets_List();
    for (int i = 0; i < (int)all.size(); ++i)
        if (all[i].enabled == (list == 0)) rows.push_back(i);
    return rows;
}

SDL_Texture* CLauncherDlg::DsIcon(const std::string& folder, const std::string& dir)
{
    auto it = m_icons.find(folder);
    if (it != m_icons.end()) return it->second;
    SDL_Texture* t = NULL;
    std::vector<BYTE> file;
    int w = 0, h = 0, n = 0;
    BYTE* px = ReadFileBytes(dir + "icon.png", file) && !file.empty()
             ? stbi_load_from_memory(file.data(), (int)file.size(), &w, &h, &n, 4) : NULL;
    if (px) {
        if (SDL_Surface* s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, px, w * 4)) {
            t = SDL_CreateTextureFromSurface(m_renderer, s);
            SDL_DestroySurface(s);
        }
        stbi_image_free(px);
    }
    m_icons[folder] = t;
    return t;
}

void CLauncherDlg::OpenDatasets()
{
    Datasets_Load();                                 // rescan: folders may have been added
    for (auto& t : m_icons) if (t.second) SDL_DestroyTexture(t.second);
    m_icons.clear();
    m_dsOpen = true;
    m_dsChanged = false;
    m_dsHover = DsHit();
    m_dsScroll[0] = m_dsScroll[1] = 0;
    m_hover = -1;
    m_comboOpen = -1;
}

void CLauncherDlg::CloseDatasets()
{
    m_dsOpen = false;
    if (m_dsChanged) {
        Datasets_Save();
        if (m_bg) SDL_DestroyTexture(m_bg);          // the background may come from a dataset
        m_bg = LoadBackground(m_renderer);
    }
    m_dsHover = DsHit();
}

CLauncherDlg::DsHit CLauncherDlg::DsHitTest(int x, int y) const
{
    DsHit h;
    if (InRect(kDsDone, x, y)) { h.part = DS_DONE; return h; }
    for (int list = 0; list < 2; ++list) {
        if (!InRect(kDsList[list], x, y)) continue;
        const int v = (y - kDsList[list].top) / kDsItemH;
        const int row = m_dsScroll[list] + v;
        if (v >= kDsVisible || row >= (int)DsRows(list).size()) return h;
        h.list = list;
        h.row = row;
        h.part = DS_BODY;
        const RECT item = DsItemRect(list, v);
        for (int part = DS_UP; part <= DS_TOGGLE; ++part) {
            if (list == 1 && part != DS_TOGGLE) continue;
            if (InRect(DsPartRect(list, item, part), x, y)) h.part = part;
        }
        return h;
    }
    return h;
}

void CLauncherDlg::DsClick(int x, int y)
{
    const DsHit h = DsHitTest(x, y);
    if (h.part < DS_UP) return;
    g_Sound.PlayFile(kClick);
    if (h.part == DS_DONE) { CloseDatasets(); return; }

    std::vector<SowDataset>& all = Datasets_List();
    const std::vector<int> rows = DsRows(h.list);
    const int i = rows[h.row];
    if (h.part == DS_UP && h.row > 0)                         std::swap(all[i], all[rows[h.row - 1]]);
    else if (h.part == DS_DOWN && h.row + 1 < (int)rows.size()) std::swap(all[i], all[rows[h.row + 1]]);
    else if (h.part == DS_TOGGLE)                              all[i].enabled = !all[i].enabled;
    else return;
    m_dsChanged = true;
    for (int list = 0; list < 2; ++list)
        m_dsScroll[list] = max(0, min(m_dsScroll[list], (int)DsRows(list).size() - kDsVisible));
    OnMouseMove(x, y);
}

void CLauncherDlg::DsWheel(int x, int y, float dy)
{
    for (int list = 0; list < 2; ++list) {
        if (!InRect(kDsList[list], x, y)) continue;
        const int maxScroll = max(0, (int)DsRows(list).size() - kDsVisible);
        m_dsScroll[list] = max(0, min(maxScroll, m_dsScroll[list] - (dy > 0 ? 1 : dy < 0 ? -1 : 0)));
        OnMouseMove(x, y);
    }
}

void CLauncherDlg::PaintDatasets()
{
    const RECT all = { 0, 0, kWndW, kWndH };
    FillRect(m_renderer, all, RGB(10, 10, 10), 225);
    const UINT left = DT_LEFT | DT_VCENTER | DT_SINGLELINE;
    static const char* kHeads[2] = { "ENABLED (top = highest priority)", "DISABLED" };
    const std::vector<SowDataset>& sets = Datasets_List();

    for (int list = 0; list < 2; ++list) {
        const RECT& l = kDsList[list];
        const RECT head = { l.left + 2, 10, l.right, l.top - 2 };
        DrawShadowText(kHeads[list], head, m_bold, RGB(230, 230, 230), left, 1);
        FillRect(m_renderer, l, RGB(25, 25, 25), 200);

        const std::vector<int> rows = DsRows(list);
        if (rows.empty()) DrawText("No datasets", l, m_small, RGB(130, 130, 130), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        for (int v = 0; v < kDsVisible; ++v) {
            const int row = m_dsScroll[list] + v;
            if (row >= (int)rows.size()) break;
            const SowDataset& ds = sets[rows[row]];
            const RECT item = DsItemRect(list, v);
            const bool hover = m_dsHover.list == list && m_dsHover.row == row;
            if (hover) FillRect(m_renderer, item, RGB(45, 60, 45), 230);

            const RECT icon = { item.left + 4, item.top + 4, item.left + 42, item.top + 42 };
            if (SDL_Texture* t = DsIcon(ds.folder, ds.dir)) {
                const SDL_FRect f = FRect(icon);
                SDL_RenderTexture(m_renderer, t, NULL, &f);
            } else {
                FillRect(m_renderer, icon, RGB(50, 50, 50));
            }
            FrameRect(m_renderer, icon, RGB(90, 90, 90));

            const int tl = item.left + 48, tr = item.right - (hover ? 50 : 6);
            std::string title = ds.name + (ds.version.empty() ? "" : "  v" + ds.version) + (ds.dll.empty() ? "" : "  [code]");
            const RECT r1 = { tl, item.top + 2, tr, item.top + 17 };
            const RECT r2 = { tl, item.top + 17, tr, item.top + 30 };
            const RECT r3 = { tl, item.top + 30, tr, item.top + 44 };
            DrawText(Font_Ellipsis(m_bold, title.c_str(), tr - tl).c_str(), r1, m_bold, RGB(235, 235, 235), left);
            if (!ds.author.empty())
                DrawText(Font_Ellipsis(m_small, ("by " + ds.author).c_str(), tr - tl).c_str(), r2, m_small, RGB(160, 160, 160), left);
            DrawText(Font_Ellipsis(m_small, ds.description.c_str(), tr - tl).c_str(), r3, m_small, RGB(200, 200, 200), left);

            if (hover) {
                for (int part = DS_UP; part <= DS_TOGGLE; ++part) {
                    if (list == 1 && part != DS_TOGGLE) continue;
                    const RECT b = DsPartRect(list, item, part);
                    FillRect(m_renderer, b, m_dsHover.part == part ? RGB(90, 130, 90) : RGB(60, 60, 60));
                    const int dir = part == DS_UP ? 0 : part == DS_DOWN ? 1 : list == 0 ? 3 : 2;
                    DrawArrow(m_renderer, b, dir, RGB(230, 230, 230));
                }
            }
            SDL_SetRenderDrawColor(m_renderer, 60, 60, 60, 255);
            SDL_RenderLine(m_renderer, (float)item.left, (float)item.bottom - 1, (float)item.right, (float)item.bottom - 1);
        }
        // scroll bar when the list is longer than the view
        if ((int)rows.size() > kDsVisible) {
            const int h = l.bottom - l.top;
            const int barH = max(12, h * kDsVisible / (int)rows.size());
            const int barY = l.top + (h - barH) * m_dsScroll[list] / ((int)rows.size() - kDsVisible);
            FillRect(m_renderer, RECT{ l.right - 3, barY, l.right, barY + barH }, RGB(140, 140, 140));
        }
        FrameRect(m_renderer, l, RGB(90, 90, 90));
    }

    const RECT note = { 10, kDsDone.top, kDsDone.left - 8, kDsDone.bottom };
    DrawText("Stock_DS is always loaded last.", note, m_small, RGB(150, 150, 150), left);
    const bool doneHover = m_dsHover.part == DS_DONE;
    DrawShadowText("DONE", kDsDone, m_bold, doneHover ? RGB(255, 255, 255) : RGB(200, 200, 200),
                   DT_CENTER | DT_VCENTER | DT_SINGLELINE, 1, doneHover ? 255 : 170);
}
