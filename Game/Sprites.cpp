// Sprites.cpp – .tsp loading and the RLE blitter (see Sprites.h for the format)
#include "Sprites.h"
#include "Renderer.h"
#include "OpenData.h"
#include "SowGlobals.h"
#include "Surface.h"

int g_scrollX = 0;
int g_scrollY = 0;

static inline WORD Rd16(const BYTE* p, DWORD wordIdx) { return ((const WORD*)p)[wordIdx]; }

static inline DWORD RowStart(SowFrame f, int row)
{
    const WORD* t = (const WORD*)(f + 0x10) + row * 2;
    return (DWORD)t[0] | ((DWORD)t[1] << 16);
}

// ===========================================================================
// LoadTsp
// ===========================================================================
bool LoadTsp(std::string name, SowFrame* frames, int maxFrames, BYTE** pData, int* outCount)
{
    // append ".tsp" unless the name already has an extension of up to 3 chars
    int len = (int)name.size();
    bool hasExt = false;
    for (int i = 1; i <= 4 && i <= len; ++i)
        if (name[len - i] == '.') hasExt = true;
    bool to555 = false;
    if (!hasExt) {
        name += ".tsp";
        to555 = (g_pixelFormat == 1);                  // only converted when ".tsp" was appended
    }

    if (*pData) { free(*pData); *pData = NULL; Gfx::ForgetSprites(); }
    std::string path = ResolveDataPath("data/" + name);   // NOT original: OpenSOWData (e.g. CampaignLevels\Mnn.til)

    DWORD openSize = 0;
    BYTE* data = ReadOpenTsp(name, &openSize);         // sprites2\... rebuilt from PNG frames
    long size = (long)openSize;
    if (!data) {
        FILE* f = SowFopen(path, "rb");
        if (!f) { FatalError("Can't open '" + path + "' file!"); return false; }
        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (size < 1) { fclose(f); FatalError("Wrong file size '" + path + "'"); return false; }
        data = (BYTE*)malloc(size);
        fread(data, 1, size, f);
        fclose(f);
    }
    *pData = data;

    int n = 0;
    long pos = 0;
    for (;;) {
        if (pos + 4 > size) break;                     // NOT original: bounds check
        DWORD frameSize = *(const DWORD*)(data + pos);
        pos += 4;
        if (frameSize == 0) break;
        if (n >= maxFrames) {
            FatalError("file '" + name + "' is corupted!!! (Overloaded)");
            free(data); *pData = NULL;
            return false;
        }
        frames[n++] = data + pos;
        pos += frameSize;
    }
    for (int i = n; i < maxFrames; ++i) frames[i] = NULL;   // NOT original (arrays are global/zeroed)

    if (to555)
        for (int i = 0; i < n; ++i) ConvertFrameTo555((BYTE*)frames[i]);

    // original: registers the file with the sprite cache (not needed here)
    if (outCount) *outCount = n;
    return true;
}

void FreeTsp(SowFrame* frames, int maxFrames, BYTE** pData)
{
    if (*pData) { free(*pData); *pData = NULL; Gfx::ForgetSprites(); }
    for (int i = 0; i < maxFrames; ++i) frames[i] = NULL;
}

// ===========================================================================
// RGB565 -> RGB555 for every copied pixel of the frame
// ===========================================================================
void ConvertFrameTo555(BYTE* f)
{
    if (!f) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    WORD* w = (WORD*)f;
    for (int row = 0; row < hd->h; ++row) {
        DWORD i = RowStart(f, row);
        int segs = w[i], type = w[i + 1];
        i += 2;
        for (int s = 0; s < segs; ++s) {
            if (type == 0) { ++i; type = 1; }
            else if (type == 1) {
                int n = (short)w[i++];
                for (int k = 0; k < n; ++k, ++i)
                    w[i] = (WORD)(((w[i] >> 1) & 0x7FE0) | (w[i] & 0x1F));
                type = 0;
            }
            else return;
        }
    }
}

// ===========================================================================
// DrawSprite
//  The original has 4 paths: {no clip, horizontal clip} x {plain, depth test}.
//  The depth test (third argument) draws a pixel only
//  where the depth mask g_pScreenBuf2 (pitch) is below
//  the current stamp: the building masks and the
//  terrain depth tiles stamped this view hide what is drawn behind them.
// ===========================================================================
static void DrawSpriteMasked(int x, int y, SowFrame f, WORD* dst, int pitch, bool shade);

// A null target (Gfx::Screen) draws through the GPU renderer, where (mask & maskBits) == maskValue
static void GpuSprite(int x, int y, SowFrame f, Gfx::Color tint, Gfx::Blend b, int maskBits = 0, int maskValue = 0)
{
    Gfx::MaskTest(maskBits, maskValue);
    Gfx::DrawSprite(f, x - g_scrollX, y - g_scrollY, tint, b);
    if (maskBits) Gfx::MaskTest(0, 0);
}

// Darken16 once / twice on the GPU: dst minus a constant
static const Gfx::Color kDarken1 = Gfx::Gray(6 / 31.f), kDarken2 = Gfx::Gray(12 / 31.f);

void DrawSprite(int x, int y, bool depthTest, SowFrame f, WORD* dst, int pitch)
{
    if (!dst) { GpuSprite(x, y, f, Gfx::White, Gfx::BLEND_ALPHA, depthTest ? Gfx::MASK_DEPTH : 0); return; }
    if (depthTest && g_pScreenBuf2) { DrawSpriteMasked(x, y, f, dst, pitch, false); return; }
    if (!f || !dst) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    int x0 = x - (hd->hotX + g_scrollX);
    int y0 = y - (hd->hotY + g_scrollY);
    int rows = (WORD)hd->h;
    const int maxX = g_screenW - 1;
    const int maxY = g_screenH;

    if (x0 + (WORD)hd->w < 0 || x0 > maxX) return;      // completely off screen
    if (y0 + rows < 0 || y0 > maxY) return;

    int firstRow = 0;
    if (y0 < 0) { firstRow = -y0; rows += y0; y0 = 0; }
    if (y0 + rows > maxY) rows = maxY - y0;
    const bool clipX = !(x0 >= 0 && x0 + (WORD)hd->w <= maxX);

    const WORD* w = (const WORD*)f;
    WORD* line = dst + y0 * pitch;
    for (int r = 0; r < rows; ++r, line += pitch) {
        DWORD i = RowStart(f, firstRow + r);
        int segs = w[i], type = w[i + 1];
        i += 2;
        int px = x0;
        for (int s = 0; s < segs; ++s) {
            if (type == 0) { px += w[i++]; type = 1; }
            else if (type == 1) {
                int n = (short)w[i++];
                if (!clipX)
                    memcpy(line + px, w + i, n * 2);
                else
                    for (int k = 0; k < n; ++k)
                        if ((unsigned)(px + k) < (unsigned)g_screenW) line[px + k] = w[i + k];
                i += n; px += n; type = 0;
            }
            else return;                                // corrupt frame
        }
    }
}

// Darken16 is defined further down (the table)
static inline WORD Darken16(WORD p);

// (depth test) and (shade = also the shadow mask)
static void DrawSpriteMasked(int x, int y, SowFrame f, WORD* dst, int pitch, bool shade)
{
    extern BYTE g_depthStamp, g_depthStamp2;           // (LevelMap.cpp)
    if (!f || !dst) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    int x0 = x - (hd->hotX + g_scrollX);
    int y0 = y - (hd->hotY + g_scrollY);
    int rows = (WORD)hd->h;
    const int maxX = g_screenW - 1;
    const int maxY = g_screenH;
    if (x0 + (WORD)hd->w < 0 || x0 > maxX) return;
    if (y0 + rows < 0 || y0 > maxY) return;
    int firstRow = 0;
    if (y0 < 0) { firstRow = -y0; rows += y0; y0 = 0; }
    if (y0 + rows > maxY) rows = maxY - y0;

    const BYTE depth = g_depthStamp, shadow = g_depthStamp2;
    const WORD* w = (const WORD*)f;
    WORD* line = dst + y0 * pitch;
    const BYTE* dm = g_pScreenBuf2 + y0 * g_screenW;   // pitch
    const BYTE* sm = g_pScreenBuf1 ? g_pScreenBuf1 + y0 * g_screenW : NULL;   // pitch
    for (int r = 0; r < rows; ++r, line += pitch, dm += g_screenW, sm = sm ? sm + g_screenW : NULL) {
        DWORD i = RowStart(f, firstRow + r);
        int segs = w[i], type = w[i + 1];
        i += 2;
        int px = x0;
        for (int s = 0; s < segs; ++s) {
            if (type == 0) { px += w[i++]; type = 1; }
            else if (type == 1) {
                int n = (short)w[i++];
                for (int k = 0; k < n; ++k) {
                    const int c = px + k;
                    if ((unsigned)c >= (unsigned)g_screenW || dm[c] >= depth) continue;
                    WORD p = w[i + k];
                    if (shade && sm && sm[c] >= shadow) p = Darken16(Darken16(p));
                    line[c] = p;
                }
                i += n; px += n; type = 0;
            }
            else return;
        }
    }
}

void DrawSpriteUnit(int x, int y, SowFrame f, WORD* dst, int pitch)
{
    if (!dst) {                                        // GPU: the sprite, then darkened over the shadow mask
        GpuSprite(x, y, f, Gfx::White, Gfx::BLEND_ALPHA, Gfx::MASK_DEPTH, 0);
        Gfx::MaskTest(Gfx::MASK_DEPTH | Gfx::MASK_SHADOW, Gfx::MASK_SHADOW);
        Gfx::DrawShape(f, x - g_scrollX, y - g_scrollY, kDarken2, Gfx::BLEND_SUB);
        Gfx::MaskTest(0, 0);
        return;
    }
    if (!g_pScreenBuf2) { DrawSprite(x, y, false, f, dst, pitch); return; }
    DrawSpriteMasked(x, y, f, dst, pitch, true);
}

// ===========================================================================
// ground unit shadow (x, y, frame, dst, pitch): a .sha frame (no
//  pixel data after the run length); each pixel is darkened once
//  only where the depth mask g_pScreenBuf2 is below the stamp, so a
//  unit's shadow does not fall over a building that stands in front of it.
// ===========================================================================
void DrawSpriteShadowDepth(int x, int y, SowFrame f, WORD* dst, int pitch)
{
    extern BYTE g_depthStamp;                          // (LevelMap.cpp)
    if (!f) return;
    if (!dst) {                                        // GPU: darkened where the depth mask is clear
        const SowFrameHeader* hd = (const SowFrameHeader*)f;
        Gfx::MaskTest(Gfx::MASK_DEPTH, 0);
        Gfx::DrawMask(f, x - hd->hotX - g_scrollX, y - hd->hotY - g_scrollY, kDarken1, Gfx::BLEND_SUB);
        Gfx::MaskTest(0, 0);
        return;
    }
    if (!g_pScreenBuf2) { DrawSpriteShadow(x, y, f, dst, pitch, false); return; }
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    int x0 = x - (hd->hotX + g_scrollX);
    int y0 = y - (hd->hotY + g_scrollY);
    int rows = (WORD)hd->h;
    const int maxX = g_screenW - 1;
    const int maxY = g_screenH;
    if (x0 + (WORD)hd->w < 0 || x0 > maxX) return;
    if (y0 + rows < 0 || y0 > maxY) return;
    int firstRow = 0;
    if (y0 < 0) { firstRow = -y0; rows += y0; y0 = 0; }
    if (y0 + rows > maxY) rows = maxY - y0;

    const BYTE depth = g_depthStamp;
    const WORD* w = (const WORD*)f;
    WORD* line = dst + y0 * pitch;
    const BYTE* dm = g_pScreenBuf2 + y0 * g_screenW;
    for (int r = 0; r < rows; ++r, line += pitch, dm += g_screenW) {
        DWORD i = RowStart(f, firstRow + r);
        int segs = w[i], type = w[i + 1];
        i += 2;
        int px = x0;
        for (int s = 0; s < segs; ++s) {
            if (type == 0) { px += w[i++]; type = 1; }
            else if (type == 1) {
                int n = (short)w[i++];
                for (int k = 0; k < n; ++k) {
                    const int c = px + k;
                    if ((unsigned)c < (unsigned)g_screenW && dm[c] < depth)
                        line[c] = Darken16(line[c]);
                }
                px += n; type = 0;
            }
            else return;
        }
    }
}

// ===========================================================================
// with the depth flag 0: subtractive blend of a colour
//  frame - every channel of the screen minus the frame's channel / 4
//  or / 2, clamped at 0. Used for units\turrets_shadow under the
//  map objects and the cloud shadows.
// ===========================================================================
void DrawSpriteSubtract(int x, int y, SowFrame f, WORD* dst, int pitch, bool half)
{
    if (!dst) { GpuSprite(x, y, f, Gfx::Gray(half ? 0.5f : 0.25f), Gfx::BLEND_SUB); return; }
    if (!f) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    int x0 = x - (hd->hotX + g_scrollX);
    int y0 = y - (hd->hotY + g_scrollY);
    int rows = (WORD)hd->h;
    const int maxX = g_screenW - 1;
    const int maxY = g_screenH;
    if (x0 + (WORD)hd->w < 0 || x0 > maxX) return;
    if (y0 + rows < 0 || y0 > maxY) return;
    int firstRow = 0;
    if (y0 < 0) { firstRow = -y0; rows += y0; y0 = 0; }
    if (y0 + rows > maxY) rows = maxY - y0;

    const int sh = half ? 1 : 2;
    const WORD* w = (const WORD*)f;
    WORD* line = dst + y0 * pitch;
    for (int r = 0; r < rows; ++r, line += pitch) {
        DWORD i = RowStart(f, firstRow + r);
        int segs = w[i], type = w[i + 1];
        i += 2;
        int px = x0;
        for (int s = 0; s < segs; ++s) {
            if (type == 0) { px += w[i++]; type = 1; }
            else if (type == 1) {
                int n = (short)w[i++];
                for (int k = 0; k < n; ++k) {
                    const int c = px + k;
                    if ((unsigned)c >= (unsigned)g_screenW) continue;
                    const WORD sp = w[i + k], d = line[c];
                    int rr, gg, bb;
                    if (g_pixelFormat == 2) {          // 565
                        rr = (d >> 11) - ((sp >> 11) >> sh);
                        gg = ((d >> 5) & 0x3F) - (((sp >> 5) & 0x3F) >> sh);
                        bb = (d & 0x1F) - ((sp & 0x1F) >> sh);
                        if (rr < 0) rr = 0; if (gg < 0) gg = 0; if (bb < 0) bb = 0;
                        line[c] = (WORD)((rr << 11) | (gg << 5) | bb);
                    } else {                           // 555
                        rr = ((d >> 10) & 0x1F) - (((sp >> 10) & 0x1F) >> sh);
                        gg = ((d >> 5) & 0x1F) - (((sp >> 5) & 0x1F) >> sh);
                        bb = (d & 0x1F) - ((sp & 0x1F) >> sh);
                        if (rr < 0) rr = 0; if (gg < 0) gg = 0; if (bb < 0) bb = 0;
                        line[c] = (WORD)((rr << 10) | (gg << 5) | bb);
                    }
                }
                i += n; px += n; type = 0;
            }
            else return;
        }
    }
}

// Menu hit test (inlined many times)
bool SpriteHit(SowFrame f, int x, int y, int mx, int my)
{
    if (!f) return false;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    int x0 = x - hd->hotX, y0 = y - hd->hotY;
    int x1 = x0 + (short)(hd->w + 1), y1 = y0 + (short)(hd->h + 1);
    return mx > x0 && my > y0 && mx < x1 && my < y1;
}

// ===========================================================================
// saturating add of two 16-bit pixels
// ===========================================================================
WORD AddColor16(WORD a, WORD b)
{
    if (g_pixelFormat == 2) {                           // 565
        int r = (a >> 11) + (b >> 11);                 if (r > 0x1F) r = 0x1F;
        int g = ((a >> 5) & 0x3F) + ((b >> 5) & 0x3F); if (g > 0x3F) g = 0x3F;
        int bl = (a & 0x1F) + (b & 0x1F);              if (bl > 0x1F) bl = 0x1F;
        return (WORD)((r << 11) | (g << 5) | bl);
    }
    int r = ((a >> 10) & 0x1F) + ((b >> 10) & 0x1F);   if (r > 0x1F) r = 0x1F;
    int g = ((a >> 5) & 0x1F) + ((b >> 5) & 0x1F);     if (g > 0x1F) g = 0x1F;
    int bl = (a & 0x1F) + (b & 0x1F);                  if (bl > 0x1F) bl = 0x1F;
    return (WORD)((r << 10) | (g << 5) | bl);
}

// ===========================================================================
// DrawSpriteAdd – same clipping as DrawSprite, additive pixels
// ===========================================================================
static void DrawSpriteAddImpl(int x, int y, SowFrame f, WORD* dst, int pitch, bool half);
void DrawSpriteAdd(int x, int y, bool depthTest, SowFrame f, WORD* dst, int pitch)
{
    (void)depthTest;
    if (!dst) { GpuSprite(x, y, f, Gfx::White, Gfx::BLEND_ADD); return; }
    DrawSpriteAddImpl(x, y, f, dst, pitch, false);
}

// DrawSpriteHalfAdd - like DrawSpriteAdd but each source channel is
// halved first (dst + src / 2, saturating). CSowButton draw mode 2 ("dimmed" icons).
void DrawSpriteHalfAdd(int x, int y, SowFrame f, WORD* dst, int pitch)
{
    if (!dst) { GpuSprite(x, y, f, Gfx::Gray(0.5f), Gfx::BLEND_ADD); return; }
    DrawSpriteAddImpl(x, y, f, dst, pitch, true);
}

static void DrawSpriteAddImpl(int x, int y, SowFrame f, WORD* dst, int pitch, bool half)
{
    const WORD halfMask = (g_pixelFormat == 2) ? 0x7BEF : 0x3DEF;
    if (!f || !dst) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    int x0 = x - (hd->hotX + g_scrollX);
    int y0 = y - (hd->hotY + g_scrollY);
    int rows = (WORD)hd->h;
    const int maxX = g_screenW - 1;
    const int maxY = g_screenH;

    if (x0 + (WORD)hd->w < 0 || x0 > maxX) return;
    if (y0 + rows < 0 || y0 > maxY) return;

    int firstRow = 0;
    if (y0 < 0) { firstRow = -y0; rows += y0; y0 = 0; }
    if (y0 + rows > maxY) rows = maxY - y0;

    const WORD* w = (const WORD*)f;
    WORD* line = dst + y0 * pitch;
    for (int r = 0; r < rows; ++r, line += pitch) {
        DWORD i = RowStart(f, firstRow + r);
        int segs = w[i], type = w[i + 1];
        i += 2;
        int px = x0;
        for (int s = 0; s < segs; ++s) {
            if (type == 0) { px += w[i++]; type = 1; }
            else if (type == 1) {
                int n = (short)w[i++];
                for (int k = 0; k < n; ++k)
                    if ((unsigned)(px + k) < (unsigned)g_screenW)
                        line[px + k] = AddColor16(half ? (WORD)((w[i + k] >> 1) & halfMask) : w[i + k], line[px + k]);
                i += n; px += n; type = 0;
            }
            else return;
        }
    }
}

// ===========================================================================
// SpritePixelHit(mx, my, x, y, frame)
// ===========================================================================
bool SpritePixelHit(int mx, int my, int x, int y, SowFrame f)
{
    if (!f) return false;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    int px = x - hd->hotX;
    int py = y - hd->hotY;
    if (mx < px || mx >= px + (WORD)hd->w) return false;
    if (my < py || my >= py + (WORD)hd->h) return false;
    int row = my - py;
    if ((WORD)row >= (WORD)hd->h) return false;

    const WORD* w = (const WORD*)f;
    DWORD i = RowStart(f, row);
    int segs = w[i], type = w[i + 1];
    i += 2;
    for (short s = 0; s < segs; ++s) {
        if (type == 0) {                                // transparent run
            int n = (short)w[i++];
            if (mx >= px && mx < px + n) return false;
            px += n; type = 1;
        } else if (type == 1) {                         // opaque run
            int n = (short)w[i];
            i += n + 1;
            if (mx >= px && mx < px + n) return true;
            px += n; type = 0;
        } else
            return false;
    }
    return true;                                        // right of the last run
}

// ===========================================================================
// (last argument 0)  darken a rectangle
// ===========================================================================
static inline WORD Darken16(WORD p)
{
    if (g_pixelFormat == 2) {                           // 565: r-6, g-12, b-6
        int r = (p >> 11) - 6, g = ((p >> 5) & 0x3F) - 12, b = (p & 0x1F) - 6;
        if (r < 0) r = 0; if (g < 0) g = 0; if (b < 0) b = 0;
        return (WORD)((r << 11) | (g << 5) | b);
    }
    int r = ((p >> 10) & 0x1F) - 6, g = ((p >> 5) & 0x1F) - 6, b = (p & 0x1F) - 6;
    if (r < 0) r = 0; if (g < 0) g = 0; if (b < 0) b = 0;
    return (WORD)((r << 10) | (g << 5) | b);
}

void DarkenRect(int x0, int y0, int x1, int y1, WORD* dst, int pitch)
{
    if (!dst) { Gfx::Fill(RECT{ x0, y0, x1, y1 }, Gfx::Gray(6 / 31.f), Gfx::BLEND_SUB); return; }
    for (int y = y0; y < y1; ++y) {
        WORD* row = dst + y * pitch;
        for (int x = x0; x < x1; ++x) row[x] = Darken16(row[x]);
    }
}

// ===========================================================================
// DrawSpriteShadow(x, y, frame, dst, pitch, hasPixels)
//  Same clipping as DrawSprite; every pixel under a copy run is darkened with
//  the table. The .sha frames carry no pixel data after the run
//  length (hasPixels = 0, as the buildings call it).
// ===========================================================================
void DrawSpriteShadow(int x, int y, SowFrame f, WORD* dst, int pitch, bool hasPixels)
{
    if (!f) return;
    if (!dst) {                                        // GPU: the same darkening
        const SowFrameHeader* h = (const SowFrameHeader*)f;
        if (hasPixels) Gfx::DrawShape(f, x - g_scrollX, y - g_scrollY, kDarken1, Gfx::BLEND_SUB);
        else           Gfx::DrawMask(f, x - h->hotX - g_scrollX, y - h->hotY - g_scrollY, kDarken1, Gfx::BLEND_SUB);
        return;
    }
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    int x0 = x - (hd->hotX + g_scrollX);
    int y0 = y - (hd->hotY + g_scrollY);
    int rows = (WORD)hd->h;
    const int maxX = g_screenW - 1;
    const int maxY = g_screenH;

    if (x0 + (WORD)hd->w < 0 || x0 > maxX) return;
    if (y0 + rows < 0 || y0 > maxY) return;

    int firstRow = 0;
    if (y0 < 0) { firstRow = -y0; rows += y0; y0 = 0; }
    if (y0 + rows > maxY) rows = maxY - y0;

    const WORD* w = (const WORD*)f;
    WORD* line = dst + y0 * pitch;
    for (int r = 0; r < rows; ++r, line += pitch) {
        DWORD i = RowStart(f, firstRow + r);
        int segs = w[i], type = w[i + 1];
        i += 2;
        int px = x0;
        for (int s = 0; s < segs; ++s) {
            if (type == 0) { px += w[i++]; type = 1; }
            else if (type == 1) {
                int n = (short)w[i++];
                if (hasPixels) i += n;
                for (int k = 0; k < n; ++k)
                    if ((unsigned)(px + k) < (unsigned)g_screenW)
                        line[px + k] = Darken16(line[px + k]);
                px += n; type = 0;
            }
            else return;
        }
    }
}

// ===========================================================================
// additive line
// ===========================================================================
void DrawLineAdd(int x0, int y0, int x1, int y1, WORD color, WORD* dst, int pitch)
{
    if (!dst) {                                        // GPU
        if (x0 == x1 || y0 == y1)
            Gfx::Fill(RECT{ min(x0, x1), min(y0, y1), max(x0, x1) + 1, max(y0, y1) + 1 }, Gfx::Rgb565(color), Gfx::BLEND_ADD);
        else
            Gfx::Line(x0, y0, x1, y1, Gfx::Rgb565(color), 1.f, Gfx::BLEND_ADD);
        return;
    }
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int sx = (x1 < x0) ? -1 : 1, sy = (y1 < y0) ? -1 : 1;
    int x = x0, y = y0;
    auto plot = [&](int px, int py) {
        if (px < 0 || px >= g_screenW || py < 0 || py >= g_screenH) return;
        WORD& d = dst[py * pitch + px];
        d = AddColor16(color, d);
    };
    if (dx > dy) {                                      // x-major
        int err = 2 * dy - dx;
        while (x != x1) {
            x += sx;
            if (err >= 0) { y += sy; err += 2 * (dy - dx); } else err += 2 * dy;
            plot(x, y);
        }
    } else {                                            // y-major
        int err = 2 * dx - dy;
        while (y != y1) {
            y += sy;
            if (err >= 0) { x += sx; err += 2 * (dx - dy); } else err += 2 * dx;
            plot(x, y);
        }
    }
}

// ===========================================================================
// Screen-space primitives (null dst: GPU)
// ===========================================================================
static bool ClipRect(int& x0, int& y0, int& x1, int& y1)
{
    x0 = max(x0, 0); y0 = max(y0, 0);
    x1 = min(x1, g_screenW); y1 = min(y1, g_screenH);
    return x0 < x1 && y0 < y1;
}

void FillRect16(int x0, int y0, int x1, int y1, WORD color, WORD* dst, int pitch)
{
    if (!ClipRect(x0, y0, x1, y1)) return;
    if (!dst) { Gfx::Fill(RECT{ x0, y0, x1, y1 }, Gfx::Rgb565(color)); return; }
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) dst[y * pitch + x] = color;
}

void AddRect16(int x0, int y0, int x1, int y1, WORD color, WORD* dst, int pitch)
{
    if (!ClipRect(x0, y0, x1, y1)) return;
    if (!dst) { Gfx::Fill(RECT{ x0, y0, x1, y1 }, Gfx::Rgb565(color), Gfx::BLEND_ADD); return; }
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) dst[y * pitch + x] = AddColor16(color, dst[y * pitch + x]);
}

void PutPixel16(int x, int y, WORD color, WORD* dst, int pitch)
{
    FillRect16(x, y, x + 1, y + 1, color, dst, pitch);
}

// ===========================================================================
// In-game draw target
// ===========================================================================
ScreenLock::ScreenLock()
{
    if (Gfx::Ready()) { ok = true; return; }
    SurfaceDesc sd = {};
    if (!g_pBackBuffer || !g_pBackBuffer->Lock(&sd)) return;
    bits = (WORD*)sd.lpSurface;
    pitch = sd.lPitch / 2;
    ok = m_locked = true;
}

ScreenLock::~ScreenLock()
{
    if (m_locked) g_pBackBuffer->Unlock();
}

SowSurface* ScreenSurface()
{
    return Gfx::Ready() ? nullptr : g_pBackBuffer;
}

void ScreenLine(int x0, int y0, int x1, int y1, WORD color, int width)
{
    if (SowSurface* s = ScreenSurface()) { s->Line(x0, y0, x1, y1, color, width); return; }
    // thick lines grow right / below like SowSurface::Line
    const bool steep = abs(y1 - y0) > abs(x1 - x0);
    for (int k = 0; k < max(1, width); ++k)
        Gfx::Line(x0 + (steep ? k : 0), y0 + (steep ? 0 : k), x1 + (steep ? k : 0), y1 + (steep ? 0 : k), Gfx::Rgb565(color));
}

void ScreenFrame(const RECT& r, WORD color)
{
    if (SowSurface* s = ScreenSurface()) { s->Frame(r, color); return; }
    if (r.right <= r.left || r.bottom <= r.top) return;
    FillRect16(r.left, r.top, r.right, r.top + 1, color, nullptr, 0);
    FillRect16(r.left, r.bottom - 1, r.right, r.bottom, color, nullptr, 0);
    FillRect16(r.left, r.top, r.left + 1, r.bottom, color, nullptr, 0);
    FillRect16(r.right - 1, r.top, r.right, r.bottom, color, nullptr, 0);
}
