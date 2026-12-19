// JpegLoader.h – JPEG -> 16-bit RGB565 surface via stb_image (originally Intel JPEG Library 1.5)
// (reconstruction of in Game.exe)
#pragma once
#include "SowCommon.h"
#include <vector>

SowSurface* CreateOffscreenSurface(int w, int h, const std::string& name);

// Loads a .jpg into a new offscreen surface in the current pixel format (555/565).
// Returns NULL on failure. outW/outH receive the image size.
SowSurface* LoadJpegToSurface(const std::string& file, int* outW, int* outH);

// Loads a picture by its original name (data\pictures\X.srf) as a .jpg from OpenSOWData.
SowSurface* LoadSrfToSurface(const std::string& file, int* outW, int* outH);

// Same picture as 32-bit BGRA (level terrain); false + error box on failure
bool LoadSrfBgra(const std::string& file, std::vector<DWORD>& px, int& w, int& h);

// Decodes a JPEG in memory to 32-bit BGRA, no error box (custom levels, level editor)
bool DecodeJpegBgra(const BYTE* bytes, int size, std::vector<DWORD>& px, int& w, int& h);

// Converts one 24-bit BGR pixel into the screen's 16-bit format.
inline WORD PackRGB16(BYTE b, BYTE g, BYTE r, int pixelFormat)
{
    if (pixelFormat == 1)   // 555
        return (WORD)(((r & 0xF8) << 7) | ((g & 0xF8) << 2) | (b >> 3));
    return (WORD)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));   // 565
}
