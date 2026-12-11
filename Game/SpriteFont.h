// SpriteFont.h – the game's sprite fonts (loaded by CGameFrame::LoadSpriteFonts
// ) and their text routines.
//
// Fonts (index = argument `font`, the tables are 100 frames each
// glyph = character - 0x20):
//   0 small_i.msk   1 small_o.msk   2 medium_i.msk  3 medium_o.msk
//   4 big_i.msk     5 big_o.msk     6 msg_i.msk     7 msg_o.msk
//   8 font02_dark   9 font02_light 10 font_msg2    11 font_briefing_small
//  12 font_briefing_big
// 0..7 are masks (.msk: the RLE rows of a sprite without pixel data, each copy
// run is a count only) drawn in one colour; 8..12 are coloured sprites.
// Outlined text: the _o font in black with spacing -3, then the _i font 2 px to
// the right with spacing +1 (e.g. the info box).
#pragma once
#include "SowCommon.h"

enum {
    FONT_SMALL_I = 0, FONT_SMALL_O, FONT_MEDIUM_I, FONT_MEDIUM_O, FONT_BIG_I, FONT_BIG_O,
    FONT_MSG_I, FONT_MSG_O, FONT_02_DARK, FONT_02_LIGHT, FONT_MSG2, FONT_BRIEF_S, FONT_BRIEF_B,
    FONT_COUNT
};

// DrawText(x, y, text, spacing, bits, pitch, font, r, g, b, mode, cursor)
//  Glyph by glyph from (x, y): the glyph's left edge at the pen (frame +0x04 is
//  added back, the blitters subtract it), the pen moves by the glyph width
//  (frame +0x00) + spacing; ' ' moves 4 px, '|' 2 px more before its glyph.
//  Mask fonts, by mode: 0 fill with the colour, 1 add it
// 2 add half of it. Sprite fonts (8..12, mode +100)
//  0 DrawSprite, 1 additive, 2 half additive.
//  Font 0: after a ':' the rest is white (0xFFFF / 0x7FFF).
//  cursor: back half a glyph, then glyph '~' (94) of font 11 / 12 (font 12: y + 3), additive.
//  (x, y) are screen coordinates (the original adds the scroll
// that the blitters subtract again).
void DrawSpriteText(int x, int y, const char* text, int spacing, WORD* bits, int pitch,
                    int font, int r, int g, int b, int mode = 0, bool cursor = false);
// TextWidth(text, spacing, font): glyph width (frame +0x00)
// spacing per glyph, 4 per space - the pen advance of DrawSpriteText
int  SpriteTextWidth(const char* text, int spacing, int font);
// the info box / panel style: black _o outline (spacing -3), then the _i font at
// x + 2 (spacing +1) in (r, g, b); font = the _i font (0, 2, 4 or 6)
void DrawOutlinedText(int x, int y, const char* text, WORD* bits, int pitch,
                      int font, int r, int g, int b);
