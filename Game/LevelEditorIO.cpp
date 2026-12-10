// LevelEditorIO.cpp - level editor <-> .sowlvl files (format in SowLevel.h)
#include "LevelEditor.h"
#include "SowLevel.h"
#include "JpegLoader.h"
#include "LauncherDlg.h"
#include "OpenData.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"

namespace
{
const char* const kTurrets[5]  = { "cannon", "antiair", "plasma", "rotary", "defragmentator" };
const char* const kAircraft[5] = { "fighters", "bombers", "triplers", "carryalls", "meteors" };
const char* const kKnownBlocks[] = { "srfImage", "mapTiles", "overlayMap", "units", "teams", "timeLimit", "settings" };

BinJson Block(const char* tag, const BinJson& data)
{
    BinJson b = BinJson::MakeObject();
    b.Set("data_tag", tag);
    b.Set("data", data);
    return b;
}

bool IsKnownBlock(const std::string& tag)
{
    for (const char* k : kKnownBlocks)
        if (tag == k) return true;
    return false;
}

int Int(const BinJson& j, const char* key, int def = 0) { return (int)j.GetInt(key, def); }

BinJson UnitToJson(const EditorUnit& u)
{
    BinJson j = BinJson::MakeObject();
    j.Set("type", SowTypeName(u.type));
    j.Set("team", SowTeamName(u.team));
    j.Set("tileX", u.tileX);
    j.Set("tileY", u.tileY);
    if (EditorIsBuilding(u.type) || u.health != 100) j.Set("health", u.health);
    if (u.type >= 100) {
        BinJson prod = BinJson::MakeArray();
        for (const EditorProduct& p : u.production) {
            if (!p.product) continue;
            BinJson pr = BinJson::MakeObject();
            pr.Set("product", SowTypeName(p.product));
            pr.Set("unlocked", p.unlocked);
            pr.Set("maxUpgrades", p.maxUpgrades);
            prod.Push(pr);
        }
        if (prod.Size()) j.Set("production", prod);
    }
    if (u.shootsInfiltrators) j.Set("shootsInfiltrators", true);
    return j;
}

bool UnitFromJson(const BinJson& j, EditorUnit& u)
{
    u.type = SowTypeFromName(j.GetString("type"));
    if (u.type < 0) return false;
    u.team = SowTeamFromName(j.GetString("team"));
    if (u.team < 0) u.team = 2;
    u.tileX = Int(j, "tileX");
    u.tileY = Int(j, "tileY");
    u.health = Int(j, "health", 100);
    u.shootsInfiltrators = j.GetBool("shootsInfiltrators");
    const BinJson& prod = j["production"];
    for (size_t i = 0, slot = 0; i < prod.Size() && slot < 5; ++i) {
        const int type = SowTypeFromName(prod[i].GetString("product"));
        if (type <= 0) continue;
        EditorProduct& p = u.production[slot++];
        p.product = type;
        p.unlocked = prod[i].GetBool("unlocked", true);
        p.maxUpgrades = Int(prod[i], "maxUpgrades");
    }
    return true;
}

BinJson TeamToJson(const EditorTeam& t, int index)
{
    BinJson j = BinJson::MakeObject();
    j.Set("teamId", SowTeamName(index));
    j.Set("credits", t.credits);
    j.Set("researchPoints", t.researchPoints);
    j.Set("upgradeRate", t.upgradeRate);
    j.Set("advancersDisabled", t.advancersDisabled);
    BinJson canBuild = BinJson::MakeObject();
    for (int k = 0; k < 5; ++k) canBuild.Set(kTurrets[k], t.canBuild[k]);
    j.Set("canBuild", canBuild);
    BinJson air = BinJson::MakeObject();
    for (int k = 0; k < 5; ++k) air.Set(kAircraft[k], t.aircraft[k]);
    j.Set("aircraft", air);
    return j;
}

void TeamFromJson(const BinJson& j, EditorTeam& t)
{
    t.credits = Int(j, "credits", t.credits);
    t.researchPoints = Int(j, "researchPoints", t.researchPoints);
    t.upgradeRate = Int(j, "upgradeRate", t.upgradeRate);
    t.advancersDisabled = j.GetBool("advancersDisabled");
    for (int k = 0; k < 5; ++k) t.canBuild[k] = j["canBuild"].GetBool(kTurrets[k], true);
    for (int k = 0; k < 5; ++k) t.aircraft[k] = Int(j["aircraft"], kAircraft[k]);
}

std::string FileStem(const std::string& path)
{
    const size_t slash = path.find_last_of("\\/");
    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const size_t dot = name.find_last_of('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}
}

void EditorLevelToSowLevel(const EditorLevel& L, BinJson& out)
{
    out = BinJson::MakeObject();
    out.Set("format_version", kSowLevelFormat);
    out.Set("build_osow_version", SOW_PROJECT_VERSION);
    out.Set("level_name", L.name);
    out.Set("level_author", L.author);
    out.Set("level_difficulty", L.difficulty);

    BinJson data = BinJson::MakeArray();
    if (!L.mapJpg.empty())
        data.Push(Block("srfImage", BinJson::MakeBinary(L.mapJpg.data(), L.mapJpg.size())));

    if (L.HasMap()) {
        BinJson tiles = BinJson::MakeObject();
        tiles.Set("width", L.tilesW);
        tiles.Set("height", L.tilesH);
        tiles.Set("cameraX", L.cameraX);
        tiles.Set("cameraY", L.cameraY);
        tiles.Set("tiles", BinJson::MakeBinary(L.tiles.data(), L.tiles.size()));
        data.Push(Block("mapTiles", tiles));

        // 1 bit per pixel, LSB first
        const int W = L.OverlayW(), H = L.OverlayH(), stride = (W + 7) / 8;
        std::vector<uint8_t> mask((size_t)stride * H, 0);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (L.overlay[(size_t)y * W + x]) mask[(size_t)y * stride + (x >> 3)] |= (uint8_t)(1 << (x & 7));
        BinJson overlay = BinJson::MakeObject();
        overlay.Set("width", W);
        overlay.Set("height", H);
        overlay.Set("mask", BinJson::MakeBinary(mask.data(), mask.size()));
        data.Push(Block("overlayMap", overlay));
    }

    BinJson units = BinJson::MakeArray();
    for (const EditorUnit& u : L.units) units.Push(UnitToJson(u));
    data.Push(Block("units", units));

    BinJson teams = BinJson::MakeArray();
    for (int i = 0; i < 2; ++i) teams.Push(TeamToJson(L.teams[i], i));
    data.Push(Block("teams", teams));

    if (L.timeLimit) {
        BinJson tl = BinJson::MakeObject();
        tl.Set("timeSecs", L.timeMinutes * 60);
        tl.Set("onExpire", L.loseOnExpire ? "lose" : "win");
        data.Push(Block("timeLimit", tl));
    }

    BinJson settings = BinJson::MakeObject();
    settings.Set("gameMode", L.gameMode);
    data.Push(Block("settings", settings));

    for (const BinJson& b : L.extraBlocks) data.Push(b);
    out.Set("level_data", data);
}

bool EditorLevelFromSowLevel(const BinJson& in, EditorLevel& level, std::string& error)
{
    if (!in.IsObject() || !in["level_data"].IsArray()) { error = "Not a level file"; return false; }
    if (in.GetInt("format_version") > kSowLevelFormat) { error = "Made by a newer OpenSOW version"; return false; }

    EditorLevel L;
    L.name = in.GetString("level_name", L.name);
    L.author = in.GetString("level_author");
    L.difficulty = (int)in.GetInt("level_difficulty");

    const BinJson* overlay = nullptr;
    const BinJson& blocks = in["level_data"];
    for (size_t i = 0; i < blocks.Size(); ++i) {
        const std::string tag = blocks[i].GetString("data_tag");
        const BinJson& d = blocks[i]["data"];
        if (tag == "srfImage") {
            L.mapJpg = d.AsBinary();
            std::vector<DWORD> px;
            if (!DecodeJpegBgra(L.mapJpg.data(), (int)L.mapJpg.size(), px, L.imageW, L.imageH)) {
                error = "The terrain picture is damaged";
                return false;
            }
        } else if (tag == "mapTiles") {
            L.tilesW = Int(d, "width");
            L.tilesH = Int(d, "height");
            L.cameraX = Int(d, "cameraX");
            L.cameraY = Int(d, "cameraY");
            L.tiles = d["tiles"].AsBinary();
            if (L.tilesW <= 0 || L.tilesH <= 0 || L.tiles.size() != (size_t)L.tilesW * L.tilesH) {
                error = "Bad mapTiles block";
                return false;
            }
        } else if (tag == "overlayMap") {
            overlay = &d;
        } else if (tag == "units") {
            for (size_t k = 0; k < d.Size(); ++k) {
                EditorUnit u;
                if (UnitFromJson(d[k], u)) L.units.push_back(u);
            }
        } else if (tag == "teams") {
            for (size_t k = 0; k < d.Size(); ++k) {
                const int t = SowTeamFromName(d[k].GetString("teamId"));
                if (t == 0 || t == 1) TeamFromJson(d[k], L.teams[t]);
            }
        } else if (tag == "timeLimit") {
            L.timeLimit = true;
            L.timeMinutes = max(1, (Int(d, "timeSecs") + 59) / 60);
            L.loseOnExpire = d.GetString("onExpire") == "lose";
        } else if (tag == "settings") {
            L.gameMode = Int(d, "gameMode");
        } else if (!IsKnownBlock(tag)) {
            L.extraBlocks.push_back(blocks[i]);
        }
    }

    // no mapTiles: size from the picture
    if (!L.HasMap() && L.imageW > 0) {
        L.tilesW = (L.imageW + kEditorTilePx - 1) / kEditorTilePx;
        L.tilesH = (L.imageH + kEditorTilePx - 1) / kEditorTilePx;
        L.tiles.assign((size_t)L.tilesW * L.tilesH, 0);
    }

    L.overlay.assign((size_t)L.OverlayW() * L.OverlayH(), 0);
    if (overlay) {
        const int W = Int(*overlay, "width"), H = Int(*overlay, "height"), stride = (W + 7) / 8;
        const std::vector<uint8_t>& mask = (*overlay)["mask"].AsBinary();
        if (W > 0 && H > 0 && mask.size() >= (size_t)stride * H)
            for (int y = 0; y < min(H, L.OverlayH()); ++y)
                for (int x = 0; x < min(W, L.OverlayW()); ++x)
                    L.overlay[(size_t)y * L.OverlayW() + x] = (uint8_t)((mask[(size_t)y * stride + (x >> 3)] >> (x & 7)) & 1);
    }

    L.revision = level.revision;
    level = std::move(L);
    return true;
}

bool LevelEditor_SaveFile(const char* path, std::string& error)
{
    g_editorLevel.name = FileStem(path);
    BinJson j;
    EditorLevelToSowLevel(g_editorLevel, j);
    if (!j.SaveFile(path)) { error = "Cannot write the file"; return false; }
    return true;
}

bool LevelEditor_LoadFile(const char* path, std::string& error)
{
    BinJson j;
    if (!j.LoadFile(path)) { error = "Not a .sowlvl file or it is damaged"; return false; }
    if (!EditorLevelFromSowLevel(j, g_editorLevel, error)) return false;
    LevelEditor_LevelLoaded();
    return true;
}

// Win32-style filter "Name\0*.a;*.b\0..." -> SDL filters ("a;b", "*" = all)
static void ParseFilter(const char* f, std::vector<std::string>& names, std::vector<std::string>& patterns)
{
    while (f && *f) {
        std::string name = f;
        f += name.size() + 1;
        if (!*f) break;
        std::string pat, in = f;
        f += in.size() + 1;
        for (size_t p = 0; p <= in.size();) {
            size_t e = in.find(';', p);
            if (e == std::string::npos) e = in.size();
            std::string one = in.substr(p, e - p);
            if (one.compare(0, 2, "*.") == 0) one = one.substr(2);
            if (!pat.empty()) pat += ";";
            pat += one;
            p = e + 1;
        }
        names.push_back(name);
        patterns.push_back(pat);
    }
}

bool LevelEditor_PickFile(bool save, const char* filter, const char* defExt, std::string& path)
{
    std::vector<std::string> names, patterns;
    ParseFilter(filter, names, patterns);
    std::vector<SDL_DialogFileFilter> filters;
    for (size_t i = 0; i < names.size(); ++i) filters.push_back({ names[i].c_str(), patterns[i].c_str() });

    // levels start in OpenSOWData\CustomLevels\ (created if missing)
    std::string dir;
    if (defExt && strcmp(defExt, "sowlvl") == 0) {
        dir = OpenDataDir() + "CustomLevels";
        SowMakeDirs(dir);
        dir = SowNativePath(dir);
    }
    struct Result { bool done = false; std::string file; } res;
    auto onPick = [](void* user, const char* const* files, int) {
        Result* r = (Result*)user;
        if (files && files[0]) r->file = files[0];
        r->done = true;
    };
    SDL_Window* parent = theApp.GetGameFrame() ? theApp.GetGameFrame()->m_window : NULL;
    const char* start = dir.empty() ? NULL : dir.c_str();
    SetOsCursorHidden(false);                         // the dialog needs the OS cursor
    if (save) SDL_ShowSaveFileDialog(onPick, &res, parent, filters.data(), (int)filters.size(), start);
    else      SDL_ShowOpenFileDialog(onPick, &res, parent, filters.data(), (int)filters.size(), start, false);
    while (!res.done) {                               // the dialog runs on its own thread
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    SetOsCursorHidden(true);
    if (res.file.empty()) return false;
    path = res.file;
    const size_t slash = path.find_last_of("\\/");
    if (save && defExt && path.find('.', slash == std::string::npos ? 0 : slash) == std::string::npos)
        path += std::string(".") + defExt;            // like lpstrDefExt
    return true;
}
