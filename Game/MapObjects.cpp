// MapObjects.cpp - see MapObjects.h
#include "SowCommon.h"
#include "MapObjects.h"
#include "OpenData.h"
#include "Renderer.h"
#include "Building.h"
#include "LevelMap.h"
#include "SowGlobals.h"
#include "stb/stb_image.h"
#include "Grass_Tree01.inc"                            // from MAP_OBJECTS/, see Tools/embed_file.py
#include "Grass_Tree02.inc"
#include "Grass_Tree03.inc"
#include "Grass_Tree04.inc"
#include "Mud_Tree01.inc"
#include "Mud_Tree02.inc"
#include "Mud_Tree03.inc"
#include "Desert_Cactus1.inc"
#include "Desert_Cactus2.inc"
#include "Desert_Cactus3.inc"
#include "Desert_Cactus4.inc"
#include "Arctic_Tree01.inc"
#include "Arctic_Tree02.inc"
#include "Arctic_Tree03.inc"
#include "Arctic_Tree04.inc"
#include <algorithm>
#include <climits>
#include <cmath>

static const struct { const char* name; const BYTE* png; int size; } kTrees[] = {
    { "Grass_Tree01", kGrassTree01, (int)sizeof kGrassTree01 },
    { "Grass_Tree02", kGrassTree02, (int)sizeof kGrassTree02 },
    { "Grass_Tree03", kGrassTree03, (int)sizeof kGrassTree03 },
    { "Grass_Tree04", kGrassTree04, (int)sizeof kGrassTree04 },
    { "Mud_Tree01", kMudTree01, (int)sizeof kMudTree01 },
    { "Mud_Tree02", kMudTree02, (int)sizeof kMudTree02 },
    { "Mud_Tree03", kMudTree03, (int)sizeof kMudTree03 },
    { "Desert_Cactus1", kDesertCactus1, (int)sizeof kDesertCactus1 },
    { "Desert_Cactus2", kDesertCactus2, (int)sizeof kDesertCactus2 },
    { "Desert_Cactus3", kDesertCactus3, (int)sizeof kDesertCactus3 },
    { "Desert_Cactus4", kDesertCactus4, (int)sizeof kDesertCactus4 },
    { "Arctic_Tree01", kArcticTree01, (int)sizeof kArcticTree01 },
    { "Arctic_Tree02", kArcticTree02, (int)sizeof kArcticTree02 },
    { "Arctic_Tree03", kArcticTree03, (int)sizeof kArcticTree03 },
    { "Arctic_Tree04", kArcticTree04, (int)sizeof kArcticTree04 },
};
static const int kTreeKinds = (int)(sizeof kTrees / sizeof kTrees[0]);

const TreeSet kTreeSets[kTreeSetCount] = {
    { "grassTree",    "Grass trees",  RGB(60, 255, 60), 0, 4 },
    { "mudTree",      "Mud trees",    RGB(255, 160, 60), 4, 3 },
    { "desertCactus", "Desert cacti", RGB(255, 255, 60), 7, 4 },
    { "arcticTree",   "Arctic trees", RGB(60, 200, 255), 11, 4 },
};

// Random 0 <= v < 1 of a cell, the same on every platform
static float Hash(int x, int y, int seed, int salt)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)seed * 2246822519u + (uint32_t)salt * 3266489917u;
    h = (h ^ (h >> 15)) * 2246822519u;
    h = (h ^ (h >> 13)) * 3266489917u;
    h ^= h >> 16;
    return (h >> 8) / 16777216.f;
}

// Smooth noise, one random value per 4 x 4 cells
static float Clumps(int cx, int cy, int seed)
{
    const float x = cx / 4.f, y = cy / 4.f;
    const int ix = (int)x, iy = (int)y;
    const float fx = x - ix, fy = y - iy;
    const float a = Hash(ix, iy, seed, 0) * (1 - fx) + Hash(ix + 1, iy, seed, 0) * fx;
    const float b = Hash(ix, iy + 1, seed, 0) * (1 - fx) + Hash(ix + 1, iy + 1, seed, 0) * fx;
    return a * (1 - fy) + b * fy;
}

static void GrowSet(const TreeSet& set, const TreeLayer& layer, int seed, std::vector<MapTree>& trees)
{
    const MapMask& mask = layer.mask;
    const int spacing = max(kMinTreeSpacing, min(kMaxTreeSpacing, layer.spacing));
    const int mapW = mask.Width() * MapMask::kScale, mapH = mask.Height() * MapMask::kScale;
    for (int cy = 0; cy * spacing < mapH; ++cy)
        for (int cx = 0; cx * spacing < mapW; ++cx) {
            const int x = (int)((cx + Hash(cx, cy, seed, 1)) * spacing);
            const int y = (int)((cy + Hash(cx, cy, seed, 2)) * spacing);
            const float noise = 0.5f * Clumps(cx, cy, seed) + 0.5f * Hash(cx, cy, seed, 3);
            if (noise * 255 < mask.At(x, y)) trees.push_back({ x, y, set.firstKind + (int)(Hash(cx, cy, seed, 4) * set.kinds) });
        }
}

std::vector<MapTree> GrowTrees(const TreeLayer* layers)
{
    std::vector<MapTree> trees;
    for (int s = 0; s < kTreeSetCount; ++s)           // own seed per set, or their trees would overlap
        GrowSet(kTreeSets[s], layers[s], layers[s].seed + s * 10007, trees);
    std::stable_sort(trees.begin(), trees.end(), [](const MapTree& a, const MapTree& b) { return a.y < b.y; });
    return trees;
}

struct TreePic { int w = 0, h = 0; std::vector<DWORD> px; };   // BGRA

static bool DecodeTree(const BYTE* png, int size, TreePic& pic)
{
    int n = 0;
    BYTE* rgba = size > 0 ? stbi_load_from_memory(png, size, &pic.w, &pic.h, &n, 4) : NULL;
    if (!rgba) return false;
    pic.px.resize((size_t)pic.w * pic.h);
    for (size_t i = 0; i < pic.px.size(); ++i) {
        const BYTE* p = rgba + i * 4;
        pic.px[i] = ((DWORD)p[3] << 24) | ((DWORD)p[0] << 16) | ((DWORD)p[1] << 8) | p[2];
    }
    stbi_image_free(rgba);
    return true;
}

// Side by side with an empty pixel around each
struct TreeAtlas { int w = 1, h = 0; std::vector<DWORD> px; RECT rect[kTreeKinds] = {}; };

static const TreeAtlas& Atlas()
{
    static TreeAtlas s_atlas;
    TreeAtlas& a = s_atlas;
    if (a.h) return a;
    TreePic pics[kTreeKinds];
    for (int i = 0; i < kTreeKinds; ++i) {
        std::vector<BYTE> file;
        if (!ReadFileBytes(ResolveDataPath(StrFormat("MapObjects/%s.png", kTrees[i].name)), file) ||
            !DecodeTree(file.data(), (int)file.size(), pics[i]))
            DecodeTree(kTrees[i].png, kTrees[i].size, pics[i]);
        a.rect[i] = RECT{ a.w, 1, a.w + pics[i].w, 1 + pics[i].h };
        a.w += pics[i].w + 1;
        a.h = max(a.h, pics[i].h + 2);
    }
    a.px.assign((size_t)a.w * a.h, 0);
    for (int i = 0; i < kTreeKinds; ++i)
        for (int y = 0; y < pics[i].h; ++y)
            std::copy_n(&pics[i].px[(size_t)y * pics[i].w], pics[i].w, &a.px[(size_t)(y + 1) * a.w + a.rect[i].left]);
    return a;
}

RECT TreeRect(int kind) { return (unsigned)kind < (unsigned)kTreeKinds ? Atlas().rect[kind] : RECT{}; }

bool TreeSolid(int kind, int x, int y)
{
    const RECT r = TreeRect(kind);
    if (x < 0 || y < 0 || x >= r.right - r.left || y >= r.bottom - r.top) return false;
    return (Atlas().px[(size_t)(r.top + y) * Atlas().w + r.left + x] >> 24) >= 128;
}

Gfx::Texture* TreeTexture()
{
    static Gfx::Texture* s_tex;
    if (Gfx::IsValid(s_tex)) return s_tex;
    Gfx::FreeTexture(s_tex);
    const TreeAtlas& a = Atlas();
    return s_tex = Gfx::CreateTextureBGRA(a.px.data(), a.w, a.h);
}

// ---------------------------------------------------------------------------
// Trees of the running mission
// ---------------------------------------------------------------------------

static std::vector<MapTree> s_trees;                  // sorted by y
static Gfx::Shader* s_treeShader;

struct VisibleTree { RECT dst, src; int footY; float random; bool masked; };
static std::vector<VisibleTree> s_visible;
static size_t s_drawn;                                // of s_visible, this frame

void SetGameTrees(std::vector<MapTree> trees)
{
    s_trees = std::move(trees);
    s_visible.clear();
    s_drawn = 0;
}

const std::vector<MapTree>& GameTrees() { return s_trees; }
void SetTreeShader(Gfx::Shader* s) { s_treeShader = s; }

// Buildings at the tree: false = one stands on its foot; masked = the tree is behind one
static bool CheckBuildings(const MapTree& t, int halfW, bool& masked)
{
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            const CBuilding* b = g_buildings[p][i];
            if (!b) continue;
            const int left = b->m_cx * MAP_CELL, right = b->m_cx1 * MAP_CELL;
            const int top = b->m_cy * MAP_CELL, bottom = b->m_cy1 * MAP_CELL;
            if (t.x >= left && t.x < right && t.y >= top && t.y < bottom) return false;
            if (t.y < bottom && t.x + halfW > left && t.x - halfW < right && t.y > top - 5 * MAP_CELL) masked = true;
        }
    return true;
}

// Finds the visible trees of this frame
static void CollectTrees()
{
    const int kMargin = 96;                           // shadows and swaying reach out of the picture
    int maxH = 0;
    for (int k = 0; k < kTreeKinds; ++k) maxH = max(maxH, (int)(TreeRect(k).bottom - TreeRect(k).top));
    s_visible.clear();
    s_drawn = 0;
    auto it = std::lower_bound(s_trees.begin(), s_trees.end(), g_scrollY, [](const MapTree& t, int y) { return t.y < y; });
    for (; it != s_trees.end() && it->y < g_scrollY + g_screenH + maxH; ++it) {
        const RECT src = TreeRect(it->kind);
        const int w = src.right - src.left, h = src.bottom - src.top;
        const int x = it->x - w / 2 - g_scrollX, y = it->y - g_scrollY;
        if (x + w < -kMargin || x > g_screenW + kMargin) continue;
        bool masked = false;
        if (!CheckBuildings(*it, w / 2, masked)) continue;
        s_visible.push_back({ RECT{ x, y - h, x + w, y }, src, it->y, Hash(it->x, it->y, 0, 5), masked });
    }
}

void DrawTreeShadows()
{
    if (s_trees.empty() || !Gfx::Ready()) return;
    CollectTrees();
    Gfx::UseShader(s_treeShader);
    for (const VisibleTree& t : s_visible) {          // flattened and leaning to the right
        const int h = t.dst.bottom - t.dst.top;
        Gfx::DrawInstance(TreeTexture(), RECT{ t.dst.left, t.dst.bottom - h * 6 / 10, t.dst.right, t.dst.bottom }, t.src,
                          Gfx::Rgba(0, 0, 0, 80), h * 0.6f, t.random);
    }
    Gfx::UseShader(nullptr);
}

int NextTreeY() { return s_drawn < s_visible.size() ? s_visible[s_drawn].footY : INT_MAX; }

void DrawTreesBehind(int footY)
{
    if (s_drawn >= s_visible.size() || s_visible[s_drawn].footY >= footY) return;
    Gfx::UseShader(s_treeShader);
    for (; s_drawn < s_visible.size() && s_visible[s_drawn].footY < footY; ++s_drawn) {
        const VisibleTree& t = s_visible[s_drawn];
        Gfx::MaskTest(t.masked ? Gfx::MASK_BUILDING : 0, 0);
        Gfx::DrawInstance(TreeTexture(), t.dst, t.src, Gfx::White, 0.f, t.random);
    }
    Gfx::MaskTest(0, 0);
    Gfx::UseShader(nullptr);
}
