// LevelEditorMask.cpp - mask painting of the level editor (CMaskEditorWindow in LevelEditor.h)
#include "LevelEditor.h"
#include "SowLevel.h"
#include "TextUi.h"
#include <algorithm>
#include <cmath>
#include <iterator>

void CMaskEditorWindow::MaskGui(MapMask& mask, COLORREF color, bool show)
{
    m_show = show;
    m_mask = &mask;
    m_color = color;
    if (g_editorLevel.HasMap()) mask.Fit(g_editorLevel.OverlayW(), g_editorLevel.OverlayH());

    Label("LMB: paint   RMB: erase", UiStyle::Dim);
    IntField("Brush radius px", m_radius, 2, 1024, 8);
    Slider("Strength %", m_strength, 1, 100);
    Slider("Soft edge %", m_soft, 0, 100);
    Toggle("Mask only (black / white)", m_maskOnly);
    Space();
    if (Button("Fill", ContentWidth() / 2 - 2)) mask.Fill((uint8_t)(m_strength * 255 / 100));
    SameLine();
    if (Button("Clear")) mask.Fill(0);
}

void CMaskEditorWindow::OnClose()
{
    Gfx::FreeTexture(m_tex);
    m_mask = nullptr;
    m_painting = false;
}

void CMaskEditorWindow::OnMapInput(const EditorMapView& v)
{
    if (!m_mask) return;
    const float x = v.ToLevelX(g_mouse.x), y = v.ToLevelY(g_mouse.y);
    if (g_mouse.clicked || g_mouse.rclicked) {        // a stroke starts on the map only
        m_painting = true;
        m_lastX = x;
        m_lastY = y;
    }
    if (!m_painting || !(g_mouse.down || g_mouse.rdown)) return;
    m_mask->Paint(m_lastX, m_lastY, x, y, (float)m_radius, m_soft / 100.f, m_strength / 100.f, !g_mouse.down);
    m_lastX = x;
    m_lastY = y;
}

void CMaskEditorWindow::OnMapDraw(const EditorMapView& v)
{
    if (!g_mouse.down && !g_mouse.rdown) m_painting = false;
    if (!m_mask) return;
    const bool show = m_show || m_maskOnly;
    if (show) UpdatePreview();
    const RECT img = { v.ToScreenX(0), v.ToScreenY(0), v.ToScreenX((float)m_mask->Width() * MapMask::kScale),
                       v.ToScreenY((float)m_mask->Height() * MapMask::kScale) };
    if (m_maskOnly) Gfx::Fill(img, Gfx::Rgba(0, 0, 0), Gfx::BLEND_OPAQUE);
    if (show && Gfx::IsValid(m_tex)) Gfx::Draw(m_tex, img, nullptr, m_maskOnly ? Gfx::White : Gfx::Rgb(m_color, 0.65f));

    // brush: outer edge, full strength part
    if (v.MouseInside()) {
        const float r = m_radius * v.zoom;
        for (float k : { 1.f, 1.f - m_soft / 100.f }) {
            if (r * k < 1) continue;
            const int n = 48;
            for (int i = 0; i < n; ++i) {
                const float a = i * 6.2831853f / n, b = (i + 1) * 6.2831853f / n;
                Gfx::Line(g_mouse.x + (int)(std::cos(a) * r * k), g_mouse.y + (int)(std::sin(a) * r * k),
                          g_mouse.x + (int)(std::cos(b) * r * k), g_mouse.y + (int)(std::sin(b) * r * k),
                          Gfx::Rgba(255, 200, 0, k == 1.f ? 255 : 110));
            }
        }
    }
    m_mask = nullptr;                                 // MaskGui sets it again while the page wants it
}

// White texture with the mask as alpha, at most about 1024 px (uploaded on every brush move)
void CMaskEditorWindow::UpdatePreview()
{
    if (m_texStamp == m_mask->Stamp() && Gfx::IsValid(m_tex)) return;
    m_texStamp = m_mask->Stamp();
    Gfx::FreeTexture(m_tex);
    const int step = (max(m_mask->Width(), m_mask->Height()) + 1023) / 1024;
    if (!step) return;
    const int w = max(1, m_mask->Width() / step), h = max(1, m_mask->Height() / step);
    std::vector<DWORD> px((size_t)w * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            px[(size_t)y * w + x] = ((DWORD)m_mask->Pixels()[(size_t)(y * step) * m_mask->Width() + x * step] << 24) | 0xFFFFFF;
    m_tex = Gfx::CreateTextureBGRA(px.data(), w, h);
}

// ---- trees baked into tiles and overlay ----
static bool SameTree(const MapTree& a, const MapTree& b) { return a.x == b.x && a.y == b.y && a.kind == b.kind; }
static bool TreeLess(const MapTree& a, const MapTree& b)
{
    return a.y != b.y ? a.y < b.y : a.x != b.x ? a.x < b.x : a.kind < b.kind;
}

static RECT TreeBounds(const MapTree& t)
{
    const RECT src = TreeRect(t.kind);
    const int w = src.right - src.left, h = src.bottom - src.top;
    return RECT{ t.x - w / 2, t.y - h, t.x - w / 2 + w, t.y };
}

static void BakeTree(EditorLevel& L, const MapTree& t, bool on)
{
    if (uint8_t* tile = L.Tile(t.x / kEditorTilePx, (t.y - 1) / kEditorTilePx))
        *tile = (uint8_t)(on ? (*tile | MAPTILE_GROUND_BLOCKED) : (*tile & ~MAPTILE_GROUND_BLOCKED));
    const RECT r = TreeBounds(t);
    const int W = L.OverlayW(), H = L.OverlayH();
    if ((int)L.overlay.size() != W * H) return;
    for (int y = max(0, (int)r.top); y < min(H, (int)r.bottom); ++y)
        for (int x = max(0, (int)r.left); x < min(W, (int)r.right); ++x)
            if (TreeSolid(t.kind, x - r.left, y - r.top)) L.overlay[(size_t)y * W + x] = on ? 1 : 0;
}

void EditorBakeTrees(const std::vector<MapTree>& trees)
{
    EditorLevel& L = g_editorLevel;
    std::vector<MapTree> oldT = L.bakedTrees, newT = trees;
    std::sort(oldT.begin(), oldT.end(), TreeLess);
    std::sort(newT.begin(), newT.end(), TreeLess);
    std::vector<MapTree> gone, added;
    std::set_difference(oldT.begin(), oldT.end(), newT.begin(), newT.end(), std::back_inserter(gone), TreeLess);
    std::set_difference(newT.begin(), newT.end(), oldT.begin(), oldT.end(), std::back_inserter(added), TreeLess);
    L.bakedTrees = trees;
    if (gone.empty() && added.empty()) return;

    for (const MapTree& t : gone) BakeTree(L, t, false);
    // kept trees touching a cleared one are baked again
    for (const MapTree& t : newT) {
        bool redo = std::binary_search(added.begin(), added.end(), t, TreeLess);
        const RECT a = TreeBounds(t);
        for (size_t i = 0; !redo && i < gone.size(); ++i) {
            const RECT b = TreeBounds(gone[i]);
            const bool sameTile = t.x / kEditorTilePx == gone[i].x / kEditorTilePx &&
                                  (t.y - 1) / kEditorTilePx == (gone[i].y - 1) / kEditorTilePx;
            redo = sameTile || (a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom);
        }
        if (redo) BakeTree(L, t, true);
    }
    ++L.revision;                                     // overlay preview
}
