// AssetBuilder.cpp – see AssetBuilder.h
#include "AssetBuilder.h"
#include "SowLevel.h"
#include "Datasets.h"
#include "Sound.h"
#include "stb/stb_image_write.h"
#include <vector>
#include <string>

namespace {

struct Ctx
{
    AssetBuildResult* r;
    const AssetBuildProgress* progress;
    int from = 0, to = 0;                       // percent range of the current step

    void Step(int percent) { from = to; to = percent; }   // next step, ends at `percent`
    void Progress(const std::string& what, size_t done, size_t total)
    {
        if (!*progress) return;
        const double part = total ? min(1.0, (double)done / total) : 0.0;
        (*progress)(what, from + (int)((to - from) * part));
    }
    void Fail(const std::string& what)
    {
        ++r->errors;
        SowLog("BuildAssets: %s", what.c_str());
        if (r->message.empty()) r->message = what;
    }
};

bool MakeDirs(const std::string& dir) { return SowMakeDirs(dir); }

std::string DirOf(const std::string& path)
{
    int s = (int)path.find_last_of("\\/");
    return s >= 0 ? path.substr(0, s) : std::string("");
}

bool ReadAll(const std::string& path, std::vector<BYTE>& out)
{
    FILE* f = SowFopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? n : 0);
    bool ok = n <= 0 || fread(out.data(), 1, n, f) == (size_t)n;
    fclose(f);
    return ok;
}

bool WriteAll(Ctx& c, const std::string& path, const BYTE* p, size_t n)
{
    MakeDirs(DirOf(path));
    FILE* f = SowFopen(path, "wb");
    if (!f) { c.Fail("cannot write " + path); return false; }
    bool ok = n == 0 || fwrite(p, 1, n, f) == n;
    fclose(f);
    if (!ok) { c.Fail("write failed " + path); return false; }
    ++c.r->files;
    return true;
}

void Copy(Ctx& c, const std::string& src, const std::string& dst)
{
    MakeDirs(DirOf(dst));
    if (SowCopyFile(src, dst)) ++c.r->files;
    else c.Fail("cannot copy " + src);
}

std::string ExtOf(const std::string& name)  // lower case, without the dot
{
    int d = (int)name.rfind('.');
    std::string e = d >= 0 ? name.substr(d + 1) : std::string("");
    for (char& ch : e) ch = (char)SDL_tolower((unsigned char)ch);
    return e;
}

std::string StemOf(const std::string& name)
{
    int d = (int)name.rfind('.');
    return d >= 0 ? name.substr(0, d) : name;
}

// Files (not folders) in `dir` matching `pattern`.
std::vector<std::string> ListFiles(const std::string& dir, const char* pattern)
{
    return SowListDir(dir, false, pattern);
}

// Every file below `dir`, as paths relative to it.
void ListTree(const std::string& dir, const std::string& rel, std::vector<std::string>& out)
{
    for (const std::string& d : SowListDir(dir + rel, true)) ListTree(dir, rel + d + "/", out);
    for (const std::string& f : SowListDir(dir + rel, false)) out.push_back(rel + f);
}

} // namespace

// ---------------------------------------------------------------------------
//  .srf -> the JPEG inside (same rules as LoadSrfToSurface in JpegLoader.cpp)
// ---------------------------------------------------------------------------
static const BYTE kSrfScrambled[48] = {
    0x41,0x03,0xCD,0xB7,0x9D,0x1C,0x40,0x1C,0x81,0x41,0x21,0x64,0xB2,0x30,0x3F,0xAF,
    0xD2,0xA8,0xC8,0x18,0x07,0xE0,0xC2,0x35,0x82,0x0F,0x7D,0x73,0x8D,0xB8,0xF6,0x99,
    0xB1,0xD7,0x58,0x34,0xD4,0xC4,0x9B,0x13,0x31,0x54,0x10,0xCC,0x24,0x29,0xE3,0xFD };

// Folder of a music track under Sounds/Music/ (Sound.h)
const char* SowMusicFolder(const std::string& file)
{
    if (!_strnicmp(file.c_str(), "brief", 5)) return "Briefing";
    if (!_strnicmp(file.c_str(), "level", 5)) return "Ingame";
    return "Menu";
}

// Cuts the JPEG out of a .srf file; false on an unknown layout
bool SrfJpeg(const std::vector<BYTE>& b, std::vector<BYTE>& jpg)
{
    size_t size = b.size(), at;
    if (size <= 55) return false;
    if (size > 191 && b[189] == 0xFF && b[190] == 0xD8) at = 189;
    else if (memcmp(b.data(), kSrfScrambled, 48) == 0) at = 53;
    else if (b[0] == 0xFF && b[1] == 0xD8) at = 0;      // already a plain JPEG
    else return false;
    jpg.assign(b.begin() + at, b.end());
    jpg[0] = 0xFF; jpg[1] = 0xD8;
    return true;
}

namespace {

void SrfToJpg(Ctx& c, const std::string& src, const std::string& dst)
{
    std::vector<BYTE> b, jpg;
    if (!ReadAll(src, b)) { c.Fail("cannot read " + src); return; }
    if (!SrfJpeg(b, jpg)) { c.Fail("unknown .srf layout " + src); return; }
    WriteAll(c, dst, jpg.data(), jpg.size());
}

// ---------------------------------------------------------------------------
//  RLE sprite frames (format in Sprites.h) -> 32-bit BGRA -> PNG
//  pixels: true for .ps6/.tsp (RGB565 data follows each copy run),
//          false for .msk/.sha (copy runs are counts only).
// ---------------------------------------------------------------------------
enum FrameKind { FK_PIXELS, FK_MASK, FK_SHADOW };

bool DecodeFrame(const BYTE* f, size_t size, FrameKind kind,
                 std::vector<DWORD>& bgra, int& outW, int& outH)
{
    if (size < 0x10) return false;
    const short* hd = (const short*)f;
    int h = (WORD)hd[1];
    if (h <= 0 || h > 4096 || 0x10 + (size_t)h * 4 > size) return false;
    const WORD* words = (const WORD*)f;
    const size_t nWords = size / 2;

    // pass 1: width = furthest pixel any row reaches (at least the header width)
    int w = hd[0] > 0 ? hd[0] : 0;
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1) {
            if (w <= 0 || w > 4096) return false;
            bgra.assign((size_t)w * h, 0);
        }
        for (int row = 0; row < h; ++row) {
            DWORD ofs = *(const DWORD*)(f + 0x10 + row * 4);
            if ((size_t)ofs + 2 > nWords) return false;
            const WORD* p = words + ofs;
            const WORD* end = words + nWords;
            int runs = p[0], type = p[1];
            p += 2;
            int x = 0;
            for (int r = 0; r < runs; ++r) {
                if (p >= end) return false;
                int n = *p++;
                if (type == 0) { x += n; type = 1; continue; }
                if (type != 1) break;
                if (kind == FK_PIXELS && p + n > end) return false;
                if (pass == 0) {
                    if (x + n > w) w = x + n;
                } else {
                    for (int i = 0; i < n; ++i) {
                        DWORD px;
                        if (kind == FK_PIXELS) {
                            WORD c = p[i];
                            BYTE r5 = (c >> 11) & 0x1F, g6 = (c >> 5) & 0x3F, b5 = c & 0x1F;
                            BYTE R = (BYTE)((r5 << 3) | (r5 >> 2)), G = (BYTE)((g6 << 2) | (g6 >> 4)),
                                 B = (BYTE)((b5 << 3) | (b5 >> 2));
                            px = 0xFF000000u | (R << 16) | (G << 8) | B;
                        } else if (kind == FK_MASK) {
                            px = 0xFFFFFFFFu;               // opaque white
                        } else {
                            px = 0x80000000u;               // half-transparent black
                        }
                        if (x + i < w) bgra[(size_t)row * w + x + i] = px;
                    }
                }
                if (kind == FK_PIXELS) p += n;
                x += n;
                type = 0;
            }
        }
    }
    outW = w; outH = h;
    return true;
}

bool SavePng(Ctx& c, const std::string& path, const std::vector<DWORD>& bgra, int w, int h)
{
    MakeDirs(DirOf(path));
    std::vector<BYTE> rgba(bgra.size() * 4);
    for (size_t i = 0; i < bgra.size(); ++i) {
        const DWORD p = bgra[i];
        rgba[i * 4 + 0] = (BYTE)(p >> 16);
        rgba[i * 4 + 1] = (BYTE)(p >> 8);
        rgba[i * 4 + 2] = (BYTE)p;
        rgba[i * 4 + 3] = (BYTE)(p >> 24);
    }
    if (!stbi_write_png(SowNativePath(path).c_str(), w, h, 4, rgba.data(), w * 4)) {
        c.Fail("PNG encode failed " + path);
        return false;
    }
    ++c.r->files;
    return true;
}

// A block of frames: repeat { u32 size; frame } until size == 0. Writes <dir>\NNN.png + frames.txt.
void ExportFrameBlock(Ctx& c, const BYTE* data, size_t size, FrameKind kind,
                      const std::string& dir, const std::string& srcName)
{
    MakeDirs(dir);
    // v2: per frame "NNN png|raw" + the 8 header shorts as stored in the original frame
    // (w h hotX hotY canvasW canvasH canvasCX canvasCY). "raw" frames (empty or not
    // decodable) are kept byte-for-byte in NNN.raw. The game rebuilds frames from this.
    std::string info = "# v2  frame kind  w h hotX hotY canvasW canvasH canvasCX canvasCY\r\n";
    size_t pos = 0;
    int n = 0, bad = 0;
    std::vector<DWORD> px;
    while (pos + 4 <= size) {
        DWORD fs = *(const DWORD*)(data + pos);
        pos += 4;
        if (fs == 0) break;
        if (pos + fs > size) { ++bad; break; }
        const BYTE* f = data + pos;
        pos += fs;
        int w = 0, h = 0;
        std::string name; name = StrFormat("%03d", n);
        const short* hd = (const short*)f;
        std::string line;
        if (fs >= 0x10 && DecodeFrame(f, fs, kind, px, w, h) &&
            SavePng(c, dir + "/" + name + ".png", px, w, h)) {
            line = StrFormat("%03d png  %d %d %d %d %d %d %d %d\r\n", n, hd[0], hd[1], hd[2], hd[3],
                        hd[4], hd[5], hd[6], hd[7]);
        } else {
            ++bad;                                     // empty frame (h = 0) or unknown layout
            WriteAll(c, dir + "/" + name + ".raw", f, fs);
            line = StrFormat("%03d raw\r\n", n);
        }
        info += line;
        ++n;
    }
    WriteAll(c, dir + "/frames.txt", (const BYTE*)info.c_str(), (int)info.size());
    if (bad) SowLog("BuildAssets: %s: %d of %d frames kept raw (empty)", srcName.c_str(), bad, n);
}

// Sentry turrets have no .sha: their sprite blacked out, moved like the original tank gun shadows
const int TURRET_SHADOW_X = 5, TURRET_SHADOW_Y = -1;

bool IsSentryTurret(const std::string& lowerName)      // units/tur_01_blue.ps6 ...
{
    const size_t at = lowerName.find("tur_0");
    return at != std::string::npos && lowerName.substr(at + 6) == "_blue.ps6";
}

void ExportTurretShadow(Ctx& c, const BYTE* data, size_t size, const std::string& dir)
{
    std::string info = "# v2  frame kind  w h hotX hotY canvasW canvasH canvasCX canvasCY\r\n";
    std::vector<DWORD> px;
    size_t pos = 0;
    for (int n = 0; pos + 4 <= size; ++n) {
        const DWORD fs = *(const DWORD*)(data + pos);
        pos += 4;
        if (fs == 0 || pos + fs > size) break;
        const BYTE* f = data + pos;
        pos += fs;
        int w = 0, h = 0;
        if (!DecodeFrame(f, fs, FK_PIXELS, px, w, h)) { c.Fail("turret shadow: bad frame for " + dir); return; }
        for (DWORD& p : px)
            if (p) p = 0x80000000u;
        if (!SavePng(c, dir + StrFormat("/%03d.png", n), px, w, h)) return;
        const short* hd = (const short*)f;
        info += StrFormat("%03d png  %d %d %d %d %d %d %d %d\r\n", n, hd[0], hd[1], hd[2] - TURRET_SHADOW_X,
                          hd[3] - TURRET_SHADOW_Y, hd[4], hd[5], hd[6], hd[7]);
    }
    WriteAll(c, dir + "/frames.txt", (const BYTE*)info.c_str(), info.size());
}

FrameKind KindForExt(const std::string& ext)
{
    if (ext == "msk") return FK_MASK;
    if (ext == "sha") return FK_SHADOW;
    return FK_PIXELS;
}

// ---------------------------------------------------------------------------
//  Original level files (srcStem + .srf/.map/.edt/.tmi/.til) -> one .sowlvl
// ---------------------------------------------------------------------------
void BuildSowLevel(Ctx& c, const std::string& srcStem, const std::string& dst, const char* name)
{
    OriginalLevelFiles f;
    std::vector<BYTE> srf;
    if (!ReadAll(srcStem + ".srf", srf) || !SrfJpeg(srf, f.srfJpg) ||
        !ReadAll(srcStem + ".map", f.map) || !ReadAll(srcStem + ".edt", f.edt) ||
        !ReadAll(srcStem + ".tmi", f.tmi) || !ReadAll(srcStem + ".til", f.til)) {
        c.Fail("sowlvl: missing level files " + srcStem);
        return;
    }
    BinJson level;
    std::string error;
    std::vector<std::string> warnings;
    if (!ConvertOriginalLevel(f, name, level, error, warnings)) {
        c.Fail(std::string("sowlvl: ") + name + ": " + error.c_str());
        return;
    }
    for (size_t i = 0; i < warnings.size(); ++i)
        SowLog("BuildAssets: %s: %s", name, warnings[i].c_str());
    std::vector<uint8_t> bytes;
    level.Serialize(bytes);
    WriteAll(c, dst, bytes.data(), bytes.size());
}

// ---------------------------------------------------------------------------
//  the steps
// ---------------------------------------------------------------------------
void StepLevels(Ctx& c, const std::string& data, const std::string& out)
{
    std::string src = data + "Levels/";
    std::string dst = out + "CampaignLevels/";
    static const char* exts[] = { "edt", "srf", "map", "tmi", "til", "sgv" };
    for (int m = 0; m <= 22; ++m) {
        c.Progress(StrFormat("Level files: M%02d", m), m, 50);
        for (const char* e : exts) {
            std::string name; name = StrFormat("M%02d.%s", m, e);
            if (!FileExists(src + name)) continue;  // not every mission has every file
            std::string stem; stem = StrFormat("M%02d", m);
            if (!strcmp(e, "srf"))      SrfToJpg(c, src + name, dst + stem + ".jpg");
            else if (!strcmp(e, "sgv")) Copy(c, src + name, dst + stem + ".mpg");
            else                        Copy(c, src + name, dst + name);
        }
    }
    for (int m = 0; m <= 22; ++m) {
        std::string stem; stem = StrFormat("M%02d", m);
        if (!FileExists(src + stem + ".map")) continue;
        c.Progress("Converting level: " + stem, 23 + m, 50);
        BuildSowLevel(c, src + stem, dst + stem + ".sowlvl", stem.c_str());
    }
    static const char* vids[] = { "mA", "mB", "mI", "mO" };
    for (const char* v : vids) {
        std::string name = std::string(v) + ".sgv";
        c.Progress("Video: " + name, 46 + (&v - vids), 50);
        if (!FileExists(src + name)) { c.Fail("missing " + src + name); continue; }
        Copy(c, src + name, out + "Videos/" + v + ".mpg");
    }
}

// generic.file (tables + the random numbers), copied as is; also marks a built Stock_DS
void StepGeneric(Ctx& c, const std::string& data, const std::string& out)
{
    Copy(c, data + "generic.file", out + "generic.file");
}

void StepPictures(Ctx& c, const std::string& data, const std::string& out)
{
    std::string src = data + "PICTURES/";
    const std::vector<std::string> files = ListFiles(src, "*");
    for (const std::string& f : files) {
        c.Progress("Picture: " + f, &f - files.data(), files.size());
        std::string e = ExtOf(f);
        std::string dst = out + "Pictures/" + StemOf(f) + ".jpg";
        if (e == "srf") SrfToJpg(c, src + f, dst);
        else if (e == "jpg" || e == "jpeg") Copy(c, src + f, dst);
    }
}

// Renamed sounds (original path under Sounds\, lower case -> new path)
const struct { const char* from; const char* to; } kSoundRenames[] = {
    { "sfx/airforces/carryall-land.wav",  "Airforces/Carryall/land.wav" },
    { "sfx/airforces/hercules.wav",       "Airforces/Bomber/ambient.wav" },
    { "sfx/airforces/hercules-boom.wav",  "Airforces/Bomber/boom.wav" },
    { "sfx/airforces/hercules-hvizd.wav", "Airforces/Bomber/whistle.wav" },
    { "sfx/airforces/tripler-fire.wav",   "Airforces/Tripler/fire.wav" },
    { "sfx/airforces/meteor.wav",         "Airforces/Meteor/land.wav" },
    { "sfx/airforces/stihac.wav",         "Airforces/Fighter/fly.wav" },
    { "sfx/airforces/stihac-boom.wav",    "Airforces/Fighter/boom.wav" },
    { "sfx/turets/01.wav",                "Turrets/Cannon/01.wav" },
    { "sfx/turets/02.wav",                "Turrets/Antiair/01.wav" },
    { "sfx/turets/03.wav",                "Turrets/Plasma/01.wav" },
    { "sfx/turets/04.wav",                "Turrets/Rotary/01.wav" },
    { "sfx/turets/05.wav",                "Turrets/Defragmentator/01.wav" },
    { "sfx/turets/turret-place.wav",      "Turrets/place.wav" },
};

std::string Lower(std::string s)
{
    for (char& ch : s) ch = (char)SDL_tolower((unsigned char)ch);
    return s;
}

// Original Sounds\ path -> Stock_DS\Sounds path; empty = not copied
std::string SoundTarget(const std::string& f)
{
    const std::string l = Lower(f);
    if (l.find("tutorial") != std::string::npos) return std::string();   // tutorial is gone
    for (const auto& r : kSoundRenames)
        if (l == r.from) return r.to;
    if (l.compare(0, 6, "music/") == 0) {
        const std::string name = f.substr(6);
        return "Music/" + std::string(SowMusicFolder(name)) + "/" + name;
    }
    return f;
}

void StepSounds(Ctx& c, const std::string& data, const std::string& out)
{
    std::string src = data + "Sounds/";
    std::vector<std::string> files;
    ListTree(src, "", files);
    for (const std::string& f : files) {
        c.Progress("Sound: " + f, &f - files.data(), files.size());
        const std::string dst = SoundTarget(f);
        if (!dst.empty()) Copy(c, src + f, out + "Sounds/" + dst);
    }
}

void StepSprites2(Ctx& c, const std::string& data, const std::string& out)
{
    std::string src = data + "Sprites2/";
    std::vector<std::string> files;
    ListTree(src, "", files);
    for (const std::string& f : files) {
        std::string e = ExtOf(f);
        if (e != "tsp" && e != "tsp_") continue;
        c.Progress("Extra sprite: " + f, &f - files.data(), files.size());
        std::vector<BYTE> b;
        if (!ReadAll(src + f, b)) { c.Fail("cannot read " + src + f); continue; }
        std::string dir = out + "ExtraSprites/" + StemOf(f);
        if (e == "tsp_") dir += "_";
        ExportFrameBlock(c, b.data(), b.size(), FK_PIXELS, dir, f);
    }
}

void StepSpritePack(Ctx& c, const std::string& data, const std::string& out)
{
    std::vector<BYTE> info;
    if (!ReadAll(data + "sprites.info", info) || info.size() < 8) { c.Fail("cannot read " + data + "sprites.info"); return; }
    FILE* df = SowFopen(data + "sprites.data", "rb");
    if (!df) { c.Fail("cannot open " + data + "sprites.data"); return; }

    fseek(df, 0, SEEK_END);
    const size_t total = (size_t)ftell(df);
    size_t done = 0;                                 // bytes of the entries before this one

    size_t p = 4;
    DWORD count = *(const DWORD*)(info.data() + p); p += 4;
    std::vector<BYTE> blk;
    for (DWORD i = 0; i < count && p < info.size(); ++i) {
        std::string name;
        while (p < info.size() && info[p] != 0) name += (char)(info[p++] - 10);   // names are +10 encoded
        ++p;
        if (p + 8 > info.size()) break;
        DWORD ofs = *(const DWORD*)(info.data() + p), size = *(const DWORD*)(info.data() + p + 4);
        p += 8;
        c.Progress("Sprite: " + name, done, total);
        done += size;

        std::string e = ExtOf(name);
        // po1/po2 (muzzle offsets) are hardcoded in UnitMuzzleData.cpp, not built here
        if (e != "ps6" && e != "msk" && e != "sha") continue;
        blk.resize(size);
        if (fseek(df, (long)ofs, SEEK_SET) != 0 || fread(blk.data(), 1, size, df) != size) {
            c.Fail("cannot read package entry " + name);
            continue;
        }
        std::string dir = name;
        std::replace(dir.begin(), dir.end(), '.', '_');                                     // each image -> its own folder
        ExportFrameBlock(c, blk.data(), blk.size(), KindForExt(e),
                         out + "Sprites/" + dir, name);
        if (IsSentryTurret(Lower(name)))
            ExportTurretShadow(c, blk.data(), blk.size(),
                               out + "Sprites/" + dir.substr(0, dir.size() - 3) + "sha");
    }
    fclose(df);
}

void StepInfo(Ctx& c, const std::string& out, const std::string& gameVersion)
{
    const std::string json =
        "{\n"
        "  \"ds_name\": \"Stock\",\n"
        "  \"ds_author\": \"OpenSOW\",\n"
        "  \"ds_description\": \"Original State of War game data\",\n"
        "  \"ds_version\": \"1.0.0\",\n"
        "  \"game_version\": \"" + gameVersion + "\"\n"
        "}\n";
    WriteAll(c, out + "dataset.json", (const BYTE*)json.data(), json.size());
}

} // namespace

bool JpegToSrf(const std::vector<BYTE>& jpg, std::vector<BYTE>& srf)
{
    if (jpg.size() < 4 || jpg[0] != 0xFF || jpg[1] != 0xD8) return false;
    srf.assign(53, 0);
    memcpy(srf.data(), kSrfScrambled, sizeof kSrfScrambled);
    srf.insert(srf.end(), jpg.begin(), jpg.end());
    return true;
}

AssetBuildResult BuildAssets(const std::string& dataRoot, const std::string& rootDir, const std::string& gameVersion,
                             const AssetBuildProgress& progress)
{
    const std::string outDir = rootDir + SOW_STOCK_DS "/";
    AssetBuildResult r;
    std::string data = dataRoot + "Data/";
    if (!FileExists(data)) {
        r.message = "Data folder not found: " + data;
        return r;
    }

    // the old build goes only when the new one can be made
    for (const char* f : { "generic.file", "sprites.info", "sprites.data" })
        if (!SowIsFile(data + f)) {
            r.message = "Missing file: " + data + f;
            return r;
        }

    Ctx c{ &r, &progress };

    // step ends in percent, roughly by build time (sprite PNGs take most of it)
    c.Step(3);
    c.Progress("Removing the old build", 0, 1);
    // only Stock_DS: everything else in OpenSOWData is user data
    if (!SowRemoveTree(rootDir + SOW_STOCK_DS)) SowLog("BuildAssets: some old files in %s stay", outDir.c_str());
    SowLog("BuildAssets: %s -> %s", data.c_str(), outDir.c_str());
    c.Step(13);
    StepLevels(c, data, outDir);
    c.Step(14);
    StepPictures(c, data, outDir);
    c.Step(16);
    StepSounds(c, data, outDir);
    c.Step(22);
    StepSprites2(c, data, outDir);
    c.Step(99);
    StepSpritePack(c, data, outDir);
    c.Step(100);
    c.Progress("Finishing", 0, 1);
    StepInfo(c, outDir, gameVersion);
    StepGeneric(c, data, outDir);                    // last: its presence means "built"


    r.ok = r.errors == 0;
    std::string sum;
    sum = StrFormat("%d files written, %d errors.", r.files, r.errors);
    r.message = r.ok ? sum : sum + "\n\nFirst error: " + r.message + "\n\nSee OpenSOWData/clientLog.txt for details.";
    SowLog("BuildAssets: %s", sum.c_str());
    return r;
}
