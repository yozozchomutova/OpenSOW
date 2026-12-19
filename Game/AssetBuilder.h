// AssetBuilder.h - "Build assets" in the launcher: exports the original Data\ folder into
// open formats under OpenSOWData\Stock_DS\ (the base dataset, see Datasets.h).
//
//   Data\Levels\M00..M22 .edt .map .tmi .til  -> CampaignLevels\      (copied)
//                         .srf                -> CampaignLevels\*.jpg (JPEG cut out of the .srf)
//                         .sgv                -> CampaignLevels\*.mpg (renamed)
//   Data\Levels\M00..M22 (all of the above)   -> CampaignLevels\*.sowlvl (see SowLevel.h)
//   Data\Levels\mA mB mI mO .sgv              -> Videos\*.mpg
//   Data\PICTURES\*.srf                       -> Pictures\*.jpg
//   Data\Sounds\...                           -> Sounds\... (air forces, turrets and music
//                                                regrouped, tutorial skipped, see .cpp)
//   Data\Sprites2\...\*.tsp                   -> ExtraSprites\...\<name>\NNN.png
//   Data\sprites.info + sprites.data          -> Sprites\...\<name_ext>\NNN.png
//   (units\tur_0?_blue.ps6 blacked out)      -> Sprites\units\tur_0?_blue_sha (sentry turret shadows)
//                         .po1 .po2           -> not exported; hardcoded in UnitMuzzleData.cpp
//   (written)                                 -> dataset.json
//   Data\generic.file                         -> generic.file (copied last; marks Stock_DS as built)
// Stock_DS is deleted first; the rest of OpenSOWData is never touched.
// Not exported (not used by the game): .srfa, the .net levels, lang.dat, Manuals.
// Sprite frames are PNG (they have transparency); each sprite folder also gets frames.txt with
// every frame's size and hotspot.
#pragma once
#include "SowCommon.h"
#include <functional>

// Puts a JPEG into the scrambled .srf layout (unknown header bytes are 0)
bool JpegToSrf(const std::vector<BYTE>& jpg, std::vector<BYTE>& srf);
// Cuts the JPEG out of a .srf file; false on an unknown layout
bool SrfJpeg(const std::vector<BYTE>& srf, std::vector<BYTE>& jpg);

struct AssetBuildResult
{
    bool    ok = false;
    int     files = 0;          // files written
    int     errors = 0;
    std::string message;        // summary / first error
};

// what: the item being built, percent: 0..100 of the whole build; called on the building thread
typedef std::function<void(const std::string& what, int percent)> AssetBuildProgress;

// dataRoot: folder holding Data\ (with trailing '\'); rootDir: OpenSOWData\ (with trailing '\').
// Runs synchronously; safe to call on a worker thread (initialises COM itself).
// gameVersion: original game version ("1.3" or "1.6"), written to dataset.json
AssetBuildResult BuildAssets(const std::string& dataRoot, const std::string& rootDir, const std::string& gameVersion,
                             const AssetBuildProgress& progress = nullptr);
