// ServerSdl.cpp - the few SDL3 functions the game code calls on the dedicated server, without the SDL library.
// Files: std::filesystem (paths are UTF-8, like SDL). Windows, input and dialogs: none on the server.
#include <SDL3/SDL.h>
#include <chrono>
#include <cctype>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#include <strings.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace fs = std::filesystem;

static std::string s_error;
static const auto  s_start = std::chrono::steady_clock::now();

static fs::path U8(const char* p) { return fs::u8path(p ? p : ""); }

static std::string FromPath(const fs::path& p)
{
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

static char* Dup(const std::string& s)
{
    char* r = (char*)malloc(s.size() + 1);
    if (r) memcpy(r, s.c_str(), s.size() + 1);
    return r;
}

// Wildcards * and ?
static bool Match(const char* pat, const char* s, bool nocase)
{
    for (; *pat; ++pat, ++s) {
        if (*pat == '*') {
            for (const char* t = s;; ++t) {
                if (Match(pat + 1, t, nocase)) return true;
                if (!*t) return false;
            }
        }
        if (!*s) return false;
        if (*pat != '?' && (nocase ? tolower((unsigned char)*pat) != tolower((unsigned char)*s) : *pat != *s)) return false;
    }
    return !*s;
}

extern "C" {

// ---- init, errors, time ----
bool SDLCALL SDL_Init(SDL_InitFlags) { return true; }
void SDLCALL SDL_Quit(void) {}
bool SDLCALL SDL_SetAppMetadata(const char*, const char*, const char*) { return true; }
bool SDLCALL SDL_SetHint(const char*, const char*) { return true; }
int  SDLCALL SDL_GetVersion(void) { return SDL_VERSION; }
const char* SDLCALL SDL_GetError(void) { return s_error.c_str(); }
Uint64 SDLCALL SDL_GetTicksNS(void)
{
    return (Uint64)std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - s_start).count();
}
Uint64 SDLCALL SDL_GetTicks(void) { return SDL_GetTicksNS() / 1000000ull; }
void SDLCALL SDL_Delay(Uint32 ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
void SDLCALL SDL_DelayNS(Uint64 ns) { std::this_thread::sleep_for(std::chrono::nanoseconds(ns)); }

// ---- C library ----
void SDLCALL SDL_free(void* mem) { free(mem); }
int  SDLCALL SDL_tolower(int x) { return (x >= 'A' && x <= 'Z') ? x + 32 : x; }
int  SDLCALL SDL_strcasecmp(const char* a, const char* b)
{
#ifdef _WIN32
    return _stricmp(a, b);
#else
    return strcasecmp(a, b);
#endif
}
int SDLCALL SDL_snprintf(char* text, size_t maxlen, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(text, maxlen, fmt, ap);
    va_end(ap);
    return n;
}
int SDLCALL SDL_sscanf(const char* text, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int n = vsscanf(text, fmt, ap);
    va_end(ap);
    return n;
}

// ---- files ----
bool SDLCALL SDL_GetPathInfo(const char* path, SDL_PathInfo* info)
{
    std::error_code ec;
    const fs::file_status st = fs::status(U8(path), ec);
    if (ec || !fs::exists(st)) return false;
    if (info) {
        memset(info, 0, sizeof *info);
        if (fs::is_regular_file(st)) {
            info->type = SDL_PATHTYPE_FILE;
            info->size = (Uint64)fs::file_size(U8(path), ec);
        } else {
            info->type = fs::is_directory(st) ? SDL_PATHTYPE_DIRECTORY : SDL_PATHTYPE_OTHER;
        }
    }
    return true;
}

bool SDLCALL SDL_CreateDirectory(const char* path)
{
    std::error_code ec;
    fs::create_directories(U8(path), ec);
    return fs::is_directory(U8(path), ec);
}

bool SDLCALL SDL_RemovePath(const char* path)
{
    std::error_code ec;
    return fs::remove(U8(path), ec);
}

bool SDLCALL SDL_CopyFile(const char* oldpath, const char* newpath)
{
    std::error_code ec;
    return fs::copy_file(U8(oldpath), U8(newpath), fs::copy_options::overwrite_existing, ec);
}

// One block: the name pointers, a null, then the names (one SDL_free)
char** SDLCALL SDL_GlobDirectory(const char* path, const char* pattern, SDL_GlobFlags flags, int* count)
{
    std::vector<std::string> names;
    std::error_code ec;
    for (fs::directory_iterator it(U8(path), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = FromPath(it->path().filename());
        if (!pattern || Match(pattern, n.c_str(), (flags & SDL_GLOB_CASEINSENSITIVE) != 0)) names.push_back(n);
    }
    size_t bytes = (names.size() + 1) * sizeof(char*);
    for (const std::string& n : names) bytes += n.size() + 1;
    char** out = (char**)malloc(bytes);
    if (!out) return nullptr;
    char* str = (char*)(out + names.size() + 1);
    for (size_t i = 0; i < names.size(); ++i) {
        out[i] = str;
        memcpy(str, names[i].c_str(), names[i].size() + 1);
        str += names[i].size() + 1;
    }
    out[names.size()] = nullptr;
    if (count) *count = (int)names.size();
    return out;
}

const char* SDLCALL SDL_GetBasePath(void)
{
    static std::string s_base;
    if (s_base.empty()) {
        fs::path exe;
#if defined(_WIN32)
        wchar_t buf[4096];
        const DWORD n = GetModuleFileNameW(NULL, buf, 4096);
        if (n > 0 && n < 4096) exe = fs::path(std::wstring(buf, n));
#elif defined(__APPLE__)
        char buf[4096];
        uint32_t size = sizeof buf;
        if (_NSGetExecutablePath(buf, &size) == 0) exe = fs::path(buf);
#else
        std::error_code ec;
        exe = fs::read_symlink("/proc/self/exe", ec);
#endif
        if (exe.empty()) return nullptr;
        s_base = FromPath(exe.parent_path());
        if (s_base.empty() || (s_base.back() != '/' && s_base.back() != '\\')) s_base += (char)fs::path::preferred_separator;
    }
    return s_base.c_str();
}

char* SDLCALL SDL_GetCurrentDirectory(void)
{
    std::error_code ec;
    std::string d = FromPath(fs::current_path(ec));
    if (ec) return nullptr;
    if (d.empty() || (d.back() != '/' && d.back() != '\\')) d += (char)fs::path::preferred_separator;
    return Dup(d);
}

// ---- mod libraries ----
SDL_SharedObject* SDLCALL SDL_LoadObject(const char* sofile)
{
#ifdef _WIN32
    HMODULE h = LoadLibraryW(U8(sofile).wstring().c_str());
    if (!h) s_error = "LoadLibrary failed (" + std::to_string(GetLastError()) + ")";
    return (SDL_SharedObject*)h;
#else
    void* h = dlopen(sofile, RTLD_NOW | RTLD_LOCAL);
    if (!h) s_error = dlerror();
    return (SDL_SharedObject*)h;
#endif
}

SDL_FunctionPointer SDLCALL SDL_LoadFunction(SDL_SharedObject* handle, const char* name)
{
#ifdef _WIN32
    return (SDL_FunctionPointer)GetProcAddress((HMODULE)handle, name);
#else
    return (SDL_FunctionPointer)dlsym(handle, name);
#endif
}

void SDLCALL SDL_UnloadObject(SDL_SharedObject* handle)
{
    if (!handle) return;
#ifdef _WIN32
    FreeLibrary((HMODULE)handle);
#else
    dlclose(handle);
#endif
}

// ---- no window, events, cursor, dialogs or browser on the server ----
bool SDLCALL SDL_OpenURL(const char*) { return false; }
bool SDLCALL SDL_ShowMessageBox(const SDL_MessageBoxData*, int*) { return false; }
bool SDLCALL SDL_CursorVisible(void) { return false; }
bool SDLCALL SDL_ShowCursor(void) { return true; }
bool SDLCALL SDL_HideCursor(void) { return true; }
SDL_WindowFlags SDLCALL SDL_GetWindowFlags(SDL_Window*) { return 0; }
bool SDLCALL SDL_PollEvent(SDL_Event*) { return false; }
bool SDLCALL SDL_WaitEvent(SDL_Event*) { return false; }
bool SDLCALL SDL_PushEvent(SDL_Event*) { return false; }
void SDLCALL SDL_PumpEvents(void) {}
void SDLCALL SDL_ShowOpenFileDialog(SDL_DialogFileCallback, void*, SDL_Window*, const SDL_DialogFileFilter*, int, const char*, bool) {}
void SDLCALL SDL_ShowSaveFileDialog(SDL_DialogFileCallback, void*, SDL_Window*, const SDL_DialogFileFilter*, int, const char*) {}

} // extern "C"
