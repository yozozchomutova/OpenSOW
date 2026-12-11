// Surface.cpp – NOT original. 16-bit RGB565 system-memory surfaces (replace DirectDraw).
#include "SowCommon.h"                     // includes Surface.h
#include "Renderer.h"
#include <string.h>

SowSurface* SowSurface::Create(int w, int h, const char* name)
{
    if (w <= 0 || h <= 0) return nullptr;
    const int pitch = (w * 2 + 3) & ~3;                // rows DWORD aligned (as the DIBs were)
    WORD* bits = (WORD*)calloc((size_t)pitch, (size_t)h);
    if (!bits) {
        SowLog("Cannot create %s surface (%dx%d)", name ? name : "an offscreen", w, h);
        return nullptr;
    }
    SowSurface* s = new SowSurface;
    s->m_w = w; s->m_h = h;
    s->m_pitch = pitch;
    s->m_bits = bits;
    return s;
}

SowSurface::~SowSurface()
{
    free(m_bits);
    Gfx::ForgetSurface(this);
}

bool SowSurface::Lock(SurfaceDesc* sd)
{
    sd->lpSurface = m_bits;
    sd->lPitch = m_pitch;
    sd->dwWidth = m_w;
    sd->dwHeight = m_h;
    return true;
}

static bool ClipRect(RECT& r, int w, int h)
{
    if (r.left < 0) r.left = 0;
    if (r.top < 0) r.top = 0;
    if (r.right > w) r.right = w;
    if (r.bottom > h) r.bottom = h;
    return r.left < r.right && r.top < r.bottom;
}

void SowSurface::Fill(const RECT* rc, WORD color)
{
    RECT r = rc ? *rc : RECT{ 0, 0, m_w, m_h };
    if (!ClipRect(r, m_w, m_h)) return;
    const DWORD pair = color | ((DWORD)color << 16);
    for (int y = r.top; y < r.bottom; ++y) {
        WORD* p = (WORD*)((BYTE*)m_bits + (size_t)y * m_pitch) + r.left;
        int n = r.right - r.left;
        if (((uintptr_t)p & 2) && n) { *p++ = color; --n; }
        DWORD* d = (DWORD*)p;
        for (int i = 0; i < n / 2; ++i) d[i] = pair;
        if (n & 1) p[n - 1] = color;
    }
}

HRESULT SowSurface::BltFast(int x, int y, const SowSurface* src, const RECT* srcRc)
{
    if (!src) return E_INVALIDARG;
    RECT s = srcRc ? *srcRc : RECT{ 0, 0, src->m_w, src->m_h };
    if (!ClipRect(s, src->m_w, src->m_h)) return S_OK;
    // clip the destination, shifting the source along
    if (x < 0) { s.left -= x; x = 0; }
    if (y < 0) { s.top -= y; y = 0; }
    if (x + (s.right - s.left) > m_w) s.right = s.left + (m_w - x);
    if (y + (s.bottom - s.top) > m_h) s.bottom = s.top + (m_h - y);
    if (s.left >= s.right || s.top >= s.bottom) return S_OK;
    const size_t bytes = (size_t)(s.right - s.left) * 2;
    for (int row = 0; row < s.bottom - s.top; ++row) {
        const BYTE* sp = (const BYTE*)src->m_bits + (size_t)(s.top + row) * src->m_pitch + s.left * 2;
        BYTE* dp = (BYTE*)m_bits + (size_t)(y + row) * m_pitch + x * 2;
        memmove(dp, sp, bytes);
    }
    return S_OK;
}

HRESULT SowSurface::Blt(const RECT* dstRc, const SowSurface* src, const RECT* srcRc)
{
    if (!src) return E_INVALIDARG;
    RECT d = dstRc ? *dstRc : RECT{ 0, 0, m_w, m_h };
    RECT s = srcRc ? *srcRc : RECT{ 0, 0, src->m_w, src->m_h };
    const int dw = d.right - d.left, dh = d.bottom - d.top;
    const int sw = s.right - s.left, sh = s.bottom - s.top;
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return E_INVALIDARG;
    if (dw == sw && dh == sh) return BltFast(d.left, d.top, src, &s);

    // scaled: nearest neighbour, 16.16 fixed point, destination clipped
    RECT c = d;
    if (!ClipRect(c, m_w, m_h)) return S_OK;
    const long long stepX = ((long long)sw << 16) / dw, stepY = ((long long)sh << 16) / dh;
    for (int y = c.top; y < c.bottom; ++y) {
        int sy = s.top + (int)(((y - d.top) * stepY) >> 16);
        if (sy < 0 || sy >= src->m_h) continue;
        const WORD* sp = (const WORD*)((const BYTE*)src->m_bits + (size_t)sy * src->m_pitch);
        WORD* dp = (WORD*)((BYTE*)m_bits + (size_t)y * m_pitch);
        long long fx = (c.left - d.left) * stepX;
        for (int x = c.left; x < c.right; ++x, fx += stepX) {
            int sx = s.left + (int)(fx >> 16);
            if (sx >= 0 && sx < src->m_w) dp[x] = sp[sx];
        }
    }
    return S_OK;
}

void SowSurface::Line(int x0, int y0, int x1, int y1, WORD color, int width)
{
    // Bresenham; thick lines repeat the pixel to the right / below
    const int dx = abs(x1 - x0), dy = -abs(y1 - y0);
    const int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    const bool steep = -dy > dx;
    for (int err = dx + dy;;) {
        for (int k = 0; k < max(1, width); ++k) {
            const int px = x0 + (steep ? k : 0), py = y0 + (steep ? 0 : k);
            if (px >= 0 && py >= 0 && px < m_w && py < m_h)
                ((WORD*)((BYTE*)m_bits + (size_t)py * m_pitch))[px] = color;
        }
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void SowSurface::Frame(const RECT& r, WORD color)
{
    if (r.right <= r.left || r.bottom <= r.top) return;
    const RECT edges[4] = { { r.left, r.top, r.right, r.top + 1 }, { r.left, r.bottom - 1, r.right, r.bottom },
                            { r.left, r.top, r.left + 1, r.bottom }, { r.right - 1, r.top, r.right, r.bottom } };
    for (const RECT& e : edges) Fill(&e, color);
}
