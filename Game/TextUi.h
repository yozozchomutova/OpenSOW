// TextUi.h - placeholder text UI for the reworked menus, drawn by the GPU renderer.
// Fonts are plain system fonts until the final font is added.
#pragma once
#include "SowCommon.h"
#include "Renderer.h"
#include "SowGlobals.h"

// Cached GDI font of the given pixel height
inline HFONT TextUi_Font(int height, bool bold = true)
{
    static HFONT s_fonts[2][128];
    height = max(1, min(127, height));
    HFONT& f = s_fonts[bold ? 1 : 0][height];
    if (!f)
        f = CreateFontA(height, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, 0, 0, 0, EASTEUROPE_CHARSET,
                        0, 0, ANTIALIASED_QUALITY, 0, "Arial");
    return f;
}

inline RECT TextUi_Rect(int x, int y, int w, int h) { return RECT{ x, y, x + w, y + h }; }
inline bool TextUi_Hit(const RECT& r, int x, int y)
{
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

// Text in r: DT_LEFT / DT_CENTER / DT_RIGHT (+ DT_END_ELLIPSIS), centred vertically
inline void TextUi_Label(const RECT& r, const char* text, COLORREF color, int fontH, UINT align = DT_LEFT)
{
    Gfx::Text(text, r, fontH, color, align);
}

// Filled box with a 1 px frame
inline void TextUi_Box(const RECT& r, COLORREF fill, COLORREF edge)
{
    const Gfx::Color e = Gfx::Rgb(edge);
    Gfx::Fill(r, Gfx::Rgb(fill));
    Gfx::Fill(RECT{ r.left, r.top, r.right, r.top + 1 }, e);
    Gfx::Fill(RECT{ r.left, r.bottom - 1, r.right, r.bottom }, e);
    Gfx::Fill(RECT{ r.left, r.top + 1, r.left + 1, r.bottom - 1 }, e);
    Gfx::Fill(RECT{ r.right - 1, r.top + 1, r.right, r.bottom - 1 }, e);
}

// Text button: dark green box when hovered
inline void TextUi_Button(const RECT& r, const char* text, bool hover, int fontH)
{
    if (hover) TextUi_Box(r, RGB(40, 60, 40), RGB(120, 200, 120));
    Gfx::Text(text, r, fontH, hover ? RGB(255, 255, 255) : RGB(200, 220, 200), DT_CENTER);
}

// Screen background from a picture (texture made on first use / after a device reset).
// cover = crop to keep the aspect ratio, otherwise stretched. dim 1 = full brightness.
inline void TextUi_Background(Gfx::Texture*& tex, const SowSurface* pic, bool cover, float dim = 1.f)
{
    const RECT full = { 0, 0, g_screenW, g_screenH };
    if (pic && !Gfx::IsValid(tex)) {
        Gfx::FreeTexture(tex);
        tex = Gfx::CreateTexture(pic);
    }
    if (Gfx::IsValid(tex)) Gfx::DrawImage(tex, full, cover, Gfx::Gray(dim));
    else Gfx::Fill(full, Gfx::Rgba(0, 0, 0), Gfx::BLEND_OPAQUE);
}
