// SpritePack.cpp – the sprite package and its loaders, see SpritePack.h
// Open Close Find Read
// Size PackFileExists
// LoadPs6 LoadingProgress
#include "SpritePack.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "OpenData.h"
#include "Datasets.h"
#include "LoadingScreen.h"
#include <map>

CSpritePackage g_SpritePack;
std::vector<BYTE*> g_spriteBlocks;
bool  g_loadingBar  = false;
DWORD g_loadedBytes = 0;

struct LoadedSet { SowFrame* frames; int count; };
static std::map<std::string, LoadedSet> s_sets;        // by lower case name, no .ps6
static std::map<std::pair<SowFrame, SowFrame>, std::vector<SowFrame>> s_inbetweens;
static std::map<SowFrame, int> s_inbetweenPlayer;       // muzzle flames of one player only

CSpritePackage::CSpritePackage() : m_file(NULL), m_version(0) {}

// ===========================================================================
// Open("data/sprites.inf")
// ===========================================================================
bool CSpritePackage::Open(const std::string& base)
{
    // NOT original: the package (data\sprites.info + .data) is not used; entries come from <dataset>\Sprites
    (void)base;
    const std::string dir = Datasets_StockDir() + "Sprites";
    if (!FileExists(dir))
        return FatalError("Can't find the sprites: " + dir);
    SowLog("Sprites: %s", dir.c_str());
    return true;
}

// ===========================================================================
// Close
// ===========================================================================
void CSpritePackage::Close()
{
    if (m_file) { fclose(m_file); m_file = NULL; }
    m_names.clear(); m_offsets.clear(); m_sizes.clear();
}

// ===========================================================================
// Find – the stored name must match the start of `name`
// ===========================================================================
int CSpritePackage::Find(const std::string& name) const
{
    int i = 0;
    for (; i < Count(); ++i) {
        const std::string& s = m_names[i];
        if ((int)s.size() <= (int)name.size() && strncmp(s.c_str(), name.c_str(), (int)s.size()) == 0)
            break;
    }
    return i;
}

// ===========================================================================
// Read
// ===========================================================================
BYTE* CSpritePackage::Read(std::string name)
{
    SowStrLower(&name[0]);
    int i = Find(name);
    if (i >= Count()) {
        FatalError("Asked file '" + name + "' is not found in a package.");
        return NULL;
    }
    DWORD size = m_sizes[i];
    BYTE* p = (BYTE*)malloc(size);
    if (!p) { FatalError("Not enought memory to run the game!"); return NULL; }
    fseek(m_file, m_offsets[i], SEEK_SET);
    fread(p, 1, size, m_file);
    return p;
}

// ===========================================================================
// Size
// ===========================================================================
DWORD CSpritePackage::Size(std::string name) const
{
    SowStrLower(&name[0]);
    int i = Find(name);
    return i < Count() ? m_sizes[i] : 0;
}

bool PackFileExists(const std::string& name)
{
    // NOT original: looks in the OpenSOWData export instead of the package
    std::string n = name;
    SowStrLower(&n[0]);
    std::string ext = n.substr((int)n.rfind('.') + 1);
    std::string dir = n;
    std::replace(dir.begin(), dir.end(), '.', '_');
    if (ext == "ps6" || ext == "msk" || ext == "sha")
        return FileExists(Datasets_Resolve("Sprites/" + dir + "/frames.txt"));
    return false;
}

// NOT original: a package entry from OpenSOWData (frames rebuilt from PNG, or raw
// unit data). malloc'ed; NULL (with an error box) when missing.
BYTE* ReadSpriteEntry(const std::string& name, DWORD* outSize)
{
    if (BYTE* p = ReadOpenSprite(name, outSize)) return p;
    *outSize = 0;
    FatalError("Asked file '" + name + "' is not found in " + OpenDataDir());
    return NULL;
}

// ===========================================================================
// LoadingProgress(path, size): the bar grows with g_loadedBytes (LoadingScreen.cpp)
// ===========================================================================
void LoadingProgress(std::string path, DWORD size)
{
    if (!g_loadingBar) return;
    if (size == 0) {                                   // file size
        FILE* f = SowFopen(path, "rb");
        if (f) { fseek(f, 0, SEEK_END); size = (DWORD)ftell(f); fclose(f); }
    }
    g_loadedBytes += size;
    LoadingSetDetail(path.c_str());                            // NOT original: show the exact file
}

// ===========================================================================
// LoadPs6(name, frames, maxFrames)
// ===========================================================================
bool LoadPs6(std::string name, SowFrame* frames, int maxFrames)
{
    int len = (int)name.size();
    bool hasExt = false;
    for (int i = 1; i <= 4 && i <= len; ++i)
        if (name[len - i] == '.') hasExt = true;
    bool to555 = false;
    if (!hasExt) {
        name += ".ps6";
        to555 = (g_pixelFormat == 1);
    }
    DWORD total = 0;
    BYTE* data = ReadSpriteEntry(name, &total);        // (OpenSOWData first)
    if (!data) return false;
    g_spriteBlocks.push_back(data);                    // .Add

    int n = 0;
    DWORD pos = 0;
    for (;;) {
        if (pos + 4 > total) break;
        DWORD frameSize = *(const DWORD*)(data + pos);
        pos += 4;
        if (frameSize == 0) break;
        if (n >= maxFrames) {
            FatalError("file '" + name + "' is corupted!!! (Overloaded)");
            return false;
        }
        frames[n++] = data + pos;
        pos += frameSize;
    }
    if (to555)
        for (int i = 0; i < n; ++i) ConvertFrameTo555((BYTE*)frames[i]);

    if (!hasExt) {
        std::string set = name.substr(0, name.size() - 4);
        SowStrLower(&set[0]);
        s_sets[set] = { frames, n };
    }
    LoadingProgress("data/sprites/" + name, total);
    return true;
}

int LoadInbetweens(const std::string& set, int first, int count, const std::string& dir, int step, int player)
{
    const auto it = s_sets.find(set);
    if (it == s_sets.end() || first < 0 || count < 2 || step < 1 || first + count > it->second.count) return 0;
    const SowFrame* frames = it->second.frames;
    int loaded = 0;
    for (int i = 0; i < count; ++i) {
        std::vector<SowFrame> between;
        for (;;) {
            const std::string path = dir + StrFormat("%03d_%d.png", first + i, (int)between.size() + 1);
            if (!SowIsFile(path)) break;
            BYTE* f = ReadPngFrame(path);
            if (!f) { SowLog("In-between frame not readable: %s", path.c_str()); break; }
            if (g_pixelFormat == 1) ConvertFrameTo555(f);
            g_spriteBlocks.push_back(f);
            between.push_back(f);
        }
        if (between.empty()) continue;
        loaded += (int)between.size();
        SowFrame next = step == 1 ? frames[first + (i + 1) % count] : i + step < count ? frames[first + i + step] : NULL;
        if (player >= 0) s_inbetweenPlayer[frames[first + i]] = player;
        s_inbetweens[{ frames[first + i], next }] = std::move(between);
    }
    return loaded;
}

// pos 0 = from, 1 .. n = in-betweens, n + 1 = to; shift 0 starts at from, 1 at the first in-between
static SowFrame StepFrame(SowFrame from, SowFrame to, int tick, int ticks, int shift)
{
    SowFrame const end = shift ? to : from;
    if (s_inbetweens.empty() || ticks <= 0 || tick < 0 || tick >= ticks) return end;
    auto it = s_inbetweens.find({ from, to });
    const bool back = it == s_inbetweens.end();        // turning the other way
    if (back) it = s_inbetweens.find({ to, from });
    if (it == s_inbetweens.end()) return end;
    const std::vector<SowFrame>& between = it->second;
    const int n = (int)between.size(), pos = tick * (n + 1) / ticks + shift;
    if (pos == 0) return from;
    if (pos > n) return to;
    return between[back ? n - pos : pos - 1];
}

bool InbetweensFor(SowFrame from, int player)
{
    const auto it = s_inbetweenPlayer.find(from);
    return it == s_inbetweenPlayer.end() || it->second == player;
}
SowFrame FrameBefore(SowFrame from, SowFrame to, int tick, int ticks) { return StepFrame(from, to, tick, ticks, 0); }
SowFrame FrameAfter(SowFrame from, SowFrame to, int tick, int ticks)  { return StepFrame(from, to, tick, ticks, 1); }
