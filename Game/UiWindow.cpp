// UiWindow.cpp - see UiWindow.h
#include "UiWindow.h"
#include "TextUi.h"
#include "SowGlobals.h"
#include <cmath>

using namespace UiStyle;

static const int kItemH = 22;                         // list box row

// IntField / FloatField being typed into (keyed by its value pointer)
static const void* s_editKey = nullptr;
static std::string s_editText, s_typed;
static bool s_editSeen = false;

bool UiWindow_Char(unsigned ch)
{
    if (!s_editKey) return false;
    s_typed += (char)ch;
    return true;
}

void UiWindow_NewFrame()
{
    if (!s_editSeen) s_editKey = nullptr;              // field no longer drawn
    s_editSeen = false;
}

bool UiWindow_Typing() { return s_editKey != nullptr; }

static bool ShiftHeld() { return (g_keys[DIK_LSHIFT] | g_keys[DIK_RSHIFT]) & 0x80; }

static void WidgetBox(const RECT& r, bool hover, bool selected)
{
    TextUi_Box(r, selected ? Active : hover ? Hover : Widget, Edge);
}

void CUiWindow::Run(const RECT& area)
{
    TextUi_Box(area, Panel, Edge);
    const RECT title = { area.left + 1, area.top + 1, area.right - 1, area.top + TitleH };
    Gfx::Fill(title, Gfx::Rgb(Widget));
    Gfx::Text(m_title.c_str(), RECT{ title.left + Pad, title.top, title.right - Pad, title.bottom },
              Font + 1, Accent, DT_LEFT | DT_END_ELLIPSIS);

    m_area = { area.left, area.top + TitleH + Pad, area.right, area.bottom - Pad };
    m_cursorY = m_area.top - m_scrollY;
    m_sameLine = false;
    m_wheelUsed = false;
    OnGui();

    // scroll the content when it does not fit
    const int contentH = m_cursorY + m_scrollY - m_area.top;
    const int maxScroll = max(0, contentH - (int)(m_area.bottom - m_area.top));
    if (!m_wheelUsed && g_mouse.wheel && TextUi_Hit(m_area, g_mouse.x, g_mouse.y))
        m_scrollY -= g_mouse.wheel * RowH * 2;
    m_scrollY = max(0, min(maxScroll, m_scrollY));
}

RECT CUiWindow::NextRect(int w, int h)
{
    int x, y;
    if (m_sameLine) { x = m_lastRight + Pad / 2; y = m_lastTop; }
    else            { x = m_area.left + Pad;     y = m_cursorY; }
    m_sameLine = false;
    if (w <= 0) w = m_area.right - Pad - x;
    const RECT r = { x, y, x + w, y + h };
    m_lastRight = r.right;
    m_lastTop = y;
    m_cursorY = max(m_cursorY, y + h + 4);
    return r;
}

void CUiWindow::Space(int h) { m_cursorY += h; }

bool CUiWindow::Visible(const RECT& r) const
{
    return r.top >= m_area.top && r.bottom <= m_area.bottom;
}

bool CUiWindow::Hovered(const RECT& r) const
{
    return Visible(r) && TextUi_Hit(r, g_mouse.x, g_mouse.y);
}

bool CUiWindow::Clicked(const RECT& r) const
{
    return g_mouse.clicked && Hovered(r);
}

void CUiWindow::Heading(const char* text)
{
    Space(4);
    const RECT r = NextRect(0);
    if (!Visible(r)) return;
    Gfx::Text(text, r, Font, Accent, DT_LEFT | DT_END_ELLIPSIS);
    Gfx::Fill(RECT{ r.left, r.bottom - 1, r.right, r.bottom }, Gfx::Rgb(Edge));
}

void CUiWindow::Label(const char* text, COLORREF color)
{
    const RECT r = NextRect(0);
    if (Visible(r)) Gfx::Text(text, r, Font, color, DT_LEFT | DT_END_ELLIPSIS);
}

bool CUiWindow::Button(const char* text, int w, bool selected)
{
    const RECT r = NextRect(w);
    if (!Visible(r)) return false;
    WidgetBox(r, Hovered(r), selected);
    Gfx::Text(text, r, Font, Text, DT_CENTER | DT_END_ELLIPSIS);
    return Clicked(r);
}

bool CUiWindow::Toggle(const char* label, bool& value)
{
    const RECT r = NextRect(0);
    if (!Visible(r)) return false;
    const int s = 16, top = (r.top + r.bottom - s) / 2;
    const RECT box = { r.left, top, r.left + s, top + s };
    WidgetBox(box, Hovered(r), false);
    if (value) Gfx::Fill(RECT{ box.left + 4, box.top + 4, box.right - 4, box.bottom - 4 }, Gfx::Rgb(Accent));
    Gfx::Text(label, RECT{ box.right + Pad, r.top, r.right, r.bottom }, Font, Text, DT_LEFT | DT_END_ELLIPSIS);
    if (!Clicked(r)) return false;
    value = !value;
    return true;
}

bool CUiWindow::Slider(const char* label, int& value, int minV, int maxV)
{
    const RECT r = NextRect(0);
    if (!g_mouse.down && m_dragSlider == &value) m_dragSlider = nullptr;
    if (!Visible(r) || maxV <= minV) return false;
    const int mid = (r.left + r.right) / 2, numW = 44;
    const RECT track = { mid, r.top + RowH / 2 - 3, r.right - numW - 4, r.top + RowH / 2 + 3 };
    const RECT hit = { track.left - 6, r.top, track.right + 6, r.bottom };
    Gfx::Text(label, RECT{ r.left, r.top, mid - 4, r.bottom }, Font, Dim, DT_LEFT | DT_END_ELLIPSIS);

    int v = value;
    if (g_mouse.clicked && Hovered(hit)) m_dragSlider = &value;
    if (m_dragSlider == &value && g_mouse.down) {
        const int w = max(1, (int)(track.right - track.left));
        v = minV + (int)((long long)(g_mouse.x - track.left) * (maxV - minV) / w);
    }
    if (g_mouse.wheel && Hovered(hit)) { v += g_mouse.wheel; m_wheelUsed = true; }
    v = max(minV, min(maxV, v));

    const int knobX = track.left + (int)((long long)(v - minV) * (track.right - track.left) / (maxV - minV));
    TextUi_Box(track, Panel, Edge);
    Gfx::Fill(RECT{ track.left + 1, track.top + 1, knobX, track.bottom - 1 }, Gfx::Rgb(Active));
    const RECT knob = { knobX - 5, r.top + 4, knobX + 5, r.bottom - 4 };
    TextUi_Box(knob, Hovered(hit) || m_dragSlider == &value ? Accent : Text, Edge);
    char buf[16];
    snprintf(buf, sizeof buf, "%d", v);
    Gfx::Text(buf, RECT{ r.right - numW, r.top, r.right, r.bottom }, Font, Text, DT_RIGHT);

    if (v == value) return false;
    value = v;
    return true;
}

bool CUiWindow::IntField(const char* label, int& value, int minV, int maxV, int step)
{
    double v = value;
    if (!NumberField(label, &value, v, minV, maxV, step, 0)) return false;
    value = (int)v;
    return true;
}

bool CUiWindow::FloatField(const char* label, double& value, double minV, double maxV, double step, int decimals)
{
    return NumberField(label, &value, value, minV, maxV, step, max(0, min(6, decimals)));
}

bool CUiWindow::NumberField(const char* label, const void* key, double& value, double minV, double maxV, double step, int decimals)
{
    const std::string valueText = StrFormat("%.*f", decimals, value);
    const RECT r = NextRect(0);
    if (!Visible(r)) return false;
    const int mid = (r.left + r.right) / 2, bw = RowH;
    const RECT minus = { mid, r.top, mid + bw, r.bottom };
    const RECT plus  = { r.right - bw, r.top, r.right, r.bottom };
    const RECT field = { minus.right + 2, r.top, plus.left - 2, r.bottom };
    Gfx::Text(label, RECT{ r.left, r.top, mid - 4, r.bottom }, Font, Dim, DT_LEFT | DT_END_ELLIPSIS);
    WidgetBox(minus, Hovered(minus), false);
    WidgetBox(plus, Hovered(plus), false);
    Gfx::Text("-", minus, Font, Text, DT_CENTER);
    Gfx::Text("+", plus, Font, Text, DT_CENTER);
    double v = value;

    // keyboard: click the field, type, Enter / click away commits, Esc cancels
    if (Clicked(field) && s_editKey != key) {
        s_editKey = key;
        s_editText = valueText;
        s_typed.clear();
    }
    bool editing = s_editKey == key;
    if (editing) {
        s_editSeen = true;
        bool commit = g_mouse.clicked && !Hovered(field);
        for (char c : s_typed) {
            if (c >= '0' && c <= '9' && s_editText.size() < 11) s_editText += c;
            else if (c == '-' && s_editText.empty() && minV < 0) s_editText += c;
            else if ((c == '.' || c == ',') && decimals && s_editText.find('.') == std::string::npos) s_editText += '.';
            else if (c == 8 && !s_editText.empty()) s_editText.pop_back();
            else if (c == '\r' || c == '\t') commit = true;
            else if (c == 0x1B) { s_editKey = nullptr; editing = false; break; }
        }
        s_typed.clear();
        if (editing && commit) {
            v = atof(s_editText.c_str());
            s_editKey = nullptr;
            editing = false;
        }
    }
    TextUi_Box(field, editing ? Hover : Panel, editing ? Accent : Edge);
    if (editing) {
        Gfx::Text((s_editText + "_").c_str(), field, Font, Accent, DT_CENTER);
    } else {
        Gfx::Text(valueText.c_str(), field, Font, Text, DT_CENTER);
    }

    // click: step (shift x10), wheel over the field: step
    const double s = ShiftHeld() ? step * 10 : step;
    if (Clicked(minus)) v -= s;
    if (Clicked(plus))  v += s;
    if (g_mouse.wheel && Hovered(field)) { v += g_mouse.wheel * s; m_wheelUsed = true; }
    if (v == value && v >= minV && v <= maxV) return false;
    const double scale = std::pow(10.0, decimals);     // no 0.15000001 after many steps
    v = max(minV, min(maxV, std::round(v * scale) / scale));
    if (v == value) return false;
    value = v;
    return true;
}

bool CUiWindow::Color(const char* label, unsigned& color)
{
    const RECT r = NextRect(0);
    if (Visible(r)) {
        const int mid = (r.left + r.right) / 2;
        const RECT box = { mid, r.top, r.right, r.bottom };
        const COLORREF c = RGB((color >> 16) & 255, (color >> 8) & 255, color & 255);
        Gfx::Text(label, RECT{ r.left, r.top, mid - 4, r.bottom }, Font, Dim, DT_LEFT | DT_END_ELLIPSIS);
        TextUi_Box(box, c, m_openColor == &color ? Accent : Hovered(box) ? Text : Edge);
        if (Clicked(box)) m_openColor = m_openColor == &color ? nullptr : &color;
    }
    if (m_openColor != &color) return false;
    static const char* const kNames[3] = { "   Red", "   Green", "   Blue" };
    bool changed = false;
    for (int i = 0; i < 3; ++i) m_rgb[i] = (color >> (16 - 8 * i)) & 255;
    for (int i = 0; i < 3; ++i) changed |= Slider(kNames[i], m_rgb[i], 0, 255);
    if (changed) color = (unsigned)(m_rgb[0] << 16 | m_rgb[1] << 8 | m_rgb[2]);
    return changed;
}

bool CUiWindow::Choice(const char* label, int& index, const std::vector<std::string>& items)
{
    const RECT r = NextRect(0);
    if (!Visible(r) || items.empty()) return false;
    const int n = (int)items.size();
    index = max(0, min(n - 1, index));
    const bool hasLabel = label && *label;
    const int mid = hasLabel ? (r.left + r.right) / 2 : r.left, bw = RowH;
    const RECT prev = { mid, r.top, mid + bw, r.bottom };
    const RECT next = { r.right - bw, r.top, r.right, r.bottom };
    const RECT field = { prev.right + 2, r.top, next.left - 2, r.bottom };
    if (hasLabel) Gfx::Text(label, RECT{ r.left, r.top, mid - 4, r.bottom }, Font, Dim, DT_LEFT | DT_END_ELLIPSIS);
    WidgetBox(prev, Hovered(prev), false);
    WidgetBox(next, Hovered(next), false);
    TextUi_Box(field, Panel, Edge);
    Gfx::Text("<", prev, Font, Text, DT_CENTER);
    Gfx::Text(">", next, Font, Text, DT_CENTER);
    Gfx::Text(items[index].c_str(), field, Font, Text, DT_CENTER | DT_END_ELLIPSIS);

    int i = index;
    if (Clicked(prev)) i = (i + n - 1) % n;
    if (Clicked(next)) i = (i + 1) % n;
    if (g_mouse.wheel && Hovered(field)) {
        i = ((i - g_mouse.wheel) % n + n) % n;
        m_wheelUsed = true;
    }
    if (i == index) return false;
    index = i;
    return true;
}

bool CUiWindow::ListBox(int& selected, const std::vector<std::string>& items, int rows, int& scroll,
                        const std::function<void(int, const RECT&)>& drawIcon, int itemH)
{
    const int ih = itemH > 0 ? itemH : kItemH;
    const RECT r = NextRect(0, rows * ih + 2);
    if (!Visible(r)) return false;
    const int n = (int)items.size();
    TextUi_Box(r, Panel, Edge);

    if (g_mouse.wheel && Hovered(r)) { scroll -= g_mouse.wheel; m_wheelUsed = true; }
    scroll = max(0, min(max(0, n - rows), scroll));

    bool changed = false;
    for (int row = 0; row < rows && scroll + row < n; ++row) {
        const int i = scroll + row;
        const RECT item = { r.left + 1, r.top + 1 + row * ih, r.right - 6, r.top + 1 + (row + 1) * ih };
        const bool hover = Hovered(item);
        if (i == selected)  Gfx::Fill(item, Gfx::Rgb(Active));
        else if (hover)     Gfx::Fill(item, Gfx::Rgb(Hover));
        int textX = item.left + 6;
        if (drawIcon) {
            const RECT box = { item.left + 3, item.top + 2, item.left + 3 + (ih - 4), item.bottom - 2 };
            drawIcon(i, box);
            textX = box.right + 8;
        }
        Gfx::Text(items[i].c_str(), RECT{ textX, item.top, item.right, item.bottom },
                  Font - 1, Text, DT_LEFT | DT_END_ELLIPSIS);
        if (hover && g_mouse.clicked && i != selected) { selected = i; changed = true; }
    }
    // scroll bar
    if (n > rows) {
        const int h = r.bottom - r.top - 2;
        const int thumbH = max(10, h * rows / n);
        const int thumbY = r.top + 1 + (h - thumbH) * scroll / max(1, n - rows);
        Gfx::Fill(RECT{ r.right - 5, thumbY, r.right - 1, thumbY + thumbH }, Gfx::Rgb(Dim));
    }
    return changed;
}
