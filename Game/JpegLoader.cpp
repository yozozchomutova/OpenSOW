// JpegLoader.cpp – offscreen surfaces and JPEG loading.
#include "JpegLoader.h"
#include "OpenData.h"
#include "SowGlobals.h"
#include "stb/stb_image.h"

// ===========================================================================
// CreateOffscreenSurface(w, h, name) – was a DirectDraw offscreen
//  surface in system or video memory; now a system-memory RGB565 SowSurface.
// ===========================================================================
SowSurface* CreateOffscreenSurface(int w, int h, const std::string& name)
{
    SowSurface* s = SowSurface::Create(w, h, name.c_str());
    if (!s) GfxError("Cannot create " + name + " offscreen surface", E_OUTOFMEMORY);
    return s;
}

// ===========================================================================
// JPEG -> surface (shared by .jpg and .srf)
//  The original used the Intel JPEG Library 1.5 (ijl15.dll). The port decodes
//  with stb_image into 24-bit RGB and converts it to the 16-bit surface the same way.
//  `bytes` != NULL: decode from memory, else from `file`.
// ===========================================================================
static BYTE* DecodeRgb24(const std::string& file, const BYTE* bytes, int size, int* pw, int* ph)
{
    int n = 0;
    *pw = *ph = 0;
    if (bytes) return stbi_load_from_memory(bytes, size, pw, ph, &n, 3);
    std::vector<BYTE> data;
    if (!ReadFileBytes(file, data) || data.empty()) return NULL;
    return stbi_load_from_memory(data.data(), (int)data.size(), pw, ph, &n, 3);
}

SowSurface* LoadJpegToSurface(const std::string& file, int* outW, int* outH)
{
    int w = 0, h = 0;
    BYTE* rgb = DecodeRgb24(file, NULL, 0, &w, &h);
    if (!rgb) {
        FatalError(StrFormat("Cannot decode JPEG: %s (%s)", file.c_str(), stbi_failure_reason()));
        return NULL;
    }
    if (outW) *outW = w;
    if (outH) *outH = h;

    SowSurface* surf = CreateOffscreenSurface(w, h, file);
    if (surf) {
        SurfaceDesc sd = {};
        if (surf->Lock(&sd)) {
            for (int y = 0; y < h; ++y) {
                WORD* dst = (WORD*)((BYTE*)sd.lpSurface + y * sd.lPitch);
                const BYTE* src = rgb + (size_t)y * w * 3;
                for (int x = 0; x < w; ++x, src += 3)
                    dst[x] = PackRGB16(src[2], src[1], src[0], g_pixelFormat);
            }
            surf->Unlock();
        }
    }
    stbi_image_free(rgb);
    return surf;
}

// Frees rgb; false if it is null
static bool Rgb24ToBgra(BYTE* rgb, std::vector<DWORD>& px, int w, int h)
{
    if (!rgb) return false;
    px.resize((size_t)w * h);
    const BYTE* src = rgb;
    for (size_t i = 0; i < px.size(); ++i, src += 3)
        px[i] = 0xFF000000u | ((DWORD)src[0] << 16) | ((DWORD)src[1] << 8) | src[2];
    stbi_image_free(rgb);
    return true;
}

bool DecodeJpegBgra(const BYTE* bytes, int size, std::vector<DWORD>& px, int& w, int& h)
{
    BYTE* rgb = DecodeRgb24("", bytes, size, &w, &h);   // sets w, h: before the next call
    return Rgb24ToBgra(rgb, px, w, h);
}

// ===========================================================================
// LoadSrfToSurface – the original decoded the scrambled .srf JPEGs
//  from Data\. NOT original: pictures come only from OpenSOWData
//  as plain .jpg files (see ResolveDataPath).
// ===========================================================================
static bool FindSrf(const std::string& fileIn, std::string& file)
{
    file = ResolveDataPath(fileIn);
    if (IsOpenJpeg(file) && FileExists(file)) return true;
    FatalError("The data file could not be opened: " + file);
    return false;
}

SowSurface* LoadSrfToSurface(const std::string& fileIn, int* outW, int* outH)
{
    std::string file;
    return FindSrf(fileIn, file) ? LoadJpegToSurface(file, outW, outH) : NULL;
}

bool LoadSrfBgra(const std::string& fileIn, std::vector<DWORD>& px, int& w, int& h)
{
    std::string file;
    if (!FindSrf(fileIn, file)) return false;
    BYTE* rgb = DecodeRgb24(file, NULL, 0, &w, &h);
    if (Rgb24ToBgra(rgb, px, w, h)) return true;
    FatalError(StrFormat("Cannot decode JPEG: %s (%s)", file.c_str(), stbi_failure_reason()));
    return false;
}
