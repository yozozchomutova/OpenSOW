// Renderer.h - Vulkan 2D renderer: textured quads in game screen coordinates.
// States not ported yet draw on the CPU; their back buffer is drawn as one full-screen layer.
// Sprite blitters (Sprites.h, SpriteFont.h) given Gfx::Screen as target draw here instead.
#pragma once
#include "SowCommon.h"
#include <string>
#include <vector>

class SowSurface;
typedef const BYTE* SowFrame;

namespace Gfx {

WORD* const Screen = nullptr;                        // blitter target meaning "the GPU"

enum Blend { BLEND_OPAQUE, BLEND_ALPHA, BLEND_ADD, BLEND_SUB, BLEND_COUNT };   // SUB: dst - src

struct Color { float r, g, b, a; };
inline Color Rgba(int r, int g, int b, int a = 255) { return { r / 255.f, g / 255.f, b / 255.f, a / 255.f }; }
inline Color Rgb(COLORREF c, float a = 1.f) { return { GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f, a }; }
inline Color Gray(float v) { return { v, v, v, 1.f }; }
Color Rgb565(WORD c);
const Color White = { 1, 1, 1, 1 };

struct Texture;

// Device
std::vector<std::string> Adapters();                 // hardware GPUs, high performance first
void SetAdapter(const char* name);                   // before Init; empty = high performance GPU
bool Init(SDL_Window* window);
void Shutdown();
bool Ready();
bool LastVsynced();                                  // last Present waited for vblank
int  SyncIntervalFor60(SDL_Window* window);                   // 1 at 60 Hz, 2 at 120 Hz..., 0 otherwise

// Textures (invalid after a device loss: check IsValid and recreate)
Texture* CreateTexture(const SowSurface* src);
Texture* CreateTexture565(const WORD* px, int w, int h, int pitchBytes);
Texture* CreateTextureBGRA(const DWORD* px, int w, int h);
void     FreeTexture(Texture*& t);
bool     IsValid(const Texture* t);
int      Width(const Texture* t);
int      Height(const Texture* t);

// Sprite frames (RLE) converted on first use; call ForgetSprites when frames are freed
Texture* SpriteTexture(SowFrame frame);
Texture* MaskTexture(SowFrame frame);                // .msk / .sha frames: white where copied
Texture* ShapeTexture(SowFrame frame);               // sprite frame as a white silhouette
void     ForgetSprites();
void     ForgetSurface(const SowSurface* s);

// Drawing, queued until Present
bool HasDraws();
void Draw(Texture* t, const RECT& dst, const RECT* src = nullptr, Color tint = White, Blend b = BLEND_ALPHA);
void Fill(const RECT& dst, Color c, Blend b = BLEND_ALPHA);
void DrawSprite(SowFrame frame, int x, int y, Color tint = White, Blend b = BLEND_ALPHA);   // hotspot at (x, y)
void DrawMask(SowFrame frame, int left, int top, Color c, Blend b = BLEND_ALPHA);
void DrawShape(SowFrame frame, int x, int y, Color c, Blend b = BLEND_ALPHA);              // hotspot at (x, y)
// Line through pixel centres, both ends included
void Line(int x0, int y0, int x1, int y1, Color c, float width = 1.f, Blend b = BLEND_ALPHA);
// Scene stencil masks, cleared every frame (the CPU depth / shadow mask buffers)
enum { MASK_DEPTH = 1, MASK_SHADOW = 2 };
// Later scene draws land only where (mask & bits) == value; MaskTest(0, 0) ends it
void MaskTest(int bits, int value);
// Sets or clears mask bits under the copy runs of a pixel-less frame (.til / .msk / .sha)
void StampMask(SowFrame frame, int left, int top, int bits, bool set);
// Surface pixels as they are at Present (dst NULL = whole screen)
void DrawSurface(const SowSurface* s, const RECT* dst = nullptr, Blend b = BLEND_OPAQUE);
// Stretch t over dst; cover = keep aspect and crop instead of distorting
void DrawImage(Texture* t, const RECT& dst, bool cover, Color tint = White);
// Rows first, first + 2, ... of the screen filled with c
void Scanlines(int first, Color c, Blend b = BLEND_ALPHA);
// Later draws go on top of the scaled scene and are not captured (the cursor)
void BeginOverlay();
// Scale of later scene positions (world zoom), reset at Present
void SetWorldScale(float s);
// Copy of the last presented scene, without the overlay; null when there is none
Texture* CaptureScene();
// Pixels of the last presented scene as RGB565 (waits for the GPU); false when there is none
bool ReadScene(std::vector<WORD>& px, int& w, int& h);

// TrueType text (Font.h), cached as textures
SIZE TextSize(const char* text, SowFont* font, int charExtra = 0);
SIZE TextSizeW(const wchar_t* text, SowFont* font, int charExtra = 0);
void TextAt(int x, int y, const char* text, SowFont* font, Color c);   // top-left, like TextOut
void TextAtW(int x, int y, const wchar_t* text, SowFont* font, Color c);
// align: DT_LEFT / DT_CENTER / DT_RIGHT (+ DT_END_ELLIPSIS), centred vertically
void Text(const char* text, const RECT& r, int fontH, COLORREF color, UINT align = DT_CENTER,
          float alpha = 1.f, int charExtra = 0);
// Text with a soft glow of glowW pixels fading from glowAlpha to 0
void GlowText(const char* text, const RECT& r, int fontH, COLORREF color, COLORREF glow,
              int glowW, float glowAlpha, int charExtra, float alpha);

// Draws the queue at w x h, scales it to dst inside the client area, then the overlay
bool Present(const RECT& client, const RECT& dst, int w, int h, int syncInterval);

} // namespace Gfx
