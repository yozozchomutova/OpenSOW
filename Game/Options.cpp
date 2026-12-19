// Options.cpp – the Options screen (states 19 and 14).
// NOT original: the sprite buttons (options.tsp) are replaced by a list of
// placeholder text rows (TextUi.h); the settings themselves and the OK (save) /
// Cancel or ESC (reload) behaviour are the original ones, plus the display
// resolution / mode rows (playerSettings.cfg). A second, scrollable column edits the
// key bindings of the in-game actions (KeyBindings.h, playerSettings.cfg [Keys]).
#include "Options.h"
#include "SowGlobals.h"
#include "CoreInit.h"
#include "JpegLoader.h"
#include "Sound.h"
#include "LoadingScreen.h"
#include "GameFrame.h"
#include "OpenSOWApp.h"
#include "TextUi.h"
#include "KeyBindings.h"
#include "LevelMap.h"

COptions g_Options;

static SowSurface* g_pOptionsPic = NULL;              // Options.srf
static Gfx::Texture* s_picTex;                         // GPU copy of g_pOptionsPic

// sound slots used by the buttons
enum { SND_HOVER = 0x1E, SND_ARROW = 0x21, SND_ONOFF = 0x22, SND_YES = 0x26, SND_NO = 0x27 };

static SowSettings& Cfg() { return g_settings[g_curProfile]; }

// ---- rows ----
enum Row {
    R_RADAR, R_SHAKES, R_CLOUDS,
    R_SFX, R_SFX_VOL, R_VOICE, R_VOICE_VOL, R_MUSIC, R_MUSIC_VOL,
    R_KEYSCROLL, R_MOUSESCROLL, R_HWCURSOR,
    R_ADVANCER_IDLE, R_UI_LAYOUT, R_PAUSE_MINIMIZED, R_ZOOM, R_RESOLUTION, R_DISPLAY_MODE, R_VSYNC,
    NUM_ROWS
};
static const char* const kRowLabel[NUM_ROWS] = {
    "Radar", "Screen shakes", "Clouds",
    "Sound effects", "Effects volume", "Voice", "Voice volume", "Music", "Music volume",
    "Keyboard scroll speed", "Mouse scroll speed", "Hardware cursor",
    "Advancer idle announcement", "UI Layout", "Pause when minimalised", "Zoom enabled",
    "Resolution", "Display mode", "VSync",
};
static bool IsToggle(int r)
{
    return r == R_RADAR || r == R_SFX || r == R_VOICE || r == R_MUSIC ||
           r == R_VSYNC || r == R_HWCURSOR || r == R_UI_LAYOUT || r == R_PAUSE_MINIMIZED || r == R_ZOOM;
}

// ---- hover ids ----
enum {
    H_OK = 1000, H_CANCEL = 1001, H_KEY_DEFAULTS = 1002,
    H_KEY_CELL = 2000,                                  // + action * 2 + slot
    H_SCROLL_UP = 3000, H_SCROLL_DOWN = 3001, H_SCROLL_TRACK = 3002, H_SCROLL_THUMB = 3003,
};

// ---- layout: settings on the left, key bindings on the right of the centre ----
static const int kRowH = 30, kFont = 22, kGap = 20;
static const int kLabelW = 300, kArrowW = 30, kValueW = 200;
static const int kBtnW = 160, kBtnH = 40, kBtnGap = 40;
static const int kKeyNameW = 260, kKeyCellW = 150, kKeyCellGap = 10, kScrollW = 16, kKeyFont = 18;
static const int kKeyRows = NUM_ROWS;                  // visible key rows (same height as the settings)
static int ListTop() { return g_screenH / 2 - (NUM_ROWS * kRowH + kBtnGap + kBtnH) / 2; }
static int LeftX()   { return g_screenW / 2 - (kLabelW + kGap + 2 * kArrowW + kValueW) - 40; }
static int KeyX()    { return g_screenW / 2 + 30; }
static int KeyRight(){ return KeyX() + kKeyNameW + 2 * (kKeyCellW + kKeyCellGap) + kScrollW; }
static RECT LabelRect(int r)  { return TextUi_Rect(LeftX(), ListTop() + r * kRowH, kLabelW, kRowH); }
static RECT LeftArrow(int r)  { return TextUi_Rect(LeftX() + kLabelW + kGap, ListTop() + r * kRowH, kArrowW, kRowH); }
static RECT ValueRect(int r)  { return TextUi_Rect(LeftX() + kLabelW + kGap + kArrowW, ListTop() + r * kRowH, kValueW, kRowH); }
static RECT RightArrow(int r) { return TextUi_Rect(LeftX() + kLabelW + kGap + kArrowW + kValueW, ListTop() + r * kRowH, kArrowW, kRowH); }
static RECT OkRect()
{
    return TextUi_Rect(g_screenW / 2 - kBtnW - 20, ListTop() + NUM_ROWS * kRowH + kBtnGap, kBtnW, kBtnH);
}
static RECT CancelRect()
{
    return TextUi_Rect(g_screenW / 2 + 20, ListTop() + NUM_ROWS * kRowH + kBtnGap, kBtnW, kBtnH);
}
static RECT KeyDefaultsRect()
{
    return TextUi_Rect(KeyRight() - kBtnW, ListTop() + NUM_ROWS * kRowH + kBtnGap, kBtnW, kBtnH);
}
// key column: visible row v (0..kKeyRows-1)
static RECT KeyNameRect(int v) { return TextUi_Rect(KeyX(), ListTop() + v * kRowH, kKeyNameW, kRowH); }
static RECT KeyCellRect(int v, int slot)
{
    return TextUi_Rect(KeyX() + kKeyNameW + slot * (kKeyCellW + kKeyCellGap), ListTop() + v * kRowH + 2,
                       kKeyCellW, kRowH - 4);
}
static RECT KeyHeaderRect(int col)                     // 0 action, 1 primary, 2 alternate
{
    const int y = ListTop() - 28;
    if (col == 0) return TextUi_Rect(KeyX(), y, kKeyNameW, 24);
    return TextUi_Rect(KeyX() + kKeyNameW + (col - 1) * (kKeyCellW + kKeyCellGap), y, kKeyCellW, 24);
}
static RECT KeyColumnRect() { return TextUi_Rect(KeyX(), ListTop(), KeyRight() - KeyX(), kKeyRows * kRowH); }
static RECT ScrollUpRect()   { return TextUi_Rect(KeyRight() - kScrollW, ListTop(), kScrollW, kScrollW); }
static RECT ScrollDownRect() { return TextUi_Rect(KeyRight() - kScrollW, ListTop() + kKeyRows * kRowH - kScrollW, kScrollW, kScrollW); }
static RECT ScrollTrackRect()
{
    return TextUi_Rect(KeyRight() - kScrollW, ListTop() + kScrollW, kScrollW, kKeyRows * kRowH - 2 * kScrollW);
}

// ---- key column state ----
static int  s_keyScroll;                               // first visible action
static int  s_capAction = -1, s_capSlot;               // the binding waiting for a key
static int  s_capModKey;                               // a modifier pressed alone while capturing
static bool s_capOther;                                // a non-modifier key went down while capturing
static BYTE s_prevKeys[256];
static bool s_thumbDrag;
static int  s_thumbGrabY, s_thumbGrabScroll;

static int MaxKeyScroll() { return max(0, (int)NUM_ACTIONS - kKeyRows); }
static void ScrollKeys(int d) { s_keyScroll = max(0, min(MaxKeyScroll(), s_keyScroll + d)); }
static RECT ScrollThumbRect()
{
    const RECT t = ScrollTrackRect();
    const int h = t.bottom - t.top;
    const int th = max(20, h * kKeyRows / max(1, (int)NUM_ACTIONS));
    const int y = MaxKeyScroll() ? t.top + (h - th) * s_keyScroll / MaxKeyScroll() : t.top;
    return TextUi_Rect(t.left, y, kScrollW, th);
}

static void RowValue(int r, char* buf)
{
    const SowSettings& s = Cfg();
    auto onOff = [&](bool v) { strcpy(buf, v ? "On" : "Off"); };
    switch (r) {
    case R_RADAR:        onOff(s.radar != 0); break;
    case R_SHAKES:       if (s.shakes) sprintf(buf, "%d", s.shakes); else strcpy(buf, "Off"); break;
    case R_CLOUDS:       sprintf(buf, "%d", s.clouds); break;
    case R_SFX:          onOff(g_Sound.m_bSfxOn != 0); break;
    case R_SFX_VOL:      sprintf(buf, "%d", g_Sound.m_volSfx); break;
    case R_VOICE:        onOff(g_Sound.m_bVoiceOn != 0); break;
    case R_VOICE_VOL:    sprintf(buf, "%d", g_Sound.m_volVoice); break;
    case R_MUSIC:        onOff(g_Sound.m_bMusicOn != 0); break;
    case R_MUSIC_VOL:    sprintf(buf, "%d", g_Sound.m_volMusic); break;
    case R_KEYSCROLL:    sprintf(buf, "%d", s.keyScroll); break;
    case R_MOUSESCROLL:  sprintf(buf, "%d", s.mouseScroll); break;
    case R_VSYNC:        onOff(s.vblank != 0); break;
    case R_HWCURSOR:     onOff(s.hwCursor != 0); break;
    case R_ADVANCER_IDLE: if (g_advancerIdleSec >= ADVANCER_IDLE_OFF) strcpy(buf, "Turned off");
                          else sprintf(buf, "%d s", g_advancerIdleSec); break;
    case R_UI_LAYOUT:    strcpy(buf, g_uiLayout == UI_LAYOUT_CZECH ? "Czech" : "English"); break;
    case R_PAUSE_MINIMIZED: onOff(g_pauseWhenMinimized); break;
    case R_ZOOM:         onOff(g_zoomEnabled); break;
    case R_RESOLUTION:   sprintf(buf, "%d x %d", g_resList[g_displayRes].w, g_resList[g_displayRes].h); break;
    case R_DISPLAY_MODE: strcpy(buf, Display_ModeName(g_displayMode)); break;
    default:             buf[0] = 0;
    }
}

// dir = -1 (left arrow) / +1 (right arrow); toggles flip either way
static void ChangeRow(int r, int dir)
{
    SowSettings& s = Cfg();
    switch (r) {                                        // jump tables
    case R_RADAR:       s.radar  = !s.radar;  break;
    case R_SHAKES:      s.shakes = (BYTE)max(0, min(10, s.shakes + dir)); break;
    case R_CLOUDS:      s.clouds = max(0, min(4, s.clouds + dir)); break;
    case R_SFX:         g_Sound.m_bSfxOn   = !g_Sound.m_bSfxOn;   break;           // +0x5E
    case R_SFX_VOL:     g_Sound.SetSfxVolume(g_Sound.m_volSfx + 5 * dir);     break;
    case R_VOICE:       g_Sound.m_bVoiceOn = !g_Sound.m_bVoiceOn; break;           // +0x5D
    case R_VOICE_VOL:   g_Sound.SetVoiceVolume(g_Sound.m_volVoice + 5 * dir); break;
    case R_MUSIC:       g_Sound.SetMusicEnabled(!g_Sound.m_bMusicOn); break;
    case R_MUSIC_VOL:   g_Sound.SetMusicVolume(g_Sound.m_volMusic + 5 * dir); break;
    case R_KEYSCROLL:   s.keyScroll   = max(0, min(10, s.keyScroll + dir));   break;
    case R_MOUSESCROLL: s.mouseScroll = max(0, min(10, s.mouseScroll + dir)); break;
    case R_VSYNC:       s.vblank   = !s.vblank;   break;
    case R_HWCURSOR:    s.hwCursor = !s.hwCursor; break;
    case R_ADVANCER_IDLE: g_advancerIdleSec = max((int)ADVANCER_IDLE_MIN, min((int)ADVANCER_IDLE_OFF, g_advancerIdleSec + dir)); break;
    case R_UI_LAYOUT:   g_uiLayout = g_uiLayout == UI_LAYOUT_CZECH ? UI_LAYOUT_ENGLISH : UI_LAYOUT_CZECH; break;
    case R_PAUSE_MINIMIZED: g_pauseWhenMinimized = !g_pauseWhenMinimized; break;
    case R_ZOOM:        g_zoomEnabled = !g_zoomEnabled; break;
    case R_RESOLUTION:  g_displayRes = max(0, min(g_numRes - 1, g_displayRes + dir)); break;
    case R_DISPLAY_MODE: g_displayMode = (g_displayMode + DM_COUNT + dir) % DM_COUNT; break;
    }
}

// what the mouse is over: row * 4 + part (1 = left arrow, 2 = value, 3 = right
// arrow), H_* ids for the buttons, the key cells and the scroll bar, -1 = nothing
static int HoverId(int mx, int my)
{
    if (TextUi_Hit(OkRect(), mx, my))          return H_OK;
    if (TextUi_Hit(CancelRect(), mx, my))      return H_CANCEL;
    if (TextUi_Hit(KeyDefaultsRect(), mx, my)) return H_KEY_DEFAULTS;
    for (int r = 0; r < NUM_ROWS; ++r) {
        if (TextUi_Hit(LeftArrow(r), mx, my))  return r * 4 + 1;
        if (TextUi_Hit(ValueRect(r), mx, my))  return r * 4 + 2;
        if (TextUi_Hit(RightArrow(r), mx, my)) return r * 4 + 3;
    }
    if (MaxKeyScroll()) {
        if (TextUi_Hit(ScrollUpRect(), mx, my))    return H_SCROLL_UP;
        if (TextUi_Hit(ScrollDownRect(), mx, my))  return H_SCROLL_DOWN;
        if (TextUi_Hit(ScrollThumbRect(), mx, my)) return H_SCROLL_THUMB;
        if (TextUi_Hit(ScrollTrackRect(), mx, my)) return H_SCROLL_TRACK;
    }
    for (int v = 0; v < kKeyRows && s_keyScroll + v < NUM_ACTIONS; ++v)
        for (int slot = 0; slot < KEYBIND_SLOTS; ++slot)
            if (TextUi_Hit(KeyCellRect(v, slot), mx, my))
                return H_KEY_CELL + (s_keyScroll + v) * KEYBIND_SLOTS + slot;
    return -1;
}

static bool IsKeyCell(int id) { return id >= H_KEY_CELL && id < H_KEY_CELL + NUM_ACTIONS * KEYBIND_SLOTS; }

// a key pressed while a binding waits: a key with the modifiers held, or a
// modifier alone once it is released; ESC cancels
static void CaptureKeys(const bool hit[256])
{
    if (s_capAction < 0) return;
    if (hit[DIK_ESCAPE]) {
        s_capAction = -1;
        g_Sound.Play(SND_NO);
        return;
    }
    for (int k = 1; k < 256; ++k) {
        if (!hit[k]) continue;
        if (KeyBind_IsModifierKey(k)) {
            if (!s_capModKey) s_capModKey = k;
            continue;
        }
        KeyBinding b;
        b.key = (BYTE)k;
        b.mods = (BYTE)KeyBind_CurrentMods();
        KeyBind_Assign(s_capAction, s_capSlot, b);
        s_capAction = -1;
        g_Sound.Play(SND_ARROW);
        return;
    }
    if (s_capModKey && !(g_keys[s_capModKey] & 0x80)) {  // the modifier was let go on its own
        if (!s_capOther) {
            KeyBinding b;
            b.key = (BYTE)s_capModKey;
            b.mods = 0;
            KeyBind_Assign(s_capAction, s_capSlot, b);
            s_capAction = -1;
            g_Sound.Play(SND_ARROW);
        }
        s_capModKey = 0;
    }
}

static void StartCapture(int action, int slot)
{
    s_capAction = action;
    s_capSlot = slot;
    s_capModKey = 0;
    s_capOther = false;
    // keep the action visible
    if (action < s_keyScroll) s_keyScroll = action;
    if (action >= s_keyScroll + kKeyRows) s_keyScroll = action - kKeyRows + 1;
}

// ===========================================================================
// states 19 / 14
// ===========================================================================
void Options_StateHandler()
{
    if (g_49FBAC) {
        g_49FBAC = false;
        if (!g_Options.Init()) {
            SetGameState(28);
            return;
        }
    }
    g_Options.Tick();
}

bool COptions::Init()
{
    if (!g_pOptionsPic) {
        int w, h;
        g_pOptionsPic = LoadSrfToSurface("data/pictures/Options.srf", &w, &h);
        if (!g_pOptionsPic) { RequestQuit(); return false; }
    }
    m_hover = m_prevHover = -1;
    s_capAction = -1;
    s_thumbDrag = false;
    memcpy(s_prevKeys, g_keys, sizeof s_prevKeys);      // keys held on entry don't count
    return true;
}

// leaving: back to the menu (19) or to the game (14)
static void LeaveOptions()
{
    s_capAction = -1;
    if (GetGameState() == 19) SetGameState(28);
    if (GetGameState() == 14) {
        SetGameState(7);
        // original: if  – resumes the paused game
    }
}

bool COptions::Tick()
{
    const int mx = g_mouse.x, my = g_mouse.y;           // profile +0x38 / +0x3C
    const bool click = g_mouse.clicked;                 // profile +0x0A
    SowSettings& s = Cfg();

    bool hit[256];
    for (int k = 0; k < 256; ++k) {
        hit[k] = (g_keys[k] & 0x80) && !(s_prevKeys[k] & 0x80);
        if (s_capAction >= 0 && hit[k] && !KeyBind_IsModifierKey(k)) s_capOther = true;
        s_prevKeys[k] = g_keys[k];
    }

    m_hover = HoverId(mx, my);
    if (m_hover != m_prevHover) {
        m_prevHover = m_hover;
        if (m_hover >= 0 && m_hover < H_SCROLL_UP) g_Sound.Play(SND_HOVER);
    }

    // the key column: wheel, scroll bar, thumb drag
    if (g_mouse.wheel && TextUi_Hit(KeyColumnRect(), mx, my)) ScrollKeys(-3 * g_mouse.wheel);
    if (s_thumbDrag) {
        if (!g_mouse.down) s_thumbDrag = false;
        else {
            const RECT t = ScrollTrackRect(), th = ScrollThumbRect();
            const int range = (t.bottom - t.top) - (th.bottom - th.top);
            if (range > 0)
                s_keyScroll = max(0, min(MaxKeyScroll(),
                    s_thumbGrabScroll + (my - s_thumbGrabY) * MaxKeyScroll() / range));
        }
    }

    if (s_capAction >= 0) {
        // waiting for a key: a click anywhere else cancels, a right click clears the binding
        CaptureKeys(hit);
        if (s_capAction >= 0 && (click || g_mouse.rclicked)) {
            if (g_mouse.rclicked && m_hover == H_KEY_CELL + s_capAction * KEYBIND_SLOTS + s_capSlot) {
                g_keyBind[s_capAction][s_capSlot] = KeyBinding();
                g_Sound.Play(SND_ONOFF);
            }
            s_capAction = -1;
        }
    }
    // Cancel or ESC: reload the saved settings
    else if ((click && m_hover == H_CANCEL) || hit[DIK_ESCAPE]) {
        g_Sound.Play(SND_NO);
        LoadConfig(&s);
        Display_Load();                                 // NOT original
        KeyBind_Load();                                 // NOT original
        LeaveOptions();
    }
    // OK: save
    else if (click && m_hover == H_OK) {
        g_Sound.Play(SND_YES);
        SaveConfig(&s);
        Display_Save();                                 // NOT original
        KeyBind_Save();                                 // NOT original
        LeaveOptions();
        theApp.GetGameFrame()->ApplyDisplay();
    }
    else if (click && m_hover == H_KEY_DEFAULTS) {
        KeyBind_Defaults();
        g_Sound.Play(SND_ONOFF);
    }
    else if (click && IsKeyCell(m_hover)) {
        const int id = m_hover - H_KEY_CELL;
        StartCapture(id / KEYBIND_SLOTS, id % KEYBIND_SLOTS);
        g_Sound.Play(SND_ARROW);
    }
    else if (g_mouse.rclicked && IsKeyCell(m_hover)) {   // right click clears a binding
        const int id = m_hover - H_KEY_CELL;
        g_keyBind[id / KEYBIND_SLOTS][id % KEYBIND_SLOTS] = KeyBinding();
        g_Sound.Play(SND_ONOFF);
    }
    else if (click && m_hover == H_SCROLL_UP)   ScrollKeys(-1);
    else if (click && m_hover == H_SCROLL_DOWN) ScrollKeys(+1);
    else if (click && m_hover == H_SCROLL_THUMB) {
        s_thumbDrag = true;
        s_thumbGrabY = my;
        s_thumbGrabScroll = s_keyScroll;
    }
    else if (click && m_hover == H_SCROLL_TRACK)
        ScrollKeys(my < ScrollThumbRect().top ? -(kKeyRows - 1) : kKeyRows - 1);
    else if (click && m_hover >= 0 && m_hover < H_OK) {
        const int row = m_hover / 4, part = m_hover % 4;
        if (part == 1 || part == 3) {
            ChangeRow(row, part == 1 ? -1 : +1);
            g_Sound.Play(IsToggle(row) ? SND_ONOFF : SND_ARROW);
        } else if (part == 2 && IsToggle(row)) {        // click the value itself to flip
            ChangeRow(row, +1);
            g_Sound.Play(SND_ONOFF);
        }
    }

    const int st = GetGameState();
    if (st == 14 || st == 19)
        Draw();
    else
        Release();
    return true;
}

void COptions::Release()
{
    if (g_pOptionsPic) { g_pOptionsPic->Release(); g_pOptionsPic = NULL; }
    Gfx::FreeTexture(s_picTex);
}

// unused since the text rows replaced the sprite digits
void COptions::DrawNumber(int, int, int, WORD*, int) {}

static const COLORREF kText = RGB(200, 220, 200), kHot = RGB(255, 255, 255), kValue = RGB(255, 220, 120),
                      kHead = RGB(150, 170, 150);

void COptions::Draw()
{
    TextUi_Background(s_picTex, g_pOptionsPic, false, 0.5f);
    TextUi_Label(TextUi_Rect(0, ListTop() - 76, g_screenW, 40), "OPTIONS", kHot, 34, DT_CENTER);

    for (int r = 0; r < NUM_ROWS; ++r) {
        char val[32];
        RowValue(r, val);
        const bool rowHover = m_hover >= 0 && m_hover < H_OK && m_hover / 4 == r;
        TextUi_Label(LabelRect(r), kRowLabel[r], rowHover ? kHot : kText, kFont, DT_RIGHT);
        TextUi_Button(LeftArrow(r), "<", m_hover == r * 4 + 1, kFont);
        TextUi_Label(ValueRect(r), val, kValue, kFont, DT_CENTER);
        TextUi_Button(RightArrow(r), ">", m_hover == r * 4 + 3, kFont);
    }

    // key bindings column
    TextUi_Label(KeyHeaderRect(0), "Key bindings", kHot, kKeyFont);
    TextUi_Label(KeyHeaderRect(1), "Primary", kHead, 16, DT_CENTER);
    TextUi_Label(KeyHeaderRect(2), "Alternate", kHead, 16, DT_CENTER);
    for (int v = 0; v < kKeyRows && s_keyScroll + v < NUM_ACTIONS; ++v) {
        const int a = s_keyScroll + v;
        const bool rowHover = IsKeyCell(m_hover) && (m_hover - H_KEY_CELL) / KEYBIND_SLOTS == a;
        TextUi_Label(KeyNameRect(v), Action_Name(a), rowHover ? kHot : kText, kKeyFont);
        for (int slot = 0; slot < KEYBIND_SLOTS; ++slot) {
            const RECT cr = KeyCellRect(v, slot);
            char text[64];
            KeyBind_Text(g_keyBind[a][slot], text, sizeof text);
            COLORREF tc = kValue;
            if (s_capAction == a && s_capSlot == slot) {
                TextUi_Box(cr, RGB(90, 70, 20), kValue);
                strcpy(text, "Press a key...");
                tc = kHot;
            } else if (m_hover == H_KEY_CELL + a * KEYBIND_SLOTS + slot)
                TextUi_Box(cr, RGB(40, 60, 40), RGB(120, 200, 120));
            else
                TextUi_Box(cr, RGB(20, 28, 20), RGB(60, 80, 60));
            if (!text[0]) { strcpy(text, "-"); tc = RGB(110, 120, 110); }
            TextUi_Label(cr, text, tc, 16, DT_CENTER | DT_END_ELLIPSIS);
        }
    }
    if (MaxKeyScroll()) {
        TextUi_Box(ScrollTrackRect(), RGB(15, 20, 15), RGB(60, 80, 60));
        TextUi_Box(ScrollThumbRect(), (m_hover == H_SCROLL_THUMB || s_thumbDrag) ? RGB(120, 200, 120) : RGB(70, 110, 70),
                   RGB(120, 200, 120));
        TextUi_Button(ScrollUpRect(),   "^", m_hover == H_SCROLL_UP, 14);
        TextUi_Button(ScrollDownRect(), "v", m_hover == H_SCROLL_DOWN, 14);
    }
    TextUi_Label(TextUi_Rect(KeyX(), ListTop() + kKeyRows * kRowH + 4, KeyRight() - KeyX() - kBtnW - 10, 22),
                 s_capAction >= 0 ? "ESC cancels, right click clears" : "Click to change, right click to clear",
                 kHead, 14);

    TextUi_Button(OkRect(),          "OK",           m_hover == H_OK, 26);
    TextUi_Button(CancelRect(),      "Cancel",       m_hover == H_CANCEL, 26);
    TextUi_Button(KeyDefaultsRect(), "Default keys", m_hover == H_KEY_DEFAULTS, 20);
}
