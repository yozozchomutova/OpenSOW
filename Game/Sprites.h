// Sprites.h – .tsp sprite sets (data\sprites2\...\*.tsp) and the RLE sprite blitter.
//
// File format (decoded)
//   repeat { u32 size; BYTE frame[size]; }  until size == 0
// Frame format (decoded)
//   +0x00 i16 w          width  (hit box is w+1)
//   +0x02 i16 h          number of rows
//   +0x04 i16 hotX       x of the frame's origin = drawX - hotX
//   +0x06 i16 hotY       y of the frame's origin = drawY - hotY
//   +0x08 i16[4]         canvas w, canvas h, canvas centre x, centre y (not used by the blitter)
//   +0x10 u32 rowOfs[h]  offset of each row, counted in 16-bit words from the frame start
//   row:  u16 segCount, u16 firstType, then segCount segments that alternate
//         type 0 = u16 n: skip n pixels
//         type 1 = u16 n, then n 16-bit pixels: copy
//   Pixels are RGB565; the loader converts them in place to RGB555 if needed.
#pragma once
#include "SowCommon.h"

typedef const BYTE* SowFrame;

struct SowFrameHeader
{
    short w, h, hotX, hotY;
    short canvasW, canvasH, canvasCX, canvasCY;
};

// Loads "data\<name>.tsp" into one malloc'ed block (*pData) and fills
// frames[0..maxFrames-1] with pointers to each frame. Returns false on error.
bool LoadTsp(std::string name, SowFrame* frames, int maxFrames, BYTE** pData, int* outCount = NULL);
void FreeTsp(SowFrame* frames, int maxFrames, BYTE** pData);

// in-place RGB565 -> RGB555 conversion of one frame
void ConvertFrameTo555(BYTE* frame);

// DrawSprite(x, y, depthTest, frame, dst, pitchInPixels)
// Draws `frame` with its hotspot at (x, y) minus the scroll offset
// (g_scrollX / g_scrollY) into a locked 16-bit surface.
void DrawSprite(int x, int y, bool depthTest, SowFrame frame, WORD* dst, int pitch);
// the unit draw: DrawSprite with the depth test, and pixels over a
// stamped building shadow (g_pScreenBuf1 >= g_depthStamp2) darkened by the table
// (the shadow table applied twice)
void DrawSpriteUnit(int x, int y, SowFrame frame, WORD* dst, int pitch);
// ground unit shadow (.sha), darkened only where the depth mask is below the stamp
void DrawSpriteShadowDepth(int x, int y, SowFrame frame, WORD* dst, int pitch);
// (depth flag 0): screen minus frame colour / 4 (half: / 2)
void DrawSpriteSubtract(int x, int y, SowFrame frame, WORD* dst, int pitch, bool half);

// Hit test used by the menus: the frame's box drawn at (x, y), strict comparisons.
bool SpriteHit(SowFrame frame, int x, int y, int mx, int my);

extern int g_scrollX;
extern int g_scrollY;

// DrawSprite with additive blending: every copied pixel is added to the
// screen pixel per channel, saturating (used for highlights and glows).
void DrawSpriteAdd(int x, int y, bool depthTest, SowFrame frame, WORD* dst, int pitch);
// additive with the source halved per channel (button draw mode 2)
void DrawSpriteHalfAdd(int x, int y, SowFrame frame, WORD* dst, int pitch);

// shadow: darkens the screen under the frame's copy runs.
// hasPixels = false for .sha frames (runs carry no pixel data).
void DrawSpriteShadow(int x, int y, SowFrame frame, WORD* dst, int pitch, bool hasPixels);

// Pixel-exact hit test: (mx, my) is over an opaque run of `frame`
// drawn with its hotspot at (x, y). Past the end of a row counts as a hit.
bool SpritePixelHit(int mx, int my, int x, int y, SowFrame frame);

// ---- 16-bit primitives used by the briefing screen ----
// (mode 0)  darkens [x0,x1) x [y0,y1) with the table
// (each channel -6 in 5-bit units, green -12 in 565; built).
void DarkenRect(int x0, int y0, int x1, int y1, WORD* dst, int pitch);
// Bresenham line, each pixel added (saturating) to the screen
// the start point itself is not drawn, the end point is.
void DrawLineAdd(int x0, int y0, int x1, int y1, WORD color, WORD* dst, int pitch);
// (565) / (555)  saturating per-channel add
WORD AddColor16(WORD a, WORD b);

// Screen-space primitives, clipped; a null dst draws on the GPU
void PutPixel16(int x, int y, WORD color, WORD* dst, int pitch);
void FillRect16(int x0, int y0, int x1, int y1, WORD color, WORD* dst, int pitch);   // [x0,x1) x [y0,y1)
void AddRect16(int x0, int y0, int x1, int y1, WORD color, WORD* dst, int pitch);    // saturating add

// The in-game draw target: the GPU (bits null) when it renders, else the locked back buffer
struct ScreenLock
{
    WORD* bits = nullptr;
    int pitch = 0;
    bool ok = false;
    ScreenLock();
    ~ScreenLock();
    ScreenLock(const ScreenLock&) = delete;
    ScreenLock& operator=(const ScreenLock&) = delete;
private:
    bool m_locked = false;
};
class SowSurface;
// The back buffer, or null when the GPU renders (Font_TextOut / Font_DrawText take null as the GPU)
SowSurface* ScreenSurface();
void ScreenLine(int x0, int y0, int x1, int y1, WORD color, int width = 1);
void ScreenFrame(const RECT& r, WORD color);

// health-bar rasterizer. `scale` is 16 for mobile units
// 20 for airborne units, and the building's +0x78 value for structures.
void DrawHpBar16(int maxHp, int hp, int scale, int worldX, int worldY,
                 WORD* dst, int pitch);
