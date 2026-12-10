// Ini.cpp - see Ini.h
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "Ini.h"
#include "Platform.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

static std::string Trim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

static bool SameName(const std::string& a, const char* b) { return !SDL_strcasecmp(a.c_str(), b); }

static std::vector<std::string> ReadLines(const std::string& file)
{
    std::vector<std::string> lines;
    FILE* f = fopen(SowNativePath(file).c_str(), "rb");
    if (!f) return lines;
    std::string cur;
    for (int c; (c = fgetc(f)) != EOF;) {
        if (c == '\n') { lines.push_back(cur); cur.clear(); }
        else if (c != '\r') cur += (char)c;
    }
    if (!cur.empty()) lines.push_back(cur);
    fclose(f);
    return lines;
}

// "[name]" -> name, else empty
static std::string SectionName(const std::string& line)
{
    const std::string t = Trim(line);
    if (t.size() < 2 || t[0] != '[') return std::string();
    const size_t e = t.find(']');
    return e == std::string::npos ? std::string() : Trim(t.substr(1, e - 1));
}

// "key=value" -> key / value; false for comments and other lines
static bool SplitKey(const std::string& line, std::string& key, std::string& value)
{
    const std::string t = Trim(line);
    if (t.empty() || t[0] == ';' || t[0] == '[') return false;
    const size_t eq = t.find('=');
    if (eq == std::string::npos) return false;
    key = Trim(t.substr(0, eq));
    value = Trim(t.substr(eq + 1));
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
    return true;
}

std::string IniGetString(const std::string& file, const char* section, const char* key, const char* def)
{
    bool in = false;
    for (const std::string& line : ReadLines(file)) {
        const std::string sec = SectionName(line);
        if (!sec.empty()) { in = SameName(sec, section); continue; }
        std::string k, v;
        if (in && SplitKey(line, k, v) && SameName(k, key)) return v;
    }
    return def ? def : "";
}

int IniGetInt(const std::string& file, const char* section, const char* key, int def)
{
    const std::string v = IniGetString(file, section, key, "");
    if (v.empty()) return def;
    char* end = nullptr;
    const long n = strtol(v.c_str(), &end, 10);
    return end == v.c_str() ? def : (int)n;
}

bool IniSetString(const std::string& file, const char* section, const char* key, const char* value)
{
    std::vector<std::string> lines = ReadLines(file);
    const std::string entry = std::string(key) + "=" + (value ? value : "");
    int secLine = -1, lastInSec = -1;
    bool done = false;
    for (int i = 0; i < (int)lines.size() && !done; ++i) {
        const std::string sec = SectionName(lines[i]);
        if (!sec.empty()) {
            if (secLine >= 0) break;                    // past our section
            if (SameName(sec, section)) secLine = lastInSec = i;
            continue;
        }
        if (secLine < 0) continue;
        std::string k, v;
        if (SplitKey(lines[i], k, v) && SameName(k, key)) { lines[i] = entry; done = true; }
        else if (!Trim(lines[i]).empty()) lastInSec = i;
    }
    if (!done) {
        if (secLine < 0) {
            if (!lines.empty() && !Trim(lines.back()).empty()) lines.push_back("");
            lines.push_back("[" + std::string(section) + "]");
            lines.push_back(entry);
        } else lines.insert(lines.begin() + lastInSec + 1, entry);
    }
    FILE* f = fopen(SowNativePath(file).c_str(), "wb");
    if (!f) return false;
    for (const std::string& l : lines) fprintf(f, "%s\r\n", l.c_str());
    return fclose(f) == 0;
}

bool IniSetInt(const std::string& file, const char* section, const char* key, int value)
{
    char buf[16];
    SDL_snprintf(buf, sizeof buf, "%d", value);
    return IniSetString(file, section, key, buf);
}
