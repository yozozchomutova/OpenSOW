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
int  SyncIntervalFor60(SDL_Window* window);                   // 1 at 60 Hz, 2 above, 0 below (no vsync)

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
// Scaled around the hotspot
void DrawSpriteScaled(SowFrame frame, float x, float y, float scale, Color tint = White, Blend b = BLEND_ALPHA);
// The frame's brightness is the opacity of one flat color (smoke)
void DrawSmoke(SowFrame frame, float x, float y, float scale, Color c);
// Soft dark line on the ground along the lower outline of a frame, draw it before the frame
void DrawContactShadow(SowFrame frame, int x, int y, float alpha);
// Line through pixel centres, both ends included
void Line(int x0, int y0, int x1, int y1, Color c, float width = 1.f, Blend b = BLEND_ALPHA);
// Scene stencil masks, cleared every frame (the CPU depth / shadow mask buffers)
enum { MASK_DEPTH = 1, MASK_SHADOW = 2, MASK_BUILDING = 4 };   // BUILDING: MASK_DEPTH of buildings only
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
// Custom shaders (scene draws only, not the overlay): SPIR-V, an empty stage = the built-in one.
// Inputs as in Shaders/sprite.vert, sprite.frag and, for DrawInstance, sprite_inst.vert.
struct Shader;
Shader* CreateShader(const void* vert, size_t vertBytes, const void* frag, size_t fragBytes);   // null = not SPIR-V
void FreeShader(Shader*& s);
const int SHADER_PARAMS = 24;                        // push constants stay within 128 bytes, every GPU has those
void SetShaderParams(Shader* s, const float* values, int count);   // for later draws with it, the rest = 0
// Later Draw / DrawInstance calls use it; null = built-in
void UseShader(Shader* s);
// Quad for a custom shader (UseShader), uv 0..1; c = its color input, any numbers
void DrawQuad(float x0, float y0, float x1, float y1, Color c);
// What shaders see as frame: seconds, map position of the screen corner (zoom = the world scale)
void SetShaderFrame(float seconds, float mapX, float mapY);
// Battlefield effects, only there while something uses them: the scene is untouched otherwise.
// They cover the draws up to EndWorld(); positions and sizes are scene pixels, like Draw
struct Glow { float x, y, radius; Color color; };    // one bright sprite, color = average of its lit pixels
void SetGlow(bool on);                               // later additive sprites shine: they feed the bloom and Glows()
struct GlowScope { GlowScope(bool on = true) { SetGlow(on); } ~GlowScope() { SetGlow(false); } };
const std::vector<Glow>& Glows();                    // shining sprites drawn this frame
void SetBloom(float strength);                       // this frame, 0 = off
void LightPoint();                                   // lights shine on what was drawn so far, not on later draws
void EndWorld();                                     // the interface follows
void DrawLight(float x, float y, float rx, float ry, Color c);   // adds light to the picture under it, color may be > 1
void DrawShock(float x, float y, float rx, float ry, float push);   // ring pushing the picture outwards, push in pixels
void DrawHaze(float x, float y, float rx, float ry, float wobble);  // hot air, wobble in pixels
// Like Draw, but consecutive calls with one texture are one instanced GPU draw.
// topShift = the top edge moved right by that many pixels; random = 0..1 for shaders
void DrawInstance(Texture* t, const RECT& dst, const RECT& src, Color tint, float topShift = 0.f, float random = 0.f);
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
