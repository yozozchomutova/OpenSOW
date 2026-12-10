// Ini.h - portable INI files (replaces Get/WritePrivateProfileString).
// Same format: [Section], key=value, ';' comments; section and key names ignore case.
#pragma once
#include <string>

std::string IniGetString(const std::string& file, const char* section, const char* key, const char* def = "");
int  IniGetInt(const std::string& file, const char* section, const char* key, int def);
bool IniSetString(const std::string& file, const char* section, const char* key, const char* value);
bool IniSetInt(const std::string& file, const char* section, const char* key, int value);
