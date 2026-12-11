// Datasets.cpp - see Datasets.h
#include "Datasets.h"
#include "BinJson.h"
#include "SowGlobals.h"

static std::vector<SowDataset>  s_list;
static std::vector<std::string> s_search;

static const char* kSaveFile = "datasetsSave.json";

static std::string ReadText(const std::string& path)
{
    std::vector<BYTE> b;
    if (!ReadFileBytes(path, b)) return std::string();
    return std::string(b.begin(), b.end());
}

// dataset.json -> info; false when missing or invalid
static bool ReadInfo(const std::string& folder, SowDataset& ds)
{
    ds.folder = folder;
    ds.dir = g_strCDRoot + folder + "/";
    const std::string text = ReadText(ds.dir + "dataset.json");
    if (text.empty()) return false;
    BinJson j;
    if (!j.FromText(text) || !j.IsObject()) {
        SowLog("Datasets: %s/dataset.json is not valid JSON, skipped", folder.c_str());
        return false;
    }
    ds.name        = j.GetString("ds_name", folder);
    ds.author      = j.GetString("ds_author");
    ds.description = j.GetString("ds_description");
    ds.version     = j.GetString("ds_version");
    return true;
}

static void RebuildSearch()
{
    s_search.clear();
    for (const SowDataset& ds : s_list)
        if (ds.enabled) s_search.push_back(ds.dir);
    s_search.push_back(Datasets_StockDir());
}

void Datasets_Load()
{
    // every first-level folder with a valid dataset.json (except Stock_DS)
    std::vector<SowDataset> found;
    std::vector<std::string> folders = SowListDir(g_strCDRoot, true);
    std::sort(folders.begin(), folders.end(), [](const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) < 0; });
    for (const std::string& f : folders) {
        if (!_stricmp(f.c_str(), SOW_STOCK_DS)) continue;
        SowDataset ds;
        if (ReadInfo(f, ds)) found.push_back(ds);
    }

    // saved order + flags first, unknown datasets after them (enabled)
    s_list.clear();
    BinJson save;
    const std::string text = ReadText(g_strCDRoot + kSaveFile);
    if (!text.empty() && !save.FromText(text)) SowLog("Datasets: %s is not valid JSON, ignored", kSaveFile);
    const BinJson& items = save["datasets"];
    for (size_t i = 0; items.IsArray() && i < items.Size(); ++i) {
        const std::string folder = items[i].GetString("ds_folder");
        for (size_t k = 0; k < found.size(); ++k) {
            if (_stricmp(found[k].folder.c_str(), folder.c_str())) continue;
            found[k].enabled = items[i].GetBool("ds_enabled", true);
            s_list.push_back(found[k]);
            found.erase(found.begin() + k);
            break;
        }
    }
    for (const SowDataset& ds : found) s_list.push_back(ds);

    RebuildSearch();
    for (const std::string& d : s_search) SowLog("Datasets: %s", d.c_str());
}

void Datasets_Save()
{
    BinJson items = BinJson::MakeArray();
    for (const SowDataset& ds : s_list) {
        BinJson e = BinJson::MakeObject();
        e.Set("ds_folder", ds.folder);
        e.Set("ds_enabled", ds.enabled);
        items.Push(e);
    }
    BinJson root = BinJson::MakeObject();
    root.Set("datasets", items);
    const std::string text = root.ToText(2) + "\n";
    if (!WriteFileBytes(g_strCDRoot + kSaveFile, text.data(), text.size()))
        SowLog("Datasets: cannot write %s", kSaveFile);
    RebuildSearch();
}

std::vector<SowDataset>& Datasets_List() { return s_list; }

const std::vector<std::string>& Datasets_SearchDirs()
{
    if (s_search.empty()) RebuildSearch();
    return s_search;
}

std::string Datasets_StockDir() { return g_strCDRoot + SOW_STOCK_DS "/"; }

std::string Datasets_Resolve(const std::string& rel)
{
    for (const std::string& d : Datasets_SearchDirs())
        if (SowIsFile(d + rel)) return d + rel;
    return Datasets_StockDir() + rel;
}
