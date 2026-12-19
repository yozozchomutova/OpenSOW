// OpenData.cpp – see OpenData.h
#include "OpenData.h"
#include "SowGlobals.h"
#include "Datasets.h"
#include "stb/stb_image.h"
#include <vector>
#include <algorithm>

std::string OpenDataDir()
{
    return g_strCDRoot;
}

static bool Exists(const std::string& p) { return SowIsFile(p); }

static bool StartsWithNoCase(const std::string& s, const char* prefix)
{
    size_t n = strlen(prefix);
    return (size_t)(int)s.size() >= n && _strnicmp(s.c_str(), prefix, n) == 0;
}

static std::string FileStem(const std::string& name)  // "x\y\Name.ext" -> "Name"
{
    std::string s = name;
    int sl = (int)s.find_last_of("\\/");
    if (sl >= 0) s = s.substr(sl + 1);
    int d = (int)s.rfind('.');
    return d >= 0 ? s.substr(0, d) : s;
}

static std::string LowerExt(const std::string& name)
{
    int d = (int)name.rfind('.');
    std::string e = d >= 0 ? name.substr(d + 1) : std::string("");
    SowStrLower(&e[0]);
    return e;
}

// Pictures that have a newer variant: the variant is used when present.
static const struct { const char* asked; const char* preferred; } kPicturePrefs[] = {
    { "Briefing",          "Briefing2" },
    { "Load",              "Load2" },
    { "NetworkBackground", "NetworkBackground2" },
    { "Options",           "OptionsBackground" },
    { "Statistic",         "Statistic2" },
};

std::string ResolveDataPath(const std::string& pathIn)
{
    const std::string od = OpenDataDir();
    std::string rel = pathIn;
    std::replace(rel.begin(), rel.end(), '\\', '/');     // old / modded paths
    if (!od.empty() && StartsWithNoCase(rel, od.c_str())) return pathIn;   // already resolved
    if ((int)rel.find(':') >= 0 || StartsWithNoCase(rel, "/")) return pathIn;   // absolute
    if (!StartsWithNoCase(rel, "data/")) return Datasets_Resolve(rel);
    rel = rel.substr(5);

    const std::string ext = LowerExt(rel);
    const std::string stem = FileStem(rel);

    if (StartsWithNoCase(rel, "levels/")) {
        std::string up = stem; SowStrUpper(&up[0]);
        bool mission = (int)stem.size() == 3 && (stem[0] == 'm' || stem[0] == 'M') &&
                       isdigit((BYTE)stem[1]) && isdigit((BYTE)stem[2]);
        if (mission) {
            // .srfa (the half-size low-detail picture) has no export: the full picture is used
            if (ext == "srf" || ext == "srfa") return Datasets_Resolve("CampaignLevels/" + up + ".jpg");
            if (ext == "sgv")                  return Datasets_Resolve("CampaignLevels/" + up + ".mpg");
            return Datasets_Resolve("CampaignLevels/" + up + "." + ext);
        }
        if (ext == "sgv") return Datasets_Resolve("Videos/" + stem + ".mpg");
        return Datasets_Resolve("CampaignLevels/" + rel.substr(7));
    }

    if (StartsWithNoCase(rel, "pictures/")) {
        for (const auto& p : kPicturePrefs) {
            if (_stricmp(stem.c_str(), p.asked)) continue;
            const std::string pref = Datasets_Resolve(std::string("Pictures/") + p.preferred + ".jpg");
            if (Exists(pref)) return pref;
        }
        return Datasets_Resolve("Pictures/" + stem + ".jpg");
    }

    if (StartsWithNoCase(rel, "sounds/")) return Datasets_Resolve("Sounds/" + rel.substr(7));

    return Datasets_Resolve(rel);                      // e.g. data\generic.file -> generic.file
}

bool IsOpenJpeg(const std::string& path)
{
    return LowerExt(path) == "jpg";
}

// ---------------------------------------------------------------------------
//  Frame folders: frames.txt ("# v2" header) + NNN.png / NNN.raw
//  A frame is rebuilt into the RLE format of Sprites.h from the PNG's alpha:
//  .ps6/.tsp opaque pixels -> copy runs with RGB565 data; .msk/.sha any covered
//  pixel -> copy runs without data.
// ---------------------------------------------------------------------------
// PNG -> 32-bit BGRA (alpha in the top byte)
static bool DecodePng(const std::string& path, std::vector<DWORD>& px, int& w, int& h)
{
    std::vector<BYTE> data;
    if (!ReadFileBytes(path, data) || data.empty()) return false;
    int n = 0;
    BYTE* rgba = stbi_load_from_memory(data.data(), (int)data.size(), &w, &h, &n, 4);
    if (!rgba) return false;
    px.resize((size_t)w * h);
    const BYTE* p = rgba;
    for (size_t i = 0; i < px.size(); ++i, p += 4)
        px[i] = ((DWORD)p[3] << 24) | ((DWORD)p[0] << 16) | ((DWORD)p[1] << 8) | p[2];
    stbi_image_free(rgba);
    return true;
}

static void PushWord(std::vector<BYTE>& b, WORD v) { b.push_back((BYTE)v); b.push_back((BYTE)(v >> 8)); }

// header: the 8 shorts of SowFrameHeader as stored in frames.txt
static bool BuildFrame(const short hdr[8], const std::vector<DWORD>& px, int pw, int ph,
                       bool pixels, std::vector<BYTE>& out)
{
    const int rows = (WORD)hdr[1];
    out.clear();
    for (int i = 0; i < 8; ++i) PushWord(out, (WORD)hdr[i]);
    const size_t tableAt = out.size();
    out.resize(out.size() + (size_t)rows * 4, 0);
    for (int y = 0; y < rows; ++y) {
        DWORD wordOfs = (DWORD)(out.size() / 2);
        memcpy(&out[tableAt + y * 4], &wordOfs, 4);
        // runs of covered / uncovered pixels, trailing uncovered run dropped
        std::vector<std::pair<int, int>> runs;      // (type, length)
        if (y < ph) {
            const DWORD* row = &px[(size_t)y * pw];
            for (int x = 0; x < pw; ) {
                BYTE a = (BYTE)(row[x] >> 24);
                int type = pixels ? (a >= 128) : (a != 0);
                int s = x;
                while (x < pw) {
                    BYTE b = (BYTE)(row[x] >> 24);
                    if ((pixels ? (b >= 128) : (b != 0)) != (type != 0)) break;
                    ++x;
                }
                runs.push_back({ type, x - s });
            }
            if (!runs.empty() && runs.back().first == 0) runs.pop_back();
        }
        size_t countAt = out.size();
        PushWord(out, (WORD)runs.size());
        PushWord(out, (WORD)(runs.empty() ? 0 : runs[0].first));
        int x = 0;
        for (auto& r : runs) {
            PushWord(out, (WORD)r.second);
            if (r.first == 1 && pixels) {
                const DWORD* row = &px[(size_t)y * pw];
                for (int i = 0; i < r.second; ++i) {
                    DWORD c = row[x + i];
                    BYTE R = (BYTE)(c >> 16), G = (BYTE)(c >> 8), B = (BYTE)c;
                    PushWord(out, (WORD)(((R >> 3) << 11) | ((G >> 2) << 5) | (B >> 3)));
                }
            }
            x += r.second;
        }
        (void)countAt;
    }
    return true;
}

// Rebuilds a whole block (repeat { u32 size; frame } then u32 0) from a frame folder.
static BYTE* LoadFrameFolder(const std::string& root, const std::string& rel, bool pixels, DWORD* outSize)
{
    const std::string dir = root + "/" + rel;
    FILE* f = SowFopen(Datasets_Resolve(dir + "/frames.txt"), "rb");
    if (!f) return NULL;
    std::vector<BYTE> block;
    std::vector<BYTE> frame;
    std::vector<DWORD> px;
    char line[512];
    bool v2 = false, ok = true;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#') { if (strstr(line, "v2")) v2 = true; continue; }
        if (!v2) { ok = false; break; }            // old export: must be rebuilt
        int idx; char kind[8] = ""; int h[8];
        if (sscanf(line, "%d %7s %d %d %d %d %d %d %d %d", &idx, kind,
                   &h[0], &h[1], &h[2], &h[3], &h[4], &h[5], &h[6], &h[7]) < 2) continue;
        std::string base; base = StrFormat("%s/%03d", rel.c_str(), idx);
        frame.clear();
        if (!strcmp(kind, "raw")) {
            FILE* r = SowFopen(Datasets_Resolve(root + "/" + base + ".raw"), "rb");
            if (!r) { ok = false; break; }
            fseek(r, 0, SEEK_END); long n = ftell(r); fseek(r, 0, SEEK_SET);
            frame.resize(n > 0 ? n : 0);
            if (n > 0) fread(frame.data(), 1, n, r);
            fclose(r);
        } else {
            short hdr[8];
            for (int i = 0; i < 8; ++i) hdr[i] = (short)h[i];
            int pw = 0, ph = 0;
            if (!DecodePng(Datasets_Resolve(root + "/" + base + ".png"), px, pw, ph)) { ok = false; break; }
            BuildFrame(hdr, px, pw, ph, pixels, frame);
        }
        DWORD fs = (DWORD)frame.size();
        block.insert(block.end(), (BYTE*)&fs, (BYTE*)&fs + 4);
        block.insert(block.end(), frame.begin(), frame.end());
    }
    fclose(f);
    if (!ok || !v2) {
        SowLog("OpenData: %s not usable (rebuild assets)", dir.c_str());
        return NULL;
    }
    DWORD zero = 0;
    block.insert(block.end(), (BYTE*)&zero, (BYTE*)&zero + 4);
    BYTE* p = (BYTE*)malloc(block.size());
    if (!p) return NULL;
    memcpy(p, block.data(), block.size());
    *outSize = (DWORD)block.size();
    return p;
}

BYTE* ReadOpenSprite(std::string name, DWORD* outSize)
{
    SowStrLower(&name[0]);
    const std::string ext = LowerExt(name);
    if (ext != "ps6" && ext != "msk" && ext != "sha") return NULL;
    std::string dir = name;
    std::replace(dir.begin(), dir.end(), '.', '_');
    return LoadFrameFolder("Sprites", dir, ext == "ps6", outSize);
}

BYTE* ReadPngFrame(const std::string& path)
{
    std::vector<DWORD> px;
    std::vector<BYTE> frame;
    int w = 0, h = 0;
    if (!DecodePng(path, px, w, h) || w > 4096 || h > 4096) return NULL;
    int x0 = w, y0 = h, x1 = 0, y1 = 0;                // without the empty border
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (px[(size_t)y * w + x] >> 31) {
                x0 = (std::min)(x0, x);  x1 = (std::max)(x1, x + 1);
                y0 = (std::min)(y0, y);  y1 = y + 1;
            }
    if (x1 <= x0) { x0 = y0 = 0; x1 = y1 = 1; }
    const int cw = x1 - x0, ch = y1 - y0;
    std::vector<DWORD> cut((size_t)cw * ch);
    for (int y = 0; y < ch; ++y)
        std::copy_n(&px[(size_t)(y0 + y) * w + x0], cw, &cut[(size_t)y * cw]);
    const short hdr[8] = { (short)cw, (short)ch, (short)(w / 2 - x0), (short)(h / 2 - y0),
                           (short)w, (short)h, (short)(w / 2), (short)(h / 2) };
    BuildFrame(hdr, cut, cw, ch, true, frame);
    BYTE* p = (BYTE*)malloc(frame.size());
    if (p) memcpy(p, frame.data(), frame.size());
    return p;
}

BYTE* ReadOpenTsp(std::string name, DWORD* outSize)
{
    if (!StartsWithNoCase(name, "sprites2/")) return NULL;
    std::string rel = name.substr(9);
    if (LowerExt(rel) != "tsp") return NULL;
    rel = rel.substr(0, (int)rel.size() - 4);
    return LoadFrameFolder("ExtraSprites", rel, true, outSize);
}
