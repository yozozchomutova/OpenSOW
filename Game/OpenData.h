// OpenData.h - game assets come from the datasets in OpenSOWData\ (see Datasets.h).
// The game code still names files with their original "data\..." paths; they are mapped here.
#pragma once
#include "SowCommon.h"

// The OpenSOWData folder (with trailing '\'), same as g_strCDRoot.
std::string OpenDataDir();

// Maps an original "data\..." path to a dataset file (whether it exists or not):
//   data\levels\Mnn.edt/.map/.tmi/.til  -> CampaignLevels\Mnn.*
//   data\levels\Mnn.srf / .srfa         -> CampaignLevels\Mnn.jpg
//   data\levels\Mnn.sgv                 -> CampaignLevels\Mnn.mpg
//   data\levels\mA/mB/mI/mO.sgv         -> Videos\*.mpg
//   data\pictures\X.srf                 -> Pictures\X.jpg (with preferred variants, see .cpp)
//   data\sounds\...                     -> Sounds\...
//   data\<other>                        -> <other>  (generic.file)
// Any other relative path is taken as relative to a dataset.
std::string ResolveDataPath(const std::string& path);

// True when `path` (as returned by ResolveDataPath) is a plain JPEG.
bool IsOpenJpeg(const std::string& path);

// Sprite-package entry ("units\x_blue.ps6", ".msk", ".sha") rebuilt from PNG
// in <dataset>\Sprites. Returns a malloc'ed block in the original
// format, or NULL when not present.
BYTE* ReadOpenSprite(std::string name, DWORD* outSize);

// One PNG as a malloc'ed sprite frame, its hotspot in the middle of the picture. NULL when not readable.
BYTE* ReadPngFrame(const std::string& path);

// .tsp sprite set ("sprites2\menu\x.tsp") rebuilt from <dataset>\ExtraSprites.
// Returns a malloc'ed block in the .tsp format, or NULL when not present.
BYTE* ReadOpenTsp(std::string name, DWORD* outSize);
