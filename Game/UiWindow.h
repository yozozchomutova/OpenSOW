// UiWindow.h - simple immediate-mode UI window (editor panels, mod UI).
// Derive, override OnGui() and call widgets each frame; Run() draws and handles input.
#pragma once
#include "SowCommon.h"
#include <string>
#include <vector>
#include <functional>

// Colours and sizes of the simple UI
namespace UiStyle
{
    const COLORREF Panel  = RGB(0x1C, 0x1C, 0x1C);
    const COLORREF Edge   = RGB(0x3A, 0x3A, 0x3A);
    const COLORREF Widget = RGB(0x2A, 0x2A, 0x2A);
    const COLORREF Hover  = RGB(0x38, 0x38, 0x38);
    const COLORREF Active = RGB(0x2E, 0x55, 0x2E);
    const COLORREF Text   = RGB(0xDC, 0xDC, 0xDC);
    const COLORREF Dim    = RGB(0x8C, 0x8C, 0x8C);
    const COLORREF Accent = RGB(0x7C, 0xD0, 0x7C);
    const int Font = 17, RowH = 26, Pad = 8, TitleH = 30;
}

// Keyboard entry for IntField / FloatField: feed typed chars, call NewFrame once per frame
bool UiWindow_Char(unsigned ch);                // true = a field took it
void UiWindow_NewFrame();
bool UiWindow_Typing();                         // a field has keyboard focus

class CUiWindow
{
public:
    explicit CUiWindow(const char* title) : m_title(title) {}
    virtual ~CUiWindow() {}

    const char* Title() const { return m_title.c_str(); }

    // Draws the window into area and handles its input (one frame)
    void Run(const RECT& area);

    virtual void OnOpen() {}
    virtual void OnClose() {}

protected:
    // Builds the content with the widgets below, called every frame by Run
    virtual void OnGui() = 0;

    // Layout: widgets stack top-down, SameLine() puts the next one to the right
    RECT NextRect(int w, int h = UiStyle::RowH);   // w 0 = rest of the row
    void SameLine() { m_sameLine = true; }
    void Space(int h = UiStyle::Pad);
    int  ContentWidth() const { return m_area.right - m_area.left - 2 * UiStyle::Pad; }

    // Widgets: true when clicked / the value changed
    void Heading(const char* text);
    void Label(const char* text, COLORREF color = UiStyle::Text);
    bool Button(const char* text, int w = 0, bool selected = false);
    bool Toggle(const char* label, bool& value);
    bool IntField(const char* label, int& value, int minV, int maxV, int step = 1);
    bool FloatField(const char* label, double& value, double minV, double maxV, double step, int decimals);
    bool Slider(const char* label, int& value, int minV, int maxV);   // drag or wheel
    bool Color(const char* label, unsigned& color);   // 0xRRGGBB, a click opens its sliders
    bool Choice(const char* label, int& index, const std::vector<std::string>& items);
    // drawIcon(index, box): optional icon left of each item; itemH 0 = default row height
    bool ListBox(int& selected, const std::vector<std::string>& items, int rows, int& scroll,
                 const std::function<void(int, const RECT&)>& drawIcon = nullptr, int itemH = 0);

    bool Visible(const RECT& r) const;          // inside the content area
    bool Hovered(const RECT& r) const;
    bool Clicked(const RECT& r) const;

    RECT m_area = {};                           // content area this frame

private:
    // both fields; key = address of the value
    bool NumberField(const char* label, const void* key, double& value, double minV, double maxV, double step, int decimals);

    std::string m_title;
    int  m_cursorY = 0, m_lastRight = 0, m_lastTop = 0, m_lastH = 0;
    int  m_scrollY = 0;
    bool m_sameLine = false;
    bool m_wheelUsed = false;
    const void* m_openColor = nullptr;          // value of the color with its sliders shown
    int  m_rgb[3] = {};
    const void* m_dragSlider = nullptr;         // value of the slider being dragged
};
