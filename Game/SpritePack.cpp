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

CSpritePackage g_SpritePack;
std::vector<BYTE*> g_spriteBlocks;
bool  g_loadingBar  = false;
DWORD g_loadedBytes = 0;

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

    LoadingProgress("data/sprites/" + name, total);
    return true;
}
