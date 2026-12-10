// Renderer.cpp - Direct3D 11 2D renderer (see Renderer.h)
#include "SowCommon.h"
#include "Renderer.h"
#include "Surface.h"
#include "Sprites.h"
#include "TextUi.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxgi.lib")

// Hybrid laptops: ask the NVIDIA / AMD drivers for the dedicated GPU
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

using Microsoft::WRL::ComPtr;

namespace Gfx {

struct Texture
{
    ComPtr<ID3D11Texture2D> tex;
    ComPtr<ID3D11ShaderResourceView> srv;
    int w = 0, h = 0;
    unsigned gen = 0;                                // device generation it belongs to
};

struct Vertex { float x, y, u, v; Color c; };
struct Batch { ComPtr<ID3D11ShaderResourceView> srv; Blend blend; UINT first, count; };

static ComPtr<ID3D11Device>           s_dev;
static ComPtr<ID3D11DeviceContext>    s_ctx;
static ComPtr<IDXGISwapChain>         s_swap;
static ComPtr<ID3D11RenderTargetView> s_rtv;
static ComPtr<ID3D11VertexShader>     s_vs;
static ComPtr<ID3D11PixelShader>      s_ps;
static ComPtr<ID3D11InputLayout>      s_layout;
static ComPtr<ID3D11SamplerState>     s_sampler;
static ComPtr<ID3D11BlendState>       s_blend[BLEND_COUNT];
static ComPtr<ID3D11Buffer>           s_vb, s_cb;
static UINT s_vbCap;
static HWND s_hwnd;
static int  s_bbW, s_bbH;
static unsigned s_gen = 1;
static bool s_failed, s_lastVsynced;
static std::string s_adapterName;
static Texture* s_scene;                             // game-resolution frame, scaled at Present
static ComPtr<ID3D11RenderTargetView> s_sceneRtv;
static UINT s_overlayFrom = UINT_MAX;                // first overlay batch

static std::vector<Vertex> s_verts;
static std::vector<Batch>  s_batches;
struct SurfaceTex { Texture* tex = nullptr; bool pending = false; };

static Texture* s_white;
static std::unordered_map<SowFrame, Texture*>    s_sprites, s_masks;
static std::unordered_map<std::string, Texture*> s_texts;
static std::unordered_map<const SowSurface*, SurfaceTex> s_surfaces;   // uploaded at Present

static const char kShader[] =
    "cbuffer C : register(b0) { float4 xf; };\n"
    "Texture2D t : register(t0); SamplerState s : register(s0);\n"
    "struct VI { float2 p : POSITION; float2 uv : TEXCOORD0; float4 c : COLOR0; };\n"
    "struct VO { float4 p : SV_Position; float2 uv : TEXCOORD0; float4 c : COLOR0; };\n"
    "VO vs(VI i) { VO o; o.p = float4(i.p * xf.xy + xf.zw, 0, 1); o.uv = i.uv; o.c = i.c; return o; }\n"
    "float4 ps(VO i) : SV_Target { return t.Sample(s, i.uv) * i.c; }\n";

// ---------------------------------------------------------------------------
// Device
// ---------------------------------------------------------------------------

template <class Map> static void DeleteAll(Map& m)
{
    for (auto& it : m) delete it.second;
    m.clear();
}

static void ClearCaches()
{
    DeleteAll(s_sprites);
    DeleteAll(s_masks);
    DeleteAll(s_texts);
    for (auto& it : s_surfaces) delete it.second.tex;
    s_surfaces.clear();
    FreeTexture(s_white);
    FreeTexture(s_scene);
}

void Shutdown()
{
    s_verts.clear();
    s_batches.clear();
    s_overlayFrom = UINT_MAX;
    ClearCaches();
    if (s_ctx) s_ctx->ClearState();
    for (auto& b : s_blend) b.Reset();
    s_vb.Reset(); s_cb.Reset(); s_sampler.Reset(); s_layout.Reset(); s_ps.Reset(); s_vs.Reset();
    s_sceneRtv.Reset(); s_rtv.Reset(); s_swap.Reset(); s_ctx.Reset(); s_dev.Reset();
    s_vbCap = 0;
    s_bbW = s_bbH = 0;
    ++s_gen;
}

static std::string Narrow(const wchar_t* w)
{
    char buf[256] = {};
    WideCharToMultiByte(CP_ACP, 0, w, -1, buf, sizeof buf - 1, NULL, NULL);
    return buf;
}

// Hardware adapters, high performance first (Windows 10 1803+), else in system order
template <class F> static void EnumHardwareAdapters(F f)
{
    ComPtr<IDXGIFactory1> fac;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&fac)))) return;
    ComPtr<IDXGIFactory6> fac6;
    fac.As(&fac6);
    for (UINT i = 0; ; ++i) {
        ComPtr<IDXGIAdapter1> a;
        if (FAILED(fac6 ? fac6->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&a))
                        : fac->EnumAdapters1(i, &a))) break;
        DXGI_ADAPTER_DESC1 d = {};
        a->GetDesc1(&d);
        if (!(d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && f(a, Narrow(d.Description))) return;
    }
}

std::vector<std::string> Adapters()
{
    std::vector<std::string> names;
    EnumHardwareAdapters([&](ComPtr<IDXGIAdapter1>&, const std::string& n) {
        if (std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n);
        return false;
    });
    return names;
}

void SetAdapter(const char* name) { s_adapterName = name ? name : ""; }

// The named adapter, else the first (high performance) one
static ComPtr<IDXGIAdapter1> PickAdapter()
{
    ComPtr<IDXGIAdapter1> first, named;
    EnumHardwareAdapters([&](ComPtr<IDXGIAdapter1>& a, const std::string& n) {
        if (!first) first = a;
        if (n == s_adapterName) { named = a; return true; }
        return false;
    });
    return named ? named : first;
}

static bool CreateDevice(HWND hwnd)
{
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    ComPtr<IDXGIAdapter1> adapter = PickAdapter();
    auto create = [&](IDXGIAdapter* a) {
        return D3D11CreateDeviceAndSwapChain(a, a ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, NULL, 0,
            NULL, 0, D3D11_SDK_VERSION, &sd, &s_swap, &s_dev, NULL, &s_ctx);
    };
    HRESULT hr = create(adapter.Get());
    if (FAILED(hr) && adapter) hr = create(NULL);    // system default GPU
    if (FAILED(hr)) {                                // pre-Win10: blt-model swap chain
        sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        sd.BufferCount = 1;
        hr = create(NULL);
    }
    if (FAILED(hr)) return false;

    // one queued frame: vsynced Present paces the loop without extra latency
    ComPtr<IDXGIDevice1> dxgi;
    if (SUCCEEDED(s_dev.As(&dxgi))) {
        dxgi->SetMaximumFrameLatency(1);
        ComPtr<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC desc = {};
        if (SUCCEEDED(dxgi->GetAdapter(&adapter))) adapter->GetDesc(&desc);
        SowLog("D3D11 ready: %ls, feature level %x", desc.Description, (unsigned)s_dev->GetFeatureLevel());
    }
    ComPtr<IDXGIFactory> factory;                    // the window handles Alt+Enter itself
    if (SUCCEEDED(s_swap->GetParent(IID_PPV_ARGS(&factory))))
        factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);

    ComPtr<ID3DBlob> vb, pb;
    if (FAILED(D3DCompile(kShader, sizeof kShader - 1, NULL, NULL, NULL, "vs", "vs_4_0", 0, 0, &vb, NULL)) ||
        FAILED(D3DCompile(kShader, sizeof kShader - 1, NULL, NULL, NULL, "ps", "ps_4_0", 0, 0, &pb, NULL)) ||
        FAILED(s_dev->CreateVertexShader(vb->GetBufferPointer(), vb->GetBufferSize(), NULL, &s_vs)) ||
        FAILED(s_dev->CreatePixelShader(pb->GetBufferPointer(), pb->GetBufferSize(), NULL, &s_ps)))
        return false;

    const D3D11_INPUT_ELEMENT_DESC il[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,       0, 8,  D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",    0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    if (FAILED(s_dev->CreateInputLayout(il, 3, vb->GetBufferPointer(), vb->GetBufferSize(), &s_layout)))
        return false;

    D3D11_SAMPLER_DESC smp = {};
    smp.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;     // crisp pixels
    smp.AddressU = smp.AddressV = smp.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    smp.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(s_dev->CreateSamplerState(&smp, &s_sampler))) return false;

    for (int i = 0; i < BLEND_COUNT; ++i) {
        D3D11_BLEND_DESC bd = {};
        D3D11_RENDER_TARGET_BLEND_DESC& rt = bd.RenderTarget[0];
        rt.BlendEnable = i != BLEND_OPAQUE;
        rt.SrcBlend = rt.SrcBlendAlpha = D3D11_BLEND_SRC_ALPHA;
        rt.DestBlend = rt.DestBlendAlpha = i >= BLEND_ADD ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOp = i == BLEND_SUB ? D3D11_BLEND_OP_REV_SUBTRACT : D3D11_BLEND_OP_ADD;
        rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(s_dev->CreateBlendState(&bd, &s_blend[i]))) return false;
    }

    D3D11_BUFFER_DESC cb = { 16, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE };
    if (FAILED(s_dev->CreateBuffer(&cb, NULL, &s_cb))) return false;

    const DWORD white = 0xFFFFFFFF;
    s_white = CreateTextureBGRA(&white, 1, 1);
    s_hwnd = hwnd;
    return s_white != nullptr;
}

bool Init(HWND hwnd)
{
    if (s_failed) return false;
    if (s_dev && s_hwnd == hwnd) return true;
    Shutdown();
    if (CreateDevice(hwnd)) return true;
    Shutdown();
    s_failed = true;
    SowLog("D3D11 unavailable, using GDI present");
    return false;
}

// Recreates the device after a reset
bool Ready()
{
    if (!s_dev && !s_failed && s_hwnd) Init(s_hwnd);
    return s_dev != nullptr;
}
bool LastVsynced() { return s_lastVsynced; }

// Refresh of the window's monitor, re-queried every 128 calls
int SyncIntervalFor60(HWND hwnd)
{
    static HWND s_qHwnd;
    static unsigned s_calls;
    static int s_interval;
    if (hwnd == s_qHwnd && (++s_calls & 127)) return s_interval;
    s_qHwnd = hwnd; s_calls = 1; s_interval = 0;
    MONITORINFOEXA mi = {};
    mi.cbSize = sizeof mi;
    DEVMODEA dm = {};
    dm.dmSize = sizeof dm;
    if (GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi) &&
        EnumDisplaySettingsA(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) {
        const int hz = (int)dm.dmDisplayFrequency;
        for (int n = 1; n <= 4; ++n)                 // 60, 120, 180, 240 Hz (+-5%)
            if (hz >= 57 * n && hz <= 63 * n) { s_interval = n; break; }
    }
    return s_interval;
}

// ---------------------------------------------------------------------------
// Textures
// ---------------------------------------------------------------------------

static Texture* NewTexture(int w, int h, DXGI_FORMAT fmt, const void* px, int pitch, bool dynamic)
{
    if (!s_dev || w <= 0 || h <= 0) return nullptr;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = fmt;
    td.SampleDesc.Count = 1;
    td.Usage = dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.CPUAccessFlags = dynamic ? D3D11_CPU_ACCESS_WRITE : 0;
    D3D11_SUBRESOURCE_DATA init = { px, (UINT)pitch, 0 };
    Texture* t = new Texture;
    if (FAILED(s_dev->CreateTexture2D(&td, px ? &init : NULL, &t->tex)) ||
        FAILED(s_dev->CreateShaderResourceView(t->tex.Get(), NULL, &t->srv))) {
        delete t;
        return nullptr;
    }
    t->w = w; t->h = h; t->gen = s_gen;
    return t;
}

Texture* CreateTexture(const SowSurface* s)
{
    return s ? CreateTexture565(s->Bits(), s->Width(), s->Height(), s->Pitch()) : nullptr;
}

Texture* CreateTexture565(const WORD* px, int w, int h, int pitchBytes)
{
    return NewTexture(w, h, DXGI_FORMAT_B5G6R5_UNORM, px, pitchBytes, false);
}

Texture* CreateTextureBGRA(const DWORD* px, int w, int h)
{
    return NewTexture(w, h, DXGI_FORMAT_B8G8R8A8_UNORM, px, w * 4, false);
}

void FreeTexture(Texture*& t) { delete t; t = nullptr; }
bool IsValid(const Texture* t) { return t && t->gen == s_gen && s_dev; }
int  Width(const Texture* t)   { return t ? t->w : 0; }
int  Height(const Texture* t)  { return t ? t->h : 0; }

static DWORD Rgb565ToBgra(WORD p)
{
    DWORD r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
    return 0xFF000000 | ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
}

Color Rgb565(WORD c)
{
    return { ((c >> 11) & 31) / 31.f, ((c >> 5) & 63) / 63.f, (c & 31) / 31.f, 1.f };
}

// RLE frame (format in Sprites.h) -> BGRA, skipped runs transparent.
// Masks carry no pixel data: copied runs become white.
static Texture* DecodeFrame(SowFrame f, bool mask)
{
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    const int w = (WORD)hd->w + 1, h = (WORD)hd->h;
    std::vector<DWORD> px((size_t)w * h, 0);
    const WORD* d = (const WORD*)f;
    const WORD* rowOfs = (const WORD*)(f + 0x10);
    for (int y = 0; y < h; ++y) {
        DWORD i = (DWORD)rowOfs[y * 2] | ((DWORD)rowOfs[y * 2 + 1] << 16);
        int segs = d[i], type = d[i + 1], x = 0;
        i += 2;
        for (int s = 0; s < segs && type <= 1; ++s, type ^= 1) {
            const int n = (short)d[i++];
            if (type == 0) { x += n; continue; }
            for (int k = 0; k < n; ++k)
                if ((unsigned)(x + k) < (unsigned)w)
                    px[(size_t)y * w + x + k] = mask ? 0xFFFFFFFF : Rgb565ToBgra(d[i + k]);
            if (!mask) i += n;
            x += n;
        }
    }
    return CreateTextureBGRA(px.data(), w, h);
}

static Texture* CachedFrame(std::unordered_map<SowFrame, Texture*>& cache, SowFrame f, bool mask)
{
    if (!f || !s_dev) return nullptr;
    auto it = cache.find(f);
    if (it != cache.end()) return it->second;
    return cache[f] = DecodeFrame(f, mask);
}

Texture* SpriteTexture(SowFrame f) { return CachedFrame(s_sprites, f, false); }
Texture* MaskTexture(SowFrame f)   { return CachedFrame(s_masks, f, true); }

void ForgetSprites()
{
    DeleteAll(s_sprites);
    DeleteAll(s_masks);
}

void ForgetSurface(const SowSurface* s)
{
    auto it = s_surfaces.find(s);
    if (it == s_surfaces.end()) return;
    delete it->second.tex;
    s_surfaces.erase(it);
}

// ---------------------------------------------------------------------------
// Text: glyphs rasterised by GDI, optional glow by chamfer distance
// ---------------------------------------------------------------------------

static std::wstring Widen(const char* s)
{
    std::wstring w(strlen(s), L'\0');
    w.resize(MultiByteToWideChar(CP_ACP, 0, s, (int)w.size(), &w[0], (int)w.size()));
    return w;
}

SIZE TextSize(const char* text, HFONT font, int charExtra)
{
    return text ? TextSizeW(Widen(text).c_str(), font, charExtra) : SIZE{};
}

SIZE TextSizeW(const wchar_t* text, HFONT font, int charExtra)
{
    SIZE sz = {};
    if (!text) return sz;
    HDC dc = CreateCompatibleDC(NULL);
    HGDIOBJ old = SelectObject(dc, font);
    SetTextCharacterExtra(dc, charExtra);
    GetTextExtentPoint32W(dc, text, (int)wcslen(text), &sz);
    SelectObject(dc, old);
    DeleteDC(dc);
    return sz;
}

static Texture* BuildText(const wchar_t* text, HFONT font, int charExtra, COLORREF color,
                          COLORREF glow, int W, float glowAlpha)
{
    const int len = (int)wcslen(text);
    const SIZE sz = TextSizeW(text, font, charExtra);
    const int mw = max(1, (int)sz.cx + 2 * W), mh = max(1, (int)sz.cy + 2 * W);

    HDC dc = CreateCompatibleDC(NULL);
    BITMAPINFO bi = {};
    bi.bmiHeader = { sizeof bi.bmiHeader, mw, -mh, 1, 32 };
    void* bits = NULL;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    Texture* t = nullptr;
    if (bmp && bits) {
        HGDIOBJ oldBmp = SelectObject(dc, bmp), oldFont = SelectObject(dc, font);
        SetTextCharacterExtra(dc, charExtra);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        TextOutW(dc, W, W, text, len);
        GdiFlush();
        DWORD* m = (DWORD*)bits;
        const size_t n = (size_t)mw * mh;

        // distance from the glyphs in 1/3 px (3/4 chamfer), only when glowing
        std::vector<int> dist;
        if (W > 0) {
            dist.resize(n);
            for (size_t i = 0; i < n; ++i) dist[i] = (m[i] >> 8 & 0xFF) ? 0 : 1 << 28;
            auto relax = [&](int x, int y, int dx, int dy, int c) {
                int nx = x + dx, ny = y + dy;
                if (nx >= 0 && nx < mw && ny >= 0 && ny < mh)
                    dist[(size_t)y * mw + x] = min(dist[(size_t)y * mw + x], dist[(size_t)ny * mw + nx] + c);
            };
            for (int y = 0; y < mh; ++y)
                for (int x = 0; x < mw; ++x) {
                    relax(x, y, -1, 0, 3); relax(x, y, 0, -1, 3); relax(x, y, -1, -1, 4); relax(x, y, 1, -1, 4);
                }
            for (int y = mh - 1; y >= 0; --y)
                for (int x = mw - 1; x >= 0; --x) {
                    relax(x, y, 1, 0, 3); relax(x, y, 0, 1, 3); relax(x, y, 1, 1, 4); relax(x, y, -1, 1, 4);
                }
        }

        const float tr = GetRValue(color), tg = GetGValue(color), tb = GetBValue(color);
        const float gr = GetRValue(glow), gg = GetGValue(glow), gb = GetBValue(glow);
        for (size_t i = 0; i < n; ++i) {
            const float cov = (m[i] >> 8 & 0xFF) / 255.f;
            const float ga = W > 0 ? glowAlpha * max(0.f, 1.f - dist[i] / (3.f * W)) * (1.f - cov) : 0.f;
            const float a = cov + ga;
            if (a <= 0.f) { m[i] = 0; continue; }
            const DWORD r = (DWORD)((tr * cov + gr * ga) / a), g = (DWORD)((tg * cov + gg * ga) / a),
                        b = (DWORD)((tb * cov + gb * ga) / a);
            m[i] = (DWORD)(min(a, 1.f) * 255.f) << 24 | r << 16 | g << 8 | b;
        }
        t = CreateTextureBGRA(m, mw, mh);
        SelectObject(dc, oldFont);
        SelectObject(dc, oldBmp);
        DeleteObject(bmp);
    }
    DeleteDC(dc);
    return t;
}

static Texture* CachedText(const std::wstring& text, HFONT font, int charExtra, COLORREF color = RGB(255, 255, 255),
                           COLORREF glow = 0, int W = 0, float glowAlpha = 0.f)
{
    if (!s_dev || text.empty()) return nullptr;
    char key[80];
    snprintf(key, sizeof key, "%p|%d|%06lx|%06lx|%d|%.3f|", (void*)font, charExtra, color, glow, W, glowAlpha);
    std::string k = std::string(key) + std::string((const char*)text.data(), text.size() * sizeof(wchar_t));
    auto it = s_texts.find(k);
    if (it != s_texts.end()) return it->second;
    if (s_texts.size() > 1024) DeleteAll(s_texts);   // typed text grows the cache; reset when full
    return s_texts[k] = BuildText(text.c_str(), font, charExtra, color, glow, W, glowAlpha);
}

void TextAtW(int x, int y, const wchar_t* text, HFONT font, Color c)
{
    Texture* t = text ? CachedText(text, font, 0) : nullptr;
    if (t) Draw(t, RECT{ x, y, x + t->w, y + t->h }, nullptr, c);
}

void TextAt(int x, int y, const char* text, HFONT font, Color c)
{
    if (text) TextAtW(x, y, Widen(text).c_str(), font, c);
}

static void PlaceText(Texture* t, const RECT& r, int margin, UINT align, Color tint)
{
    if (!t) return;
    int x = (r.left + r.right - t->w) / 2;
    if (align & DT_RIGHT)          x = r.right - t->w + margin;
    else if (!(align & DT_CENTER)) x = r.left - margin;
    const int y = (r.top + r.bottom - t->h) / 2;
    Draw(t, RECT{ x, y, x + t->w, y + t->h }, nullptr, tint);
}

void Text(const char* text, const RECT& r, int fontH, COLORREF color, UINT align, float alpha, int charExtra)
{
    if (!text) return;
    HFONT font = TextUi_Font(fontH);
    std::string s = text;
    if (align & DT_END_ELLIPSIS)                     // shorten with "..." to fit
        while (s.size() > 3 && TextSize(s.c_str(), font, charExtra).cx > r.right - r.left)
            s = s.substr(0, s.size() - (s.compare(s.size() - 3, 3, "...") ? 1 : 4)) + "...";
    PlaceText(CachedText(Widen(s.c_str()), font, charExtra), r, 0, align, Rgb(color, alpha));
}

void GlowText(const char* text, const RECT& r, int fontH, COLORREF color, COLORREF glow,
              int glowW, float glowAlpha, int charExtra, float alpha)
{
    if (!text) return;
    PlaceText(CachedText(Widen(text), TextUi_Font(fontH), charExtra, color, glow, glowW, glowAlpha), r, glowW,
              DT_CENTER, Color{ 1, 1, 1, alpha });
}

// ---------------------------------------------------------------------------
// Draw queue
// ---------------------------------------------------------------------------

bool HasDraws() { return !s_batches.empty(); }

void Draw(Texture* t, const RECT& d, const RECT* src, Color c, Blend blend)
{
    if (!IsValid(t)) return;
    RECT s = src ? *src : RECT{ 0, 0, t->w, t->h };
    const float u0 = (float)s.left / t->w, v0 = (float)s.top / t->h;
    const float u1 = (float)s.right / t->w, v1 = (float)s.bottom / t->h;
    const float x0 = (float)d.left, y0 = (float)d.top, x1 = (float)d.right, y1 = (float)d.bottom;
    const UINT first = (UINT)s_verts.size();
    s_verts.insert(s_verts.end(), {
        { x0, y0, u0, v0, c }, { x1, y0, u1, v0, c }, { x0, y1, u0, v1, c },
        { x0, y1, u0, v1, c }, { x1, y0, u1, v0, c }, { x1, y1, u1, v1, c } });
    if (!s_batches.empty() && s_batches.size() != s_overlayFrom &&
        s_batches.back().srv.Get() == t->srv.Get() && s_batches.back().blend == blend)
        s_batches.back().count += 6;
    else
        s_batches.push_back({ t->srv, blend, first, 6 });
}

void Fill(const RECT& dst, Color c, Blend b) { Draw(s_white, dst, nullptr, c, b); }

static void DrawFrame(Texture* t, SowFrame f, int left, int top, Color tint, Blend b)
{
    if (t) Draw(t, RECT{ left, top, left + t->w, top + t->h }, nullptr, tint, b);
}

void DrawSprite(SowFrame f, int x, int y, Color tint, Blend b)
{
    if (!f) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    DrawFrame(SpriteTexture(f), f, x - hd->hotX, y - hd->hotY, tint, b);
}

void DrawMask(SowFrame f, int left, int top, Color c, Blend b)
{
    DrawFrame(MaskTexture(f), f, left, top, c, b);
}

void DrawSurface(const SowSurface* s, const RECT* dst, Blend b)
{
    if (!s || !s_dev) return;
    SurfaceTex& st = s_surfaces[s];
    if (!IsValid(st.tex) || st.tex->w != s->Width() || st.tex->h != s->Height()) {
        delete st.tex;
        st.tex = NewTexture(s->Width(), s->Height(), DXGI_FORMAT_B5G6R5_UNORM, nullptr, 0, true);
    }
    st.pending = true;
    Draw(st.tex, dst ? *dst : RECT{ 0, 0, s->Width(), s->Height() }, nullptr, White, b);
}

void DrawImage(Texture* t, const RECT& dst, bool cover, Color tint)
{
    if (!IsValid(t)) return;
    RECT src = { 0, 0, t->w, t->h };
    const int dw = dst.right - dst.left, dh = dst.bottom - dst.top;
    if (cover && dw > 0 && dh > 0) {
        if ((long long)t->w * dh > (long long)t->h * dw) {   // wider: crop the sides
            const int w = (int)((long long)t->h * dw / dh);
            src.left = (t->w - w) / 2; src.right = src.left + w;
        } else {                                      // taller: crop top and bottom
            const int h = (int)((long long)t->w * dh / dw);
            src.top = (t->h - h) / 2; src.bottom = src.top + h;
        }
    }
    Draw(t, dst, &src, tint, BLEND_OPAQUE);
}

void Scanlines(int first, Color c, Blend b)
{
    for (int y = first; y < g_screenH; y += 2) Fill(RECT{ 0, y, g_screenW, y + 1 }, c, b);
}

void BeginOverlay()
{
    if (s_overlayFrom == UINT_MAX) s_overlayFrom = (UINT)s_batches.size();
}

static bool EnsureScene(int w, int h)
{
    if (IsValid(s_scene) && s_sceneRtv && s_scene->w == w && s_scene->h == h) return true;
    FreeTexture(s_scene);
    s_sceneRtv.Reset();
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    Texture* t = new Texture;
    if (FAILED(s_dev->CreateTexture2D(&td, NULL, &t->tex)) ||
        FAILED(s_dev->CreateShaderResourceView(t->tex.Get(), NULL, &t->srv)) ||
        FAILED(s_dev->CreateRenderTargetView(t->tex.Get(), NULL, &s_sceneRtv))) {
        delete t;
        s_sceneRtv.Reset();
        return false;
    }
    t->w = w; t->h = h; t->gen = s_gen;
    s_scene = t;
    return true;
}

Texture* CaptureScene()
{
    if (!IsValid(s_scene)) return nullptr;
    D3D11_TEXTURE2D_DESC td;
    s_scene->tex->GetDesc(&td);
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    Texture* t = new Texture;
    if (FAILED(s_dev->CreateTexture2D(&td, NULL, &t->tex)) ||
        FAILED(s_dev->CreateShaderResourceView(t->tex.Get(), NULL, &t->srv))) {
        delete t;
        return nullptr;
    }
    s_ctx->CopyResource(t->tex.Get(), s_scene->tex.Get());
    t->w = s_scene->w; t->h = s_scene->h; t->gen = s_gen;
    return t;
}

static void UploadSurfaces()
{
    for (auto& it : s_surfaces) {
        SurfaceTex& st = it.second;
        if (!st.pending || !IsValid(st.tex)) continue;
        st.pending = false;
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(s_ctx->Map(st.tex->tex.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) continue;
        const BYTE* src = (const BYTE*)it.first->Bits();
        const int pitch = it.first->Pitch(), rowBytes = st.tex->w * 2;
        for (int y = 0; y < st.tex->h; ++y)
            memcpy((BYTE*)m.pData + (size_t)y * m.RowPitch, src + (size_t)y * pitch, rowBytes);
        s_ctx->Unmap(st.tex->tex.Get(), 0);
    }
}

static bool EnsureBackBuffer(int w, int h)
{
    if (s_rtv && s_bbW == w && s_bbH == h) return true;
    s_rtv.Reset();
    s_ctx->OMSetRenderTargets(0, NULL, NULL);
    if (FAILED(s_swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0))) return false;
    ComPtr<ID3D11Texture2D> bb;
    if (FAILED(s_swap->GetBuffer(0, IID_PPV_ARGS(&bb))) ||
        FAILED(s_dev->CreateRenderTargetView(bb.Get(), NULL, &s_rtv)))
        return false;
    s_bbW = w; s_bbH = h;
    return true;
}

static bool UploadVertices()
{
    const UINT n = (UINT)s_verts.size();
    if (n > s_vbCap) {
        s_vb.Reset();
        s_vbCap = max(n, s_vbCap * 2);
        D3D11_BUFFER_DESC bd = { s_vbCap * (UINT)sizeof(Vertex), D3D11_USAGE_DYNAMIC,
                                 D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE };
        if (FAILED(s_dev->CreateBuffer(&bd, NULL, &s_vb))) { s_vbCap = 0; return false; }
    }
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(s_ctx->Map(s_vb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    memcpy(m.pData, s_verts.data(), n * sizeof(Vertex));
    s_ctx->Unmap(s_vb.Get(), 0);
    return true;
}

static void SetViewport(float x, float y, float w, float h)
{
    D3D11_VIEWPORT vp = { x, y, w, h, 0, 1 };
    s_ctx->RSSetViewports(1, &vp);
}

static void DrawBatches(size_t from, size_t to)
{
    for (size_t i = from; i < to; ++i) {
        const Batch& b = s_batches[i];
        s_ctx->OMSetBlendState(s_blend[b.blend].Get(), NULL, 0xFFFFFFFF);
        s_ctx->PSSetShaderResources(0, 1, b.srv.GetAddressOf());
        s_ctx->Draw(b.count, b.first);
    }
}

bool Present(const RECT& client, const RECT& dst, int w, int h, int syncInterval)
{
    s_lastVsynced = false;
    struct Clear { ~Clear() { s_verts.clear(); s_batches.clear(); s_overlayFrom = UINT_MAX; } } clearQueue;
    if (!s_dev && (!s_hwnd || !Init(s_hwnd))) return false;
    const int cw = client.right - client.left, ch = client.bottom - client.top;
    if (cw <= 0 || ch <= 0) return true;             // minimised
    if (!EnsureBackBuffer(cw, ch)) { Shutdown(); s_failed = true; return false; }

    UploadSurfaces();
    const float black[4] = { 0, 0, 0, 1 };
    s_ctx->ClearRenderTargetView(s_rtv.Get(), black);

    // the scene quad after the queue
    const UINT blit = (UINT)s_verts.size();
    const float fw = (float)w, fh = (float)h;
    s_verts.insert(s_verts.end(), {
        { 0, 0, 0, 0, White }, { fw, 0, 1, 0, White }, { 0, fh, 0, 1, White },
        { 0, fh, 0, 1, White }, { fw, 0, 1, 0, White }, { fw, fh, 1, 1, White } });

    if (w > 0 && h > 0 && EnsureScene(w, h) && UploadVertices()) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (SUCCEEDED(s_ctx->Map(s_cb.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            const float xf[4] = { 2.f / w, -2.f / h, -1.f, 1.f };
            memcpy(m.pData, xf, sizeof xf);
            s_ctx->Unmap(s_cb.Get(), 0);
        }
        const UINT stride = sizeof(Vertex), offset = 0;
        ID3D11ShaderResourceView* none = NULL;
        s_ctx->PSSetShaderResources(0, 1, &none);   // the scene is a target again
        s_ctx->IASetInputLayout(s_layout.Get());
        s_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        s_ctx->IASetVertexBuffers(0, 1, s_vb.GetAddressOf(), &stride, &offset);
        s_ctx->VSSetShader(s_vs.Get(), NULL, 0);
        s_ctx->VSSetConstantBuffers(0, 1, s_cb.GetAddressOf());
        s_ctx->PSSetShader(s_ps.Get(), NULL, 0);
        s_ctx->PSSetSamplers(0, 1, s_sampler.GetAddressOf());

        // 1. the queue at game resolution
        const size_t sceneEnd = min((size_t)s_overlayFrom, s_batches.size());
        s_ctx->OMSetRenderTargets(1, s_sceneRtv.GetAddressOf(), NULL);
        s_ctx->ClearRenderTargetView(s_sceneRtv.Get(), black);
        SetViewport(0, 0, fw, fh);
        DrawBatches(0, sceneEnd);

        // 2. scaled into the window, then the overlay
        s_ctx->OMSetRenderTargets(1, s_rtv.GetAddressOf(), NULL);
        SetViewport((float)dst.left, (float)dst.top, (float)(dst.right - dst.left), (float)(dst.bottom - dst.top));
        s_ctx->OMSetBlendState(s_blend[BLEND_OPAQUE].Get(), NULL, 0xFFFFFFFF);
        s_ctx->PSSetShaderResources(0, 1, s_scene->srv.GetAddressOf());
        s_ctx->Draw(6, blit);
        DrawBatches(sceneEnd, s_batches.size());
    } else {
        s_ctx->OMSetRenderTargets(1, s_rtv.GetAddressOf(), NULL);
    }

    HRESULT hr = s_swap->Present(syncInterval, 0);
    s_lastVsynced = syncInterval > 0 && hr == S_OK;  // not when occluded
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
        Shutdown();                                  // recreated on the next Present
    return true;
}

} // namespace Gfx
