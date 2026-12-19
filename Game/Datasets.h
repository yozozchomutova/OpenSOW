// Datasets.h - asset datasets (stock data + mods) inside OpenSOWData\.
// A dataset is a first-level folder with dataset.json (+ optional icon.png).
// Files are looked up in the enabled datasets by priority, then in Stock_DS (always last).
// datasetsSave.json (OpenSOWData root) keeps the order and the enabled flags.
#pragma once
#include "SowCommon.h"

#define SOW_STOCK_DS "Stock_DS"

struct SowDataset
{
    std::string folder;         // folder name (also its id)
    std::string dir;            // full path, trailing '/'
    std::string name, author, description, version;
    std::string gameVersion;     // original game version Stock_DS was built from ("1.3" / "1.6")
    std::string dll;            // code mod library in dir ("MeteorStorm.dll"), empty = assets only
    bool enabled = true;
};

// Scans OpenSOWData and reads datasetsSave.json (new datasets are enabled, code mods disabled; added last).
void Datasets_Load();
// Writes datasetsSave.json and rebuilds the search order from Datasets_List().
void Datasets_Save();
// Mod datasets in priority order (first = highest), without Stock_DS. Editable, then Datasets_Save().
std::vector<SowDataset>& Datasets_List();
// Folders searched for assets: enabled datasets by priority, then Stock_DS (trailing '/').
const std::vector<std::string>& Datasets_SearchDirs();
// Stock_DS folder (trailing '/').
std::string Datasets_StockDir();
// First dataset holding `rel` (e.g. "Sounds/Music/Menu/menu.wav"), else the Stock_DS path.
std::string Datasets_Resolve(const std::string& rel);
