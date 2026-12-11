// SowCommon.h
// Common includes and declarations for the State of War reconstruction.
// Addresses in comments refer to the original Game.exe (see Decompiled/SOW_Addresses.h).
#pragma once

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "Platform.h"                    // SDL3 + windows.h (Windows) or Win32 type names
#include <string>
#include <vector>
#include <stdexcept>
#include "Surface.h"                     // 16-bit software surfaces (replace DirectDraw)
struct SowFont;                          // Font.h (TrueType, replaces GDI fonts)
#include "KeyCodes.h"                    // DIK_* scan codes for g_keys[] (Input.cpp)
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <sys/stat.h>
#include <cstring>
#include <cstdarg>
#include <ctime>
#include <algorithm>

// ---------------------------------------------------------------------------
// Launch options (NOT in the original game; added for development/testing)
//   -window      run in a captioned window (default)
//   -fullscreen  same as -fullwindow (the old 640x480x16 exclusive mode is gone with DirectDraw)
//   -nolauncher  skip the launcher dialog (acts as if "SPUSTIT HRU" was clicked)
//   -frames N    quit automatically after N frames
//   -shot F.bmp  with -frames: save the last frame to a 24-bit BMP
//   -mouse X Y   windowed: pretend the cursor is at (X, Y) (for testing hover)
//   -click N X Y windowed: move the cursor to (X, Y) and click on frame N (repeatable, max 16)
//   -fullwindow  borderless window covering the monitor (no display mode change)
// ---------------------------------------------------------------------------
struct SowOptions
{
    bool windowed    = false;    // always true now (kept: input code still branches on it)
    bool borderless  = true;   // borderless window covering the monitor, image scaled (Vulkan)
    int  displayMode = -1;      // -window / -fullwindow / -fullscreen override the saved mode
    int  quitAfter   = 0;
    const char* shotPath = nullptr;
    int  mouseX = -1, mouseY = -1;
    struct Click { int frame, x, y; } clicks[16];
    int  numClicks = 0;
};
extern SowOptions g_opt;

// Simple log to OpenSOWData\clientLog.txt (NOT in the original).
void SowLog(const char* fmt, ...);

// printf into a std::string
std::string StrFormat(const char* fmt, ...);
// MessageBox owned by the game window
int SowMessageBox(const char* text, UINT type = MB_OK);

// NOT original: everything lives in OpenSOWData\ (g_strCDRoot): user files in the root,
// assets in the datasets (Datasets.h).
#define SOW_DATA_MARKER "Stock_DS/generic.file"   // marks a built OpenSOWData folder
std::string SowSaveGameDir();       // OpenSOWData\SaveGame\ (savegame_NN.*), created on demand
std::string SowIniPath();           // OpenSOWData\playerSettings.cfg (INI)
std::string SowCampaignSavePath();  // OpenSOWData\campaignSave.cfg
std::string SowOriginalDataRoot();  // folder holding the original Data\ (Build assets only), or empty

// ---------------------------------------------------------------------------
// Error helpers. All return false so callers can write `return GfxError(...)`.
// ---------------------------------------------------------------------------
bool FatalError(const std::string& msg);
bool GfxError(const std::string& msg, HRESULT hr);

bool RequestQuit();
void ResetGameTimer();
void ResetTicks();
void UpdateTicks();
void StepTicks(int n);              // advances the tick ring and game clock by n ticks
bool FileExists(const std::string& p);
class SowArchive;                   // SaveArchive.h
bool ReadFileBytes(const std::string& path, std::vector<BYTE>& out);
bool WriteFileBytes(const std::string& path, const void* data, size_t n);

// Game state machine
void SetGameState(int s);
int  GetGameState();
