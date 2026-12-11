// Font.cpp - see Font.h
#include "Font.h"
#include "Input.h"
#include "SowGlobals.h"
#include "Datasets.h"
#include "Renderer.h"
#include "stb/stb_truetype.h"
#include <map>
#include <memory>
#include <unordered_map>
#include "ArialTtf.inc"                               // kArialTtf: embedded default font

// ---------------------------------------------------------------------------
// Font files
// ---------------------------------------------------------------------------

namespace {

struct FontFile
{
    std::vector<BYTE> data;
    stbtt_fontinfo info;
};

// face family: <dataset>\Fonts mod file names, else the embedded Arial
const char* const kMono = "mono";
const char* const kSans = "sans";
const char* const kSerif = "serif";
const char* const kSys = "sys";
const char* const kUi = "ui";

std::map<std::string, std::string> s_modFiles;   // lower-case file name -> path
bool s_indexed;
std::map<std::string, std::unique_ptr<FontFile>> s_loaded;   // by path

std::string Lower(std::string s)
{
    for (char& c : s) c = (char)SDL_tolower((unsigned char)c);
    return s;
}

struct IndexCtx { std::map<std::string, std::string>* out; int depth; };

SDL_EnumerationResult SDLCALL IndexEntry(void* user, const char* dir, const char* name)
{
    IndexCtx* c = (IndexCtx*)user;
    const std::string path = std::string(dir) + name;
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path.c_str(), &info)) return SDL_ENUM_CONTINUE;
    if (info.type == SDL_PATHTYPE_DIRECTORY && c->depth < 4) {
        IndexCtx sub = { c->out, c->depth + 1 };
        SDL_EnumerateDirectory(path.c_str(), IndexEntry, &sub);
    } else if (info.type == SDL_PATHTYPE_FILE) {
        c->out->emplace(Lower(name), path);           // first found wins
    }
    return SDL_ENUM_CONTINUE;
}

void IndexDir(const std::string& dir, std::map<std::string, std::string>& out)
{
    if (dir.empty() || !SowIsDir(dir)) return;
    IndexCtx c = { &out, 0 };
    SDL_EnumerateDirectory(SowNativePath(dir).c_str(), IndexEntry, &c);
}

void BuildIndex()
{
    if (s_indexed) return;
    s_indexed = true;
    for (const std::string& d : Datasets_SearchDirs()) IndexDir(d + "Fonts", s_modFiles);   // highest priority first
    IndexDir(SowExeDir() + "/Fonts", s_modFiles);
}

FontFile* LoadFile(const std::string& path)
{
    auto it = s_loaded.find(path);
    if (it != s_loaded.end()) return it->second.get();
    std::unique_ptr<FontFile> f(new FontFile);
    FontFile* ok = nullptr;
    if (ReadFileBytes(path, f->data) && !f->data.empty()) {
        const int ofs = stbtt_GetFontOffsetForIndex(f->data.data(), 0);    // .ttc: first face
        if (ofs >= 0 && stbtt_InitFont(&f->info, f->data.data(), ofs)) ok = f.get();
    }
    if (!ok) { SowLog("Font: cannot read %s", path.c_str()); f.reset(); }
    s_loaded[path] = std::move(f);
    return ok;
}

FontFile* Find(const char* fam, bool bold)
{
    auto m = s_modFiles.find(std::string(fam) + (bold ? "_bold.ttf" : ".ttf"));
    return m != s_modFiles.end() ? LoadFile(m->second) : nullptr;
}

FontFile* Embedded()
{
    static FontFile s_arial;
    static bool s_init, s_ok;
    if (!s_init) {
        s_init = true;
        s_ok = stbtt_InitFont(&s_arial.info, kArialTtf, stbtt_GetFontOffsetForIndex(kArialTtf, 0)) != 0;
    }
    return s_ok ? &s_arial : nullptr;
}

struct Glyph
{
    int x0 = 0, y0 = 0, w = 0, h = 0, adv = 0;
    std::vector<BYTE> cov;
};

} // namespace

struct SowFont
{
    const stbtt_fontinfo* info = nullptr;
    float scale = 1.f;
    int ascent = 0, height = 0;
    bool fakeBold = false, smooth = true;
    std::unordered_map<unsigned, Glyph> glyphs;
};

// ---------------------------------------------------------------------------
// Fonts
// ---------------------------------------------------------------------------

SowFont* Font_Create(int height, bool bold, const char* face, bool smooth)
{
    BuildIndex();
    const std::string f = Lower(face ? face : "");
    const char* fam = kSans;
    if (f.find("courier") != std::string::npos)         fam = kMono;
    else if (f.find("ms sans serif") != std::string::npos) fam = kSys;
    else if (f.find("segoe") != std::string::npos)      fam = kUi;
    else if (f.find("times") != std::string::npos)      fam = kSerif;

    // mod bold file, else mod regular made bold, else embedded Arial
    FontFile* file = nullptr;
    bool fake = false;
    for (const char* fa : { fam, kSans }) {
        if (bold && (file = Find(fa, true))) break;
        if ((file = Find(fa, false))) { fake = bold; break; }
    }
    if (!file) { file = Embedded(); fake = bold; }
    if (!file) return nullptr;

    SowFont* font = new SowFont;
    font->info = &file->info;
    font->fakeBold = fake;
    font->smooth = smooth;
    int asc = 0, desc = 0, gap = 0;
    stbtt_GetFontVMetrics(font->info, &asc, &desc, &gap);
    if (height >= 0) {
        font->scale = stbtt_ScaleForPixelHeight(font->info, (float)max(1, height));
        font->height = max(1, height);
    } else {
        font->scale = stbtt_ScaleForMappingEmToPixels(font->info, (float)-height);
        font->height = (int)(SDL_ceilf((asc - desc) * font->scale));
    }
    font->ascent = (int)SDL_roundf(asc * font->scale);
    return font;
}

void Font_Free(SowFont*& f)
{
    delete f;
    f = nullptr;
}

static const Glyph& GetGlyph(SowFont* f, unsigned cp)
{
    auto it = f->glyphs.find(cp);
    if (it != f->glyphs.end()) return it->second;
    Glyph& g = f->glyphs[cp];
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(f->info, (int)cp, &adv, &lsb);
    g.adv = (int)SDL_roundf(adv * f->scale);
    int x0, y0, x1, y1;
    stbtt_GetCodepointBitmapBox(f->info, (int)cp, f->scale, f->scale, &x0, &y0, &x1, &y1);
    g.x0 = x0; g.y0 = y0; g.w = x1 - x0; g.h = y1 - y0;
    if (g.w > 0 && g.h > 0) {
        g.cov.resize((size_t)g.w * g.h);
        stbtt_MakeCodepointBitmap(f->info, g.cov.data(), g.w, g.h, g.w, f->scale, f->scale, (int)cp);
        if (!f->smooth)                                  // like NONANTIALIASED_QUALITY
            for (BYTE& c : g.cov) c = c >= 96 ? 255 : 0;
    }
    if (f->fakeBold) {                                   // GDI style: one pixel wider
        std::vector<BYTE> b((size_t)(g.w + 1) * g.h, 0);
        for (int y = 0; y < g.h; ++y)
            for (int x = 0; x <= g.w; ++x) {
                const BYTE a = x < g.w ? g.cov[(size_t)y * g.w + x] : 0;
                const BYTE l = x > 0 ? g.cov[(size_t)y * g.w + x - 1] : 0;
                b[(size_t)y * (g.w + 1) + x] = max(a, l);
            }
        if (g.h > 0) { g.cov.swap(b); ++g.w; }
        ++g.adv;
    }
    return g;
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------

std::u32string Font_Unicode(const char* ansi)
{
    std::u32string s;
    if (ansi)
        for (; *ansi; ++ansi) s += (char32_t)Input_AnsiToUnicode((BYTE)*ansi);
    return s;
}

std::u32string Font_UnicodeW(const wchar_t* text)
{
    std::u32string s;
    if (text)
        for (; *text; ++text) s += (char32_t)*text;
    return s;
}

SIZE Font_TextSize32(SowFont* f, const std::u32string& text, int charExtra)
{
    SIZE sz = { 0, 0 };
    if (!f) return sz;
    for (char32_t c : text) sz.cx += GetGlyph(f, c).adv + charExtra;
    sz.cy = f->height;
    return sz;
}

SIZE Font_TextSize(SowFont* f, const char* text, int charExtra)
{
    return Font_TextSize32(f, Font_Unicode(text), charExtra);
}

std::vector<BYTE> Font_Coverage(SowFont* f, const std::u32string& text, int charExtra, int pad, int& w, int& h)
{
    const SIZE sz = Font_TextSize32(f, text, charExtra);
    w = max(1, (int)sz.cx + 2 * pad);
    h = max(1, (int)sz.cy + 2 * pad);
    std::vector<BYTE> out((size_t)w * h, 0);
    if (!f) return out;
    int pen = pad;
    for (char32_t c : text) {
        const Glyph& g = GetGlyph(f, c);
        const int gx = pen + g.x0, gy = pad + f->ascent + g.y0;
        for (int y = 0; y < g.h; ++y) {
            const int dy = gy + y;
            if (dy < 0 || dy >= h) continue;
            for (int x = 0; x < g.w; ++x) {
                const int dx = gx + x;
                if (dx < 0 || dx >= w) continue;
                BYTE& d = out[(size_t)dy * w + dx];
                d = max(d, g.cov[(size_t)y * g.w + x]);
            }
        }
        pen += g.adv + charExtra;
    }
    return out;
}

std::string Font_Ellipsis(SowFont* f, const char* text, int width, int charExtra)
{
    std::string s = text ? text : "";
    while (s.size() > 3 && Font_TextSize(f, s.c_str(), charExtra).cx > width)
        s = s.substr(0, s.size() - (s.compare(s.size() - 3, 3, "...") ? 1 : 4)) + "...";
    return s;
}

static void Blend(SowSurface* s, int x, int y, const char* text, SowFont* f, COLORREF color, const RECT* clip)
{
    if (!s || !f || !text || !*text) return;
    int w, h;
    const std::vector<BYTE> cov = Font_Coverage(f, Font_Unicode(text), 0, 0, w, h);
    SurfaceDesc sd;
    if (!s->Lock(&sd)) return;
    RECT c = { 0, 0, (LONG)sd.dwWidth, (LONG)sd.dwHeight };
    if (clip) {
        c.left = max(c.left, clip->left); c.top = max(c.top, clip->top);
        c.right = min(c.right, clip->right); c.bottom = min(c.bottom, clip->bottom);
    }
    const int r = GetRValue(color), g = GetGValue(color), b = GetBValue(color);
    for (int j = 0; j < h; ++j) {
        const int dy = y + j;
        if (dy < c.top || dy >= c.bottom) continue;
        WORD* row = (WORD*)((BYTE*)sd.lpSurface + (size_t)dy * sd.lPitch);
        for (int i = 0; i < w; ++i) {
            const int dx = x + i;
            const int a = cov[(size_t)j * w + i];
            if (!a || dx < c.left || dx >= c.right) continue;
            WORD& p = row[dx];
            const int pr = (p >> 8) & 0xF8, pg = (p >> 3) & 0xFC, pb = (p << 3) & 0xF8;
            const int nr = pr + (r - pr) * a / 255, ng = pg + (g - pg) * a / 255, nb = pb + (b - pb) * a / 255;
            p = (WORD)(((nr & 0xF8) << 8) | ((ng & 0xFC) << 3) | (nb >> 3));
        }
    }
    s->Unlock();
}

void Font_TextOut(SowSurface* s, int x, int y, const char* text, SowFont* f, COLORREF color)
{
    if (!s) { Gfx::TextAt(x, y, text, f, Gfx::Rgb(color)); return; }
    Blend(s, x, y, text, f, color, nullptr);
}

void Font_DrawText(SowSurface* s, const RECT& r, const char* text, SowFont* f, COLORREF color, UINT fmt)
{
    if (!f || !text) return;
    const std::string t = (fmt & DT_END_ELLIPSIS) ? Font_Ellipsis(f, text, r.right - r.left) : std::string(text);
    const SIZE sz = Font_TextSize(f, t.c_str());
    int x = r.left, y = r.top;
    if (fmt & DT_CENTER)     x = (r.left + r.right - sz.cx) / 2;
    else if (fmt & DT_RIGHT) x = r.right - sz.cx;
    if (fmt & DT_VCENTER)     y = (r.top + r.bottom - sz.cy) / 2;
    else if (fmt & DT_BOTTOM) y = r.bottom - sz.cy;
    if (!s) { Gfx::TextAt(x, y, t.c_str(), f, Gfx::Rgb(color)); return; }   // not clipped to r
    Blend(s, x, y, t.c_str(), f, color, &r);
}
