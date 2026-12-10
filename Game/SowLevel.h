// SowLevel.h - the .sowlvl level format (binary JSON, see BinJson.h).
//
// Root object:
//   format_version      int, kSowLevelFormat
//   build_osow_version  string, OpenSOW version that wrote the file
//   level_name, level_author  strings
//   level_difficulty    int (0 = not set)
//   level_data          array of { data_tag, data }; unknown tags are ignored by loaders
//
// Blocks written by the converter:
//   "srfImage"   Binary: the terrain JPEG, 32 px per tile
//   "mapTiles"   { width, height, cameraX, cameraY, tiles: Binary w*h bytes, row by row }
//                tile byte bits: MAPTILE_*
//   "overlayMap" { width, height, mask: Binary } per-pixel mask over the terrain picture,
//                1 bit per pixel, LSB first, rows of (width+7)/8 bytes. Set bit = units
//                are hidden there (high terrain in front of them).
//   "units"      [ { type, team, tileX, tileY, [health], [production], [shootsInfiltrators] } ]
//                production: [ { product, unlocked, maxUpgrades } ]
//   "teams"      [ { teamId, credits, researchPoints, upgradeRate, engineersDisabled,
//                    canBuild{...}, aircraft{...} } ]
//   "timeLimit"  { timeSecs, onExpire: "win" | "lose" }  (only when the mission has one)
//   "settings"   { gameMode }
#pragma once
#include "BinJson.h"
#include <string>
#include <vector>

static const int kSowLevelFormat = 1;

enum
{
    MAPTILE_GROUND_BLOCKED = 0x01,  // .map ground layer
    MAPTILE_AIR_BLOCKED    = 0x02,  // .map air layer
    MAPTILE_B0             = 0x04,  // .map b0 (meaning unknown)
    MAPTILE_B1             = 0x08,  // .map b1 (no landing / no AI placement)
    MAPTILE_B2             = 0x10,  // .map b2 (meaning unknown)
    MAPTILE_D3             = 0x20,  // .map d3 (meaning unknown)
};

// Team ids by player index (0 blue, 1 green, 2 neutral)
const char* SowTeamName(int player);
int SowTeamFromName(const std::string& name);      // -1 if unknown

// Unit / building / product names by original type id ("type_<id>" for unnamed ids)
std::string SowTypeName(int type);
int SowTypeFromName(const std::string& name);      // -1 if unknown

// Original level files, raw bytes; srfJpg is the JPEG already cut out of the .srf
struct OriginalLevelFiles
{
    std::vector<uint8_t> srfJpg, map, edt, tmi, til;
};

// Builds the .sowlvl tree from the original files. warnings collects data that was not converted.
bool ConvertOriginalLevel(const OriginalLevelFiles& in, const std::string& name,
                          BinJson& out, std::string& error, std::vector<std::string>& warnings);

// Finds a level_data block by tag (null if missing)
const BinJson* FindLevelBlock(const BinJson& level, const char* tag);
