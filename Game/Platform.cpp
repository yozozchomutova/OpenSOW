// Platform.cpp - see Platform.h
#define _CRT_SECURE_NO_WARNINGS
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>                                 // before Platform.h (same type names)
#endif
#include "Platform.h"
#ifndef _WIN32
#include <unistd.h>
#include <sys/statvfs.h>
#include <dirent.h>
#include <strings.h>
#endif

std::string SowNativePath(const std::string& p)
{
#ifdef _WIN32
    return p;
#else
    std::string s = p;
    std::replace(s.begin(), s.end(), '\\', '/');
    if (s.empty() || access(s.c_str(), F_OK) == 0) return s;
    // case-insensitive like Windows: match each missing part in its folder
    std::string out = s[0] == '/' ? "/" : "";
    size_t i = s[0] == '/' ? 1 : 0;
    while (i <= s.size()) {
        size_t j = s.find('/', i);
        if (j == std::string::npos) j = s.size();
        std::string part = s.substr(i, j - i);
        if (!part.empty()) {
            std::string cand = out + part;
            if (access(cand.c_str(), F_OK) != 0) {
                if (DIR* d = opendir(out.empty() ? "." : out.c_str())) {
                    while (dirent* e = readdir(d))
                        if (!strcasecmp(e->d_name, part.c_str())) { cand = out + e->d_name; break; }
                    closedir(d);
                }
            }
            out = cand;
            if (j < s.size()) out += '/';
        }
        i = j + 1;
    }
    return out;
#endif
}

FILE* SowFopen(const std::string& p, const char* mode)
{
    return fopen(SowNativePath(p).c_str(), mode);
}

static bool PathType(const std::string& p, SDL_PathType type)
{
    SDL_PathInfo info;
    return !p.empty() && SDL_GetPathInfo(SowNativePath(p).c_str(), &info) && info.type == type;
}

bool SowIsFile(const std::string& p) { return PathType(p, SDL_PATHTYPE_FILE); }
bool SowIsDir(const std::string& p)  { return PathType(p, SDL_PATHTYPE_DIRECTORY); }

bool SowMakeDirs(const std::string& dir)
{
    if (dir.empty() || SowIsDir(dir)) return true;
    return SDL_CreateDirectory(SowNativePath(dir).c_str()) || SowIsDir(dir);
}

bool SowRemoveFile(const std::string& p) { return SDL_RemovePath(SowNativePath(p).c_str()); }

bool SowRemoveTree(const std::string& dir)
{
    if (!SowIsDir(dir) || SowRemoveFile(dir)) return true;   // empty folder, or a link (its target stays)
    for (const std::string& d : SowListDir(dir, true)) SowRemoveTree(dir + "/" + d);
    for (const std::string& f : SowListDir(dir, false)) SowRemoveFile(dir + "/" + f);
    return SowRemoveFile(dir);
}

bool SowCopyFile(const std::string& src, const std::string& dst)
{
    return SDL_CopyFile(SowNativePath(src).c_str(), SowNativePath(dst).c_str());
}

std::vector<std::string> SowListDir(const std::string& dir, bool dirs, const char* pattern)
{
    std::vector<std::string> out;
    std::string base = SowNativePath(dir);
    int count = 0;
    char** names = SDL_GlobDirectory(base.c_str(), pattern, SDL_GLOB_CASEINSENSITIVE, &count);
    if (!names) return out;
    if (!base.empty() && base.back() != '/' && base.back() != '\\') base += '/';
    for (int i = 0; i < count; ++i) {
        if (!strcmp(names[i], ".") || !strcmp(names[i], "..")) continue;
        if (PathType(base + names[i], dirs ? SDL_PATHTYPE_DIRECTORY : SDL_PATHTYPE_FILE)) out.push_back(names[i]);
    }
    SDL_free(names);
    return out;
}

std::string SowExeDir()
{
    std::string d = SDL_GetBasePath() ? SDL_GetBasePath() : "";
    while (!d.empty() && (d.back() == '\\' || d.back() == '/')) d.pop_back();
    return d;
}

std::string SowCurrentDir()
{
    char* cwd = SDL_GetCurrentDirectory();
    std::string d = cwd ? cwd : "";
    SDL_free(cwd);
    while (!d.empty() && (d.back() == '\\' || d.back() == '/')) d.pop_back();
    return d;
}

bool SowSetCurrentDir(const std::string& dir)
{
#ifdef _WIN32
    return SetCurrentDirectoryA(dir.c_str()) != FALSE;
#else
    return chdir(SowNativePath(dir).c_str()) == 0;
#endif
}

bool SowOpenUrl(const char* url) { return SDL_OpenURL(url); }

// Windows-1250: upper case letter -> lower case, 0 = none
static BYTE LowerOf(BYTE c)
{
    if (c >= 'A' && c <= 'Z') return (BYTE)(c + 32);
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x8A && c <= 0x8F && c != 0x8B)) return (BYTE)(c + (c >= 0xC0 ? 0x20 : 0x10));
    switch (c) { case 0xA3: return 0xB3; case 0xA5: return 0xB9; case 0xAA: return 0xBA; case 0xAF: return 0xBF; case 0xBC: return 0xBE; }
    return 0;
}

char* SowStrLower(char* s)
{
    for (char* p = s; p && *p; ++p)
        if (BYTE l = LowerOf((BYTE)*p)) *p = (char)l;
    return s;
}

char* SowStrUpper(char* s)
{
    for (char* p = s; p && *p; ++p)
        for (int c = 0x41; c < 0x100; ++c)
            if (LowerOf((BYTE)c) == (BYTE)*p) { *p = (char)c; break; }
    return s;
}

DWORD SowFreeDiskKB(const std::string& path)
{
    unsigned long long avail = 0;
#ifdef _WIN32
    ULARGE_INTEGER a;
    if (!GetDiskFreeSpaceExA(path.empty() ? NULL : path.c_str(), &a, NULL, NULL)) return 0xFFFFFFFF;
    avail = a.QuadPart;
#else
    struct statvfs st;
    if (statvfs(SowNativePath(path.empty() ? "." : path).c_str(), &st) != 0) return 0xFFFFFFFF;
    avail = (unsigned long long)st.f_bavail * st.f_frsize;
#endif
    const unsigned long long kb = avail / 1024;
    return kb > 0xFFFFFFFF ? 0xFFFFFFFF : (DWORD)kb;
}

void SowDebugOutput(const char* text)
{
#ifdef _WIN32
    OutputDebugStringA(text);
#else
    fputs(text, stderr);
#endif
}

int SowShowMessageBox(SDL_Window* parent, const char* title, const char* text, UINT type)
{
    SDL_MessageBoxButtonData buttons[3] = {};
    int n = 0;
    const SDL_MessageBoxButtonFlags enter = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
    const SDL_MessageBoxButtonFlags esc = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
    switch (type & MB_TYPEMASK) {
    case MB_OKCANCEL:
        buttons[n++] = { enter, IDOK, "OK" };
        buttons[n++] = { esc, IDCANCEL, "Cancel" };
        break;
    case MB_YESNO:
        buttons[n++] = { enter, IDYES, "Yes" };
        buttons[n++] = { esc, IDNO, "No" };
        break;
    case MB_YESNOCANCEL:
        buttons[n++] = { enter, IDYES, "Yes" };
        buttons[n++] = { 0, IDNO, "No" };
        buttons[n++] = { esc, IDCANCEL, "Cancel" };
        break;
    default:
        buttons[n++] = { enter | esc, IDOK, "OK" };
        break;
    }
    SDL_MessageBoxFlags flags = SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
    switch (type & MB_ICONMASK) {
    case MB_ICONERROR:       flags |= SDL_MESSAGEBOX_ERROR; break;
    case MB_ICONEXCLAMATION: flags |= SDL_MESSAGEBOX_WARNING; break;
    default:                 flags |= SDL_MESSAGEBOX_INFORMATION; break;
    }
    const SDL_MessageBoxData data = { flags, parent, title, text, n, buttons, NULL };
    const bool cursorHidden = !SDL_CursorVisible();
    if (cursorHidden) SDL_ShowCursor();              // the game hides the OS cursor
    int pressed = -1;
    const bool ok = SDL_ShowMessageBox(&data, &pressed);
    if (cursorHidden) SDL_HideCursor();
    if (!ok || pressed < 0) return (type & MB_TYPEMASK) == MB_YESNO ? IDNO : IDCANCEL;
    return pressed;
}
