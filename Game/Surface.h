// Surface.h – NOT original. Replaces the DirectDraw 6 surfaces (IDirectDrawSurface4)
// of Game.exe with plain system-memory 16-bit RGB565 surfaces.
//
// The game renders entirely on the CPU (Lock + write pixels, colour fills and
// rectangle copies), so DirectDraw was only a pixel container plus a way to get
// to the screen. Each SowSurface is plain top-down 16-bit memory; text goes
// through Font.h, lines through Line/Frame below. The frame is shown by Renderer (Vulkan).
#pragma once
#include "Platform.h"

// What Lock() hands out (field names kept from DDSURFACEDESC2 so the ported
// pixel loops read the same).
struct SurfaceDesc
{
    void* lpSurface;    // first pixel (top-left)
    LONG  lPitch;       // bytes per row
    DWORD dwWidth;
    DWORD dwHeight;
};

class SowSurface
{
public:
    // A w x h surface, cleared to black. NULL on failure (logged with `name`).
    static SowSurface* Create(int w, int h, const char* name = nullptr);
    void Release() { delete this; }

    int   Width()  const { return m_w; }
    int   Height() const { return m_h; }
    WORD* Bits()   const { return m_bits; }
    int   Pitch()  const { return m_pitch; }          // bytes

    // System memory: always succeeds.
    bool Lock(SurfaceDesc* sd);
    void Unlock() {}

    // Solid fill of `rc` (NULL = whole surface), clipped.
    void Fill(const RECT* rc, WORD color);
    // Copy src (srcRc, NULL = whole) into dst (NULL = whole); stretches with
    // nearest-neighbour sampling when the sizes differ (DDBLT_WAIT semantics).
    HRESULT Blt(const RECT* dst, const SowSurface* src, const RECT* srcRc);
    // Unscaled copy to (x, y) (DDBLTFAST_NOCOLORKEY semantics), clipped.
    HRESULT BltFast(int x, int y, const SowSurface* src, const RECT* srcRc);

    // Line from (x0, y0) to (x1, y1) inclusive, `width` px thick, clipped (replaces GDI pens)
    void Line(int x0, int y0, int x1, int y1, WORD color, int width = 1);
    // 1 px outline of r (FrameRect)
    void Frame(const RECT& r, WORD color);

    // COLORREF -> RGB565
    static WORD Color(COLORREF c)
    {
        return (WORD)(((GetRValue(c) & 0xF8) << 8) | ((GetGValue(c) & 0xFC) << 3) | (GetBValue(c) >> 3));
    }

private:
    SowSurface() = default;
    ~SowSurface();
    SowSurface(const SowSurface&) = delete;
    SowSurface& operator=(const SowSurface&) = delete;

    int   m_w = 0, m_h = 0, m_pitch = 0;
    WORD* m_bits = nullptr;
};

// Scale src over the whole of dst keeping its aspect ratio; the overflowing
// edges of src are cropped (centred). No black bars, no distortion.
inline void BltCover(SowSurface* dst, const SowSurface* src)
{
    if (!dst || !src || src->Width() <= 0 || src->Height() <= 0) return;
    const int dw = dst->Width(), dh = dst->Height();
    const int sw = src->Width(), sh = src->Height();
    RECT s = { 0, 0, sw, sh };
    if ((long long)sw * dh > (long long)sh * dw) {     // source wider: crop sides
        int w = (int)((long long)sh * dw / dh);
        s.left = (sw - w) / 2; s.right = s.left + w;
    } else {                                           // source taller: crop top/bottom
        int h = (int)((long long)sw * dh / dw);
        s.top = (sh - h) / 2; s.bottom = s.top + h;
    }
    dst->Blt(NULL, src, &s);
}
