// MapMask.cpp - see MapMask.h
#include "SowCommon.h"
#include "MapMask.h"
#include "stb/stb_image.h"
#include "stb/stb_image_write.h"
#include <algorithm>
#include <cmath>

void MapMask::Changed()
{
    static unsigned s_next = 0;
    m_stamp = ++s_next;
    m_jpg.clear();
}

bool MapMask::Blank() const
{
    return std::all_of(m_px.begin(), m_px.end(), [](uint8_t v) { return v == 0; });
}

int MapMask::At(int mapX, int mapY) const
{
    if (mapX < 0 || mapY < 0) return 0;
    const int x = mapX / kScale, y = mapY / kScale;
    return x < m_w && y < m_h ? m_px[(size_t)y * m_w + x] : 0;
}

void MapMask::Fit(int mapW, int mapH)
{
    const int w = (mapW + kScale - 1) / kScale, h = (mapH + kScale - 1) / kScale;
    if (w == m_w && h == m_h) return;
    std::vector<uint8_t> px((size_t)w * h, 0);
    for (int y = 0; y < min(h, m_h); ++y)
        std::copy_n(&m_px[(size_t)y * m_w], min(w, m_w), &px[(size_t)y * w]);
    m_px = std::move(px);
    m_w = w;
    m_h = h;
    Changed();
}

void MapMask::Fill(uint8_t value)
{
    std::fill(m_px.begin(), m_px.end(), value);
    Changed();
}

void MapMask::SoftenEdges(int width)
{
    if (m_px.empty()) return;
    // distance to the nearest pixel on the other side of the outline, two sweeps
    const float kFar = 1e9f, kDiag = 1.41421356f;
    std::vector<float> dist(m_px.size(), kFar);
    auto relax = [&](int x, int y, int dx, int dy, float step) {
        const int nx = x + dx, ny = y + dy;
        if (nx < 0 || ny < 0 || nx >= m_w || ny >= m_h) return;
        const size_t i = (size_t)y * m_w + x, n = (size_t)ny * m_w + nx;
        dist[i] = min(dist[i], ((m_px[i] >= 128) != (m_px[n] >= 128) ? 0.f : dist[n]) + step);
    };
    for (int y = 0; y < m_h; ++y)
        for (int x = 0; x < m_w; ++x) {
            relax(x, y, -1, 0, 1); relax(x, y, 0, -1, 1); relax(x, y, -1, -1, kDiag); relax(x, y, 1, -1, kDiag);
        }
    for (int y = m_h - 1; y >= 0; --y)
        for (int x = m_w - 1; x >= 0; --x) {
            relax(x, y, 1, 0, 1); relax(x, y, 0, 1, 1); relax(x, y, 1, 1, kDiag); relax(x, y, -1, 1, kDiag);
        }
    const float w = max(1.f, (float)width / kScale);
    for (size_t i = 0; i < m_px.size(); ++i) {
        const float d = (dist[i] - 0.5f) / w;
        m_px[i] = (uint8_t)(255 * max(0.f, min(1.f, m_px[i] >= 128 ? 0.5f + d : 0.5f - d)) + 0.5f);
    }
    Changed();
}

void MapMask::Paint(float x0, float y0, float x1, float y1, float radius, float soft, float value, bool erase)
{
    const float s = 1.f / kScale;
    x0 *= s; y0 *= s; x1 *= s; y1 *= s;
    const float r = max(radius * s, 0.75f), inner = r * (1.f - soft);
    const float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    const int left = max(0, (int)(min(x0, x1) - r)), right = min(m_w - 1, (int)(max(x0, x1) + r));
    const int top = max(0, (int)(min(y0, y1) - r)), bottom = min(m_h - 1, (int)(max(y0, y1) + r));
    for (int y = top; y <= bottom; ++y)
        for (int x = left; x <= right; ++x) {
            // distance from the pixel centre to the line
            const float px = x + 0.5f - x0, py = y + 0.5f - y0;
            const float t = len2 > 0 ? max(0.f, min(1.f, (px * dx + py * dy) / len2)) : 0.f;
            const float d = std::hypot(px - dx * t, py - dy * t);
            if (d > r) continue;
            float f = d <= inner ? 1.f : (r - d) / (r - inner);
            f = f * f * (3 - 2 * f);
            uint8_t& p = m_px[(size_t)y * m_w + x];
            // max / min: holding the button doesn't harden the soft edge
            if (erase) p = min(p, (uint8_t)(255 * (1 - f) + 0.5f));
            else       p = max(p, (uint8_t)(255 * value * f + 0.5f));
        }
    Changed();
}

bool MapMask::LoadJpg(const void* data, int size)
{
    int w = 0, h = 0, n = 0;
    BYTE* px = data && size > 0 ? stbi_load_from_memory((const BYTE*)data, size, &w, &h, &n, 1) : NULL;
    m_w = px ? w : 0;
    m_h = px ? h : 0;
    m_px.assign(px, px ? px + (size_t)w * h : px);
    stbi_image_free(px);
    for (uint8_t& v : m_px) v = v <= 4 ? 0 : v >= 251 ? 255 : v;   // JPEG noise
    Changed();
    if (!m_px.empty()) m_jpg.assign((const uint8_t*)data, (const uint8_t*)data + size);
    return !m_px.empty();
}

const std::vector<uint8_t>& MapMask::Jpg() const
{
    if (m_jpg.empty() && !m_px.empty())
        stbi_write_jpg_to_func([](void* out, void* bytes, int n) {
            std::vector<uint8_t>& v = *(std::vector<uint8_t>*)out;
            v.insert(v.end(), (uint8_t*)bytes, (uint8_t*)bytes + n);
        }, &m_jpg, m_w, m_h, 1, m_px.data(), 95);
    return m_jpg;
}
