// Platform.h - OS layer: SDL3 for windowing, input, audio, files and threads.
// No windows.h: the game code only uses the Win32 type names below (BYTE, RECT, ...).
#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cstring>
#include <cstdio>

#include <cstdint>
#ifndef _WIN32
#include <strings.h>
#endif

// Win32 type names used by the ported code. Same types as windows.h on Windows, so a
// file that needs windows.h (Platform.cpp, Net.cpp) can include it first.
typedef unsigned char  BYTE;
typedef unsigned short WORD;
typedef short          SHORT;
typedef unsigned short USHORT;
typedef unsigned int   UINT;
typedef unsigned int   UINT32;
typedef int            BOOL;
typedef long long      LONGLONG;
typedef void*          HANDLE;
#ifdef _WIN32
typedef unsigned long  DWORD;
typedef long           LONG;
typedef long           HRESULT;
#else
typedef uint32_t       DWORD;
typedef int32_t        LONG;
typedef int32_t        HRESULT;
#endif
typedef DWORD          COLORREF;

#ifndef _WINDEF_                                     // not when windows.h came first
#define TRUE  1
#define FALSE 0
#define MAX_PATH 260
#define S_OK          ((HRESULT)0)
#define E_FAIL        ((HRESULT)0x80004005L)
#define E_OUTOFMEMORY ((HRESULT)0x8007000EL)
#define E_INVALIDARG  ((HRESULT)0x80070057L)
#define SUCCEEDED(hr) ((HRESULT)(hr) >= 0)
#define FAILED(hr)    ((HRESULT)(hr) < 0)
#define MAKEFOURCC(a, b, c, d) ((DWORD)(BYTE)(a) | ((DWORD)(BYTE)(b) << 8) | ((DWORD)(BYTE)(c) << 16) | ((DWORD)(BYTE)(d) << 24))

struct RECT  { LONG left, top, right, bottom; };
struct POINT { LONG x, y; };
struct SIZE  { LONG cx, cy; };

#define RGB(r, g, b) ((COLORREF)(((BYTE)(r)) | ((DWORD)(BYTE)(g) << 8) | ((DWORD)(BYTE)(b) << 16)))
#define GetRValue(c) ((BYTE)(c))
#define GetGValue(c) ((BYTE)((c) >> 8))
#define GetBValue(c) ((BYTE)((c) >> 16))

// MessageBox flags / results (SowMessageBox)
#define MB_OK              0x00
#define MB_OKCANCEL        0x01
#define MB_YESNOCANCEL     0x03
#define MB_YESNO           0x04
#define MB_ICONERROR       0x10
#define MB_ICONQUESTION    0x20
#define MB_ICONEXCLAMATION 0x30
#define MB_ICONINFORMATION 0x40
#define MB_TYPEMASK        0x0F
#define MB_ICONMASK        0xF0
#define IDOK     1
#define IDCANCEL 2
#define IDYES    6
#define IDNO     7

// Text alignment (Font_DrawText, Gfx::Text)
#define DT_TOP          0x00
#define DT_LEFT         0x00
#define DT_CENTER       0x01
#define DT_RIGHT        0x02
#define DT_VCENTER      0x04
#define DT_BOTTOM       0x08
#define DT_SINGLELINE   0x20
#define DT_END_ELLIPSIS 0x8000

inline int MulDiv(int a, int b, int c) { return c ? (int)((long long)a * b / c) : -1; }
inline void ZeroMemory(void* p, size_t n) { memset(p, 0, n); }
inline void SetRect(RECT* r, int l, int t, int ri, int b) { r->left = l; r->top = t; r->right = ri; r->bottom = b; }
inline void OffsetRect(RECT* r, int dx, int dy) { r->left += dx; r->right += dx; r->top += dy; r->bottom += dy; }
inline BOOL IsRectEmpty(const RECT* r) { return r->right <= r->left || r->bottom <= r->top; }
inline BOOL EqualRect(const RECT* a, const RECT* b) { return !memcmp(a, b, sizeof *a); }
inline BOOL PtInRect(const RECT* r, POINT p) { return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom; }
inline void SetRectEmpty(RECT* r) { r->left = r->top = r->right = r->bottom = 0; }
#endif // _WINDEF_

using std::min;
using std::max;

#ifndef _WIN32
#define _stricmp   strcasecmp
#define _strnicmp  strncasecmp
#define _snprintf  snprintf
#define _vsnprintf vsnprintf
#endif

// ---------------------------------------------------------------------------
// Files. Paths may use '\' (game style); converted for the OS.
// ---------------------------------------------------------------------------
std::string SowNativePath(const std::string& p);
FILE* SowFopen(const std::string& p, const char* mode);   // fopen with SowNativePath
bool SowIsFile(const std::string& p);
bool SowIsDir(const std::string& p);
bool SowMakeDirs(const std::string& dir);          // with parents; true if it exists afterwards
bool SowRemoveFile(const std::string& p);
bool SowRemoveTree(const std::string& dir);         // folder with everything in it; true if it is gone
bool SowCopyFile(const std::string& src, const std::string& dst);   // overwrites
// Names in dir (no "." / ".."); dirs = folders instead of files; pattern like "*.wav" (case-insensitive)
std::vector<std::string> SowListDir(const std::string& dir, bool dirs, const char* pattern = "*");
std::string SowExeDir();                           // without trailing separator
std::string SowCurrentDir();
bool SowSetCurrentDir(const std::string& dir);

// ---------------------------------------------------------------------------
// Misc
// ---------------------------------------------------------------------------
bool SowOpenUrl(const char* url);
// In place, Windows-1250 aware (was CharLowerA / CharUpperA)
char* SowStrLower(char* s);
char* SowStrUpper(char* s);
// Free space of the drive holding `path`, in KB (0xFFFFFFFF = unknown or more)
DWORD SowFreeDiskKB(const std::string& path);
void SowDebugOutput(const char* text);             // debugger output (Windows), stderr elsewhere
// Message box with MB_* flags, returns IDOK / IDCANCEL / IDYES / IDNO
int SowShowMessageBox(SDL_Window* parent, const char* title, const char* text, UINT type);
