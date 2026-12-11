// Font.h - TrueType text (stb_truetype), replaces the GDI fonts. Strings are Windows-1250 like the original.
// Font files: <dataset>\Fonts\ first (mono / sans / serif / ui / sys [_bold].ttf, for mods), else the embedded Arial (ARIAL.TTF).
#pragma once
#include "SowCommon.h"
#include <string>
#include <vector>

struct SowFont;

// height > 0: cell height (ascent + descent) like CreateFont, < 0: em height.
// face: "Courier New", "Arial", "Times New Roman", "MS Sans Serif", "Segoe UI" (unknown = Arial). smooth = antialiased.
SowFont* Font_Create(int height, bool bold, const char* face, bool smooth = true);
void     Font_Free(SowFont*& f);

std::u32string Font_Unicode(const char* ansi);
std::u32string Font_UnicodeW(const wchar_t* text);

SIZE Font_TextSize(SowFont* f, const char* text, int charExtra = 0);
SIZE Font_TextSize32(SowFont* f, const std::u32string& text, int charExtra = 0);
// 8-bit coverage with `pad` empty pixels around; w x h = text size + 2 * pad
std::vector<BYTE> Font_Coverage(SowFont* f, const std::u32string& text, int charExtra, int pad, int& w, int& h);
// Shortened with "..." until it fits `width`
std::string Font_Ellipsis(SowFont* f, const char* text, int width, int charExtra = 0);

// Onto a 16-bit surface, transparent background (like TextOut); a null surface draws on the GPU
void Font_TextOut(SowSurface* s, int x, int y, const char* text, SowFont* f, COLORREF color);
// Single line in r: DT_LEFT / DT_CENTER / DT_RIGHT, DT_TOP / DT_VCENTER / DT_BOTTOM, DT_END_ELLIPSIS
void Font_DrawText(SowSurface* s, const RECT& r, const char* text, SowFont* f, COLORREF color, UINT fmt);
