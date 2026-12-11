// SpriteFont.cpp – the sprite font text routines, see SpriteFont.h
#include "SpriteFont.h"
#include "Sprites.h"
#include "SpritePack.h"
#include "SowGlobals.h"
#include "Renderer.h"

// the 13 tables of 100 frames (CGameFrame::LoadSpriteFonts)
static SowFrame* FontTable(int font)
{
    static SowFrame* const kTables[FONT_COUNT] = {
        g_sprSmallI, g_sprSmallO, g_sprMediumI, g_sprMediumO, g_sprBigI, g_sprBigO,
        g_sprMsgI, g_sprMsgO, g_sprFont02Dark, g_sprFont02Light, g_sprFontMsg2,
        g_sprBriefS, g_sprBriefB,
    };
    return (unsigned)font < FONT_COUNT ? kTables[font] : NULL;
}

static SowFrame Glyph(int font, int ch)
{
    SowFrame* t = FontTable(font);
    const int i = ch - 0x20;
    return (t && i >= 0 && i < 100) ? t[i] : NULL;
}

// ---------------------------------------------------------------------------
// a .msk glyph: the rows of the RLE
//  format (row offsets at +0x10, counted in words), each row u16 runs, u16 first
//  type, then runs alternating 0 = skip n, 1 = n pixels (a count only, no data).
//  mode 0 writes the colour, 1 adds it per channel (saturating), 2 adds half of
//  it. Clipped to the screen. (left, top) is the
//  glyph's top-left corner on the screen.
// ---------------------------------------------------------------------------
static void DrawMask(int left, int top, SowFrame f, WORD* bits, int pitch, WORD colour, int mode)
{
    if (!f) return;
    if (!bits) {                                       // GPU target
        Gfx::Color c = Gfx::Rgb565(colour);
        if (mode == 2) c = { c.r / 2, c.g / 2, c.b / 2, 1.f };
        Gfx::DrawMask(f, left, top, c, mode == 0 ? Gfx::BLEND_ALPHA : Gfx::BLEND_ADD);
        return;
    }
    const SowFrameHeader* h = (const SowFrameHeader*)f;
    const WORD* w = (const WORD*)f;
    const bool is565 = g_pixelFormat == 2;
    const int gs = is565 ? 6 : 5;                      // green bits
    const int rs = is565 ? 11 : 10;                    // red shift
    const int gm = (1 << gs) - 1;
    int cr = (colour >> rs) & 0x1F, cg = (colour >> 5) & gm, cb = colour & 0x1F;
    if (mode == 2) { cr >>= 1; cg >>= 1; cb >>= 1; }   // half of each channel
    for (int row = 0; row < h->h; ++row) {
        const int y = top + row;
        if (y < 0 || y >= g_screenH) continue;
        const DWORD ofs = *(const DWORD*)(f + 0x10 + row * 4);
        const WORD* p = w + ofs;
        const int runs = p[0];
        int type = p[1];
        p += 2;
        int x = left;
        WORD* line = bits + y * pitch;
        for (int r = 0; r < runs; ++r) {
            const int n = *p++;
            if (type == 0) { x += n; type = 1; continue; }
            if (type != 1) return;                     // a bad frame ends the draw
            for (int i = 0; i < n; ++i, ++x) {
                if (x < 0 || x >= g_screenW) continue;
                if (mode == 0) { line[x] = colour; continue; }
                const WORD d = line[x];
                int dr = ((d >> rs) & 0x1F) + cr, dg = ((d >> 5) & gm) + cg, db = (d & 0x1F) + cb;
                if (dr > 0x1F) dr = 0x1F;
                if (dg > gm) dg = gm;
                if (db > 0x1F) db = 0x1F;
                line[x] = (WORD)((dr << rs) | (dg << 5) | db);
            }
            type = 0;
        }
    }
}

void DrawSpriteText(int x, int y, const char* text, int spacing, WORD* bits, int pitch,
                    int font, int r, int g, int b, int mode, bool cursor)
{
    if (!text) return;                                 // bits NULL: GPU (Gfx::Screen)
    // the colour in the screen format
    WORD colour = g_pixelFormat == 2
        ? (WORD)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xFF) >> 3))
        : (WORD)(((r & 0xF8) << 7) | ((g & 0xF8) << 2) | ((b & 0xFF) >> 3));
    if (font >= FONT_02_DARK && font <= FONT_BRIEF_B) mode += 100;
    int pen = x;
    int width = 0;
    for (const char* s = text; *s; ++s) {
        const int ch = (signed char)*s;
        if (ch == ' ') { pen += 4; continue; }
        if (ch == '|') pen += 2;
        SowFrame f = Glyph(font, ch);
        const SowFrameHeader* h = (const SowFrameHeader*)f;
        width = f ? h->w : -1;                         // (w + 1) - 1, -1 without a glyph
        if (f) {
            // the glyph's left edge at the pen: the original passes pen + hotX
            // (+ scroll) and the blitters take hotX (and the scroll) off again
            const int gx = pen + h->hotX, gy = y;
            switch (mode) {                            // bytes
            case 0:   DrawMask(pen, y - h->hotY, f, bits, pitch, colour, 0); break;
            case 1:   DrawMask(pen, y - h->hotY, f, bits, pitch, colour, 1); break;
            case 2:   DrawMask(pen, y - h->hotY, f, bits, pitch, colour, 2); break;
            case 100: DrawSprite(gx + g_scrollX, gy + g_scrollY, false, f, bits, pitch); break;
            case 101: DrawSpriteAdd(gx + g_scrollX, gy + g_scrollY, false, f, bits, pitch); break;
            case 102: DrawSpriteHalfAdd(gx + g_scrollX, gy + g_scrollY, f, bits, pitch); break;
            }
        }
        pen += width + spacing;
        if (ch == ':' && font == FONT_SMALL_I)         // the value after a label is white
            colour = g_pixelFormat == 2 ? 0xFFFF : 0x7FFF;
    }
    if (cursor) {
        pen -= width / 2;
        if (font == FONT_BRIEF_S && g_sprBriefS[94])  // glyph '~', its hotspot at the pen
            DrawSpriteAdd(pen + g_scrollX, y + g_scrollY, false, g_sprBriefS[94], bits, pitch);
        else if (font == FONT_BRIEF_B && g_sprBriefB[94])
            DrawSpriteAdd(pen + g_scrollX, y + 3 + g_scrollY, false, g_sprBriefB[94], bits, pitch);
    }
}

int SpriteTextWidth(const char* text, int spacing, int font)
{
    if (!text) return 0;
    int w = 0;
    for (const char* s = text; *s; ++s) {
        const int ch = (signed char)*s;
        if (ch == ' ') { w += 4; continue; }
        SowFrame f = Glyph(font, ch);
        const int gw = f ? ((const SowFrameHeader*)f)->w + 1 : 0;
        w += gw + spacing - 1;
    }
    return w;
}

void DrawOutlinedText(int x, int y, const char* text, WORD* bits, int pitch,
                      int font, int r, int g, int b)
{
    DrawSpriteText(x, y, text, -3, bits, pitch, font + 1, 0, 0, 0);
    DrawSpriteText(x + 2, y, text, 1, bits, pitch, font, r, g, b);
}
