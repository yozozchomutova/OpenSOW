// MapObjects.h - objects grown from masks painted in the level editor (trees)
#pragma once
#include "MapMask.h"
#include "Platform.h"
#include <vector>

namespace Gfx { struct Texture; struct Shader; }

struct MapTree
{
    int x, y;                                         // foot of the trunk, map pixels
    int kind;                                         // see TreeRect
};

static const int kMinTreeSpacing = 16, kMaxTreeSpacing = 256;

// Tree sets, each grown from its own mask. To add one: kTreeSets and kTrees in MapObjects.cpp
static const int kTreeSetCount = 4;                   // grass, mud, desert, arctic
struct TreeSet
{
    const char* object;                               // name in level files
    const char* title;                                // in the level editor
    COLORREF color;                                   // of the mask in the level editor
    int firstKind, kinds;                             // its pictures, see TreeRect
};
extern const TreeSet kTreeSets[kTreeSetCount];

// Trees of one set, painted in the level editor
struct TreeLayer
{
    MapMask mask;                                     // black = none .. white = dense
    int spacing = 40;                                 // map pixels between trees
    int seed = 1;
};

// Trees of all sets (layers[kTreeSetCount]), sorted back to front. Same layers = same trees.
// White = a tree in every spacing x spacing cell, darker = fewer, in noisy clumps.
std::vector<MapTree> GrowTrees(const TreeLayer* layers);

// All tree pictures in one texture, so every tree fits in one GPU draw; TreeRect = the part of a kind,
// bottom middle = foot. A dataset can replace a picture with MapObjects/<name in kTrees>.png
Gfx::Texture* TreeTexture();
RECT TreeRect(int kind);
bool TreeSolid(int kind, int x, int y);              // pixel of TreeRect(kind) is visible, x/y from its top-left

// ---- trees of the running mission (GPU renderer only) ----
void SetGameTrees(std::vector<MapTree> trees);
const std::vector<MapTree>& GameTrees();
void SetTreeShader(Gfx::Shader* s);                   // for trees and their shadows, null = built-in
// Each frame: shadows of the visible trees, then the trees themselves from back to front:
// every call draws the ones with their foot above footY that are not drawn yet
void DrawTreeShadows();
void DrawTreesBehind(int footY);
int  NextTreeY();                                     // foot of the next one to draw, INT_MAX = none left
