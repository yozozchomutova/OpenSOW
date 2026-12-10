// Platform.cpp - see Platform.h
#include "Platform.h"
#ifndef _WIN32
#include <unistd.h>
#endif

std::string SowNativePath(const std::string& p)
{
#ifdef _WIN32
    return p;
#else
    std::string s = p;
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
#endif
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
