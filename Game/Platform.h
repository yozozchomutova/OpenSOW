// Platform.h - OS layer: SDL3 for windowing, input, audio, files and threads.
// Windows still includes windows.h for the D3D11 renderer, GDI text, WIC and Media Foundation.
// Other systems get the plain Win32 type names the game code uses (BYTE, RECT, ...).
#pragma once

#include <SDL3/SDL.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#else
#include <cstdint>
#include <strings.h>

typedef uint8_t  BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef int32_t  LONG;
typedef int16_t  SHORT;
typedef uint16_t USHORT;
typedef uint32_t UINT32;
typedef unsigned int UINT;
typedef int      BOOL;
typedef int64_t  LONGLONG;
typedef int32_t  HRESULT;
typedef DWORD    COLORREF;
typedef void*    HANDLE;

#define TRUE  1
#define FALSE 0
#define MAX_PATH 260
#define S_OK          ((HRESULT)0)
#define E_FAIL        ((HRESULT)0x80004005L)
#define E_OUTOFMEMORY ((HRESULT)0x8007000EL)
#define SUCCEEDED(hr) ((HRESULT)(hr) >= 0)
#define FAILED(hr)    ((HRESULT)(hr) < 0)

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

using std::min;
using std::max;

inline int MulDiv(int a, int b, int c) { return c ? (int)((long long)a * b / c) : -1; }
inline void ZeroMemory(void* p, size_t n) { memset(p, 0, n); }
inline void SetRect(RECT* r, int l, int t, int ri, int b) { r->left = l; r->top = t; r->right = ri; r->bottom = b; }
inline void OffsetRect(RECT* r, int dx, int dy) { r->left += dx; r->right += dx; r->top += dy; r->bottom += dy; }
inline BOOL IsRectEmpty(const RECT* r) { return r->right <= r->left || r->bottom <= r->top; }
inline BOOL EqualRect(const RECT* a, const RECT* b) { return !memcmp(a, b, sizeof *a); }
inline BOOL PtInRect(const RECT* r, POINT p) { return p.x >= r->left && p.x < r->right && p.y >= r->top && p.y < r->bottom; }
#define _stricmp   strcasecmp
#define _strnicmp  strncasecmp
#define _snprintf  snprintf
#define _vsnprintf vsnprintf
#endif

// ---------------------------------------------------------------------------
// Files. Paths may use '\' (game style); converted for the OS.
// ---------------------------------------------------------------------------
std::string SowNativePath(const std::string& p);
bool SowIsFile(const std::string& p);
bool SowIsDir(const std::string& p);
bool SowMakeDirs(const std::string& dir);          // with parents; true if it exists afterwards
bool SowRemoveFile(const std::string& p);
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
// Message box with MB_* flags, returns IDOK / IDCANCEL / IDYES / IDNO
int SowShowMessageBox(SDL_Window* parent, const char* title, const char* text, UINT type);
