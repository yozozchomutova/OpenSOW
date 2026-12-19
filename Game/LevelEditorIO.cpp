// LevelEditorIO.cpp - level editor <-> .sowlvl files (format in SowLevel.h)
#include "LevelEditor.h"
#include "SowLevel.h"
#include "ModLoader.h"
#include "JpegLoader.h"
#include "LauncherDlg.h"
#include "OpenData.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "AssetBuilder.h"
#include "LevelMap.h"
#include "LoadMission.h"
#include "SaveArchive.h"
#include "Script.h"
#include <cctype>

namespace
{
const char* const kTurrets[5]  = { "cannon", "antiair", "plasma", "rotary", "defragmentator" };
const char* const kAircraft[5] = { "fighters", "bombers", "triplers", "carryalls", "meteors" };

BinJson Block(const char* tag, const BinJson& data)
{
    BinJson b = BinJson::MakeObject();
    b.Set("data_tag", tag);
    b.Set("data", data);
    return b;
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
            pr.Set("maxUpgrades", EditorMaxUpgrades(u.type));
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

// overlayMap block data -> L.overlay (already sized)
void OverlayFromJson(const BinJson& d, EditorLevel& L)
{
    const int W = Int(d, "width"), H = Int(d, "height"), stride = (W + 7) / 8;
    const std::vector<uint8_t>& mask = d["mask"].AsBinary();
    if (W <= 0 || H <= 0 || mask.size() < (size_t)stride * H) return;
    for (int y = 0; y < min(H, L.OverlayH()); ++y)
        for (int x = 0; x < min(W, L.OverlayW()); ++x)
            L.overlay[(size_t)y * L.OverlayW() + x] = (uint8_t)((mask[(size_t)y * stride + (x >> 3)] >> (x & 7)) & 1);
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

    BinJson objects = BinJson::MakeArray();
    for (int s = 0; s < kTreeSetCount; ++s) {
        const TreeLayer& t = L.trees[s];
        if (t.mask.Blank()) continue;
        const std::vector<uint8_t>& jpg = t.mask.Jpg();
        BinJson trees = BinJson::MakeObject();
        trees.Set("object", kTreeSets[s].object);
        trees.Set("mask", BinJson::MakeBinary(jpg.data(), jpg.size()));
        trees.Set("spacing", t.spacing);
        trees.Set("seed", t.seed);
        objects.Push(trees);
    }
    if (objects.Size()) data.Push(Block("mapObjects", objects));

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
    settings.Set("neutralAdvancersDisabled", L.neutralAdvancersDisabled);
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
        } else if (tag == "mapObjects") {
            for (size_t k = 0; k < d.Size(); ++k)
                for (int s = 0; s < kTreeSetCount; ++s) {
                    if (d[k].GetString("object") != kTreeSets[s].object) continue;
                    TreeLayer& t = L.trees[s];
                    const std::vector<uint8_t>& jpg = d[k]["mask"].AsBinary();
                    if (!t.mask.LoadJpg(jpg.data(), (int)jpg.size())) SowLog("Level: damaged tree mask");
                    t.spacing = max(kMinTreeSpacing, min(kMaxTreeSpacing, Int(d[k], "spacing", t.spacing)));
                    t.seed = Int(d[k], "seed", t.seed);
                }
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
            L.neutralAdvancersDisabled = d.GetBool("neutralAdvancersDisabled");
        } else if (!IsBuiltInLevelBlock(tag)) {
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
    if (overlay) OverlayFromJson(*overlay, L);

    L.revision = level.revision;
    level = std::move(L);
    return true;
}

bool LevelEditor_SaveFile(const char* path, std::string& error)
{
    g_editorLevel.name = FileStem(path);
    BinJson j;
    EditorLevelToSowLevel(g_editorLevel, j);
    Mods_EditorSave(j);
    if (!j.SaveFile(path)) { error = "Cannot write the file"; return false; }
    return true;
}

bool LevelEditor_LoadFile(const char* path, std::string& error)
{
    BinJson j;
    if (!j.LoadFile(path)) { error = "Not a .sowlvl file or it is damaged"; return false; }
    if (!EditorLevelFromSowLevel(j, g_editorLevel, error)) return false;
    LevelEditor_LevelLoaded();
    Mods_EditorLoad(&j);
    return true;
}

// ---- original format (.edt .map .tmi .til .srf), unknown fields are 0 ----
// Record order of the campaign files: buildings, then mobile units
static void WriteEdt(const EditorLevel& L, SowArchive& ar)
{
    SowMissionSettings m;
    EditorLevelToMission(L, m);
    if (!L.timeLimit) m.a100 = m.a104 = 0;

    ar << (WORD)4 << (WORD)0x268E << (DWORD)3;        // 3 as in M01: upgrade rates stored as is
    ar.Write(&m, sizeof m);
    for (const EditorUnit& u : L.units) {
        if ((unsigned)u.team > 2 || !EditorIsBuilding(u.type)) continue;
        EdtUnit e;
        EditorUnitToEdt(u, e);
        ar << (DWORD)0x7B;
        ar.Write(&e, sizeof e);
    }
    for (const EditorUnit& u : L.units) {
        if ((unsigned)u.team > 2 || EditorIsBuilding(u.type)) continue;
        ar << (DWORD)0xE0 << u.type << u.team          // pixels, tile centre
           << u.tileX * kEditorTilePx + kEditorTilePx / 2 << u.tileY * kEditorTilePx + kEditorTilePx / 2;
    }
    ar << (DWORD)0x1DE8;
}

static void WriteMap(const EditorLevel& L, SowArchive& ar)
{
    ar << std::string("VER7") << L.cameraX << L.cameraY << L.tilesW << L.tilesH;
    for (int y = 0; y < L.tilesH; ++y)
        for (int x = 0; x < L.tilesW; ++x) {
            const uint8_t t = L.tiles[(size_t)y * L.tilesW + x];
            auto flag = [t](int bit) { return (BYTE)((t & bit) ? 1 : 0); };
            ar << (WORD)((x << 8) | y)
               << (DWORD)(flag(MAPTILE_GROUND_BLOCKED) ? 0xFFFFFD : 0)
               << (DWORD)(flag(MAPTILE_AIR_BLOCKED) ? 0xFFFFFD : 0)
               << flag(MAPTILE_FOG) << flag(MAPTILE_NO_LANDING) << flag(MAPTILE_NO_BUILD) << (DWORD)0;   // no building handles
        }
    ar << (BYTE)0 << (int)0;                           // no home views, no map objects
}

// Returns the number of depth tiles
static int WriteDepthTiles(const EditorLevel& L, SowArchive& tmi, SowArchive& til)
{
    std::vector<std::vector<WORD>> frames;
    std::vector<WORD> grid;
    BuildDepthTiles(L.overlay, L.OverlayW(), L.OverlayH(), L.tilesW, L.tilesH, frames, grid);

    // tile 0 is empty: the original game doesn't check the tile index
    const int N = kEditorTilePx;
    std::vector<WORD> empty(8 + N * 4, 0);             // header, DWORD row offsets, rows with 0 segments
    empty[0] = empty[1] = empty[4] = empty[5] = (WORD)N;
    for (int r = 0; r < N; ++r) empty[8 + r * 2] = (WORD)(8 + N * 2 + r * 2);
    frames.insert(frames.begin(), empty);

    tmi << (WORD)L.tilesW << (WORD)L.tilesH;
    for (WORD t : grid) tmi << (WORD)(t == 0xFFFF ? 0 : t + 1);
    for (const std::vector<WORD>& f : frames) {
        til << (DWORD)(f.size() * sizeof(WORD));
        til.Write(f.data(), f.size() * sizeof(WORD));
    }
    til << (DWORD)0;
    return (int)frames.size();
}

bool LevelEditor_ExportOriginal(const std::string& path, std::string& error, std::string& warning)
{
    const EditorLevel& L = g_editorLevel;
    if (!L.HasMap() || L.mapJpg.empty()) { error = "The level has no terrain"; return false; }
    if (L.tilesW > MAP_MAX || L.tilesH > MAP_MAX) {
        error = StrFormat("The map is bigger than %d x %d tiles", MAP_MAX, MAP_MAX);
        return false;
    }
    SowArchive edt(true), map(true), tmi(true), til(true), srf(true);
    if (!JpegToSrf(L.mapJpg, srf.data)) { error = "The terrain picture is not a JPEG"; return false; }
    WriteEdt(L, edt);
    WriteMap(L, map);
    const int tiles = WriteDepthTiles(L, tmi, til);
    if (tiles > 2000) warning = StrFormat("%d depth tiles, the original game allows 2000", tiles);
    else if (std::any_of(std::begin(L.trees), std::end(L.trees), [](const TreeLayer& t) { return !t.mask.Blank(); }))
        warning = "the original format has no trees";

    std::string stem = path;
    if (stem.size() > 4 && _stricmp(stem.c_str() + stem.size() - 4, ".edt") == 0) stem.resize(stem.size() - 4);
    const struct { const char* ext; const SowArchive* ar; } files[] = {
        { ".edt", &edt }, { ".map", &map }, { ".tmi", &tmi }, { ".til", &til }, { ".srf", &srf } };
    for (const auto& f : files)
        if (!f.ar->SaveFile(stem + f.ext)) { error = "Cannot write " + stem + f.ext; return false; }
    return true;
}

bool LoadLevelAsSowLevel(const std::string& path, BinJson& out, std::string& error)
{
    const size_t slash = path.find_last_of("\\/"), dot = path.find_last_of('.');
    const bool hasExt = dot != std::string::npos && (slash == std::string::npos || dot > slash);
    if (hasExt && _stricmp(path.c_str() + dot, ".sowlvl") == 0) {
        if (!out.LoadFile(path.c_str())) { error = "Not a .sowlvl file or it is damaged"; return false; }
        return true;
    }
    // original level: all five files are needed
    const std::string stem = hasExt ? path.substr(0, dot) : path;
    OriginalLevelFiles f;
    std::vector<uint8_t> srf;
    const struct { const char* ext; std::vector<uint8_t>* data; } files[] = {
        { "srf", &srf }, { "map", &f.map }, { "tmi", &f.tmi }, { "til", &f.til }, { "edt", &f.edt } };
    for (const auto& e : files) {
        std::string upper = e.ext;
        for (char& c : upper) c = (char)toupper((unsigned char)c);
        if ((!ReadFileBytes(stem + "." + e.ext, *e.data) && !ReadFileBytes(stem + "." + upper, *e.data)) ||
            e.data->empty()) {
            error = std::string("Missing or empty .") + e.ext;
            return false;
        }
    }
    if (!SrfJpeg(srf, f.srfJpg)) { error = "srf: not a terrain picture"; return false; }
    std::vector<std::string> warnings;
    if (!ConvertOriginalLevel(f, FileStem(path), out, error, warnings)) return false;
    for (const std::string& w : warnings) SowLog("Level %s: %s", stem.c_str(), w.c_str());
    return true;
}

bool LevelEditor_ImportOriginal(const std::string& path, std::string& error, std::string& found)
{
    const size_t slash = path.find_last_of("\\/"), dot = path.find_last_of('.');
    const std::string stem = (dot != std::string::npos && (slash == std::string::npos || dot > slash))
                             ? path.substr(0, dot) : path;
    std::vector<uint8_t> edt, map, srf, tmi, til;
    const struct { const char* ext; std::vector<uint8_t>* data; } files[] = {
        { "srf", &srf }, { "map", &map }, { "tmi", &tmi }, { "til", &til }, { "edt", &edt } };
    found.clear();
    for (const auto& f : files) {
        std::string upper = f.ext;
        for (char& c : upper) c = (char)toupper((unsigned char)c);
        if ((ReadFileBytes(stem + "." + f.ext, *f.data) || ReadFileBytes(stem + "." + upper, *f.data)) &&
            !f.data->empty())
            found += std::string(found.empty() ? "." : " .") + f.ext;
    }
    if (found.empty()) { error = "No .edt .map .srf .tmi .til file found"; return false; }

    // decoded into a copy: the level stays as it was on an error
    EditorLevel L = g_editorLevel;
    std::vector<std::string> warnings;
    if (!srf.empty()) {
        std::vector<uint8_t> jpg;
        std::vector<DWORD> px;
        int w = 0, h = 0;
        if (!SrfJpeg(srf, jpg) || !DecodeJpegBgra(jpg.data(), (int)jpg.size(), px, w, h)) {
            error = "srf: not a terrain picture";
            return false;
        }
        EditorResizeMap(L, (w + kEditorTilePx - 1) / kEditorTilePx, (h + kEditorTilePx - 1) / kEditorTilePx);
        L.mapJpg = std::move(jpg);
        L.imageW = w;
        L.imageH = h;
    }
    if (!map.empty()) {
        BinJson d;
        int w = 0, h = 0;
        if (!ConvertMap(map, d, w, h, error, warnings)) return false;
        EditorResizeMap(L, w, h);
        L.tiles = d["tiles"].AsBinary();
        L.cameraX = Int(d, "cameraX");
        L.cameraY = Int(d, "cameraY");
    }
    if (!tmi.empty() || !til.empty()) {
        if (tmi.empty() || til.empty()) { error = "The depth overlay needs both .tmi and .til"; return false; }
        if (!L.HasMap()) { error = "The depth overlay needs a map: no .map or .srf found or loaded"; return false; }
        BinJson d;
        if (!ConvertOverlay(tmi, til, L.tilesW, L.tilesH, d, error)) return false;
        std::fill(L.overlay.begin(), L.overlay.end(), (uint8_t)0);
        OverlayFromJson(d, L);
    }
    if (!edt.empty()) {
        BinJson j = BinJson::MakeObject();
        j.Set("level_data", BinJson::MakeArray());
        if (!ConvertEdt(edt, j, error, warnings)) return false;
        EditorLevel e;
        if (!EditorLevelFromSowLevel(j, e, error)) return false;
        L.units = std::move(e.units);
        L.teams[0] = e.teams[0];
        L.teams[1] = e.teams[1];
        L.timeLimit = e.timeLimit;
        L.timeMinutes = e.timeMinutes;
        L.loseOnExpire = e.loseOnExpire;
        L.gameMode = e.gameMode;
        L.neutralAdvancersDisabled = e.neutralAdvancersDisabled;
    }
    for (const std::string& w : warnings) SowLog("Import %s: %s", stem.c_str(), w.c_str());

    g_editorLevel = std::move(L);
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
    // no parent: separate window, not stuck behind the game
    SDL_Window* parent = NULL;
    const char* start = dir.empty() ? NULL : dir.c_str();
    const int savedMode = g_displayMode;
    CGameFrame* frame = theApp.GetGameFrame();
    if (frame && savedMode != DM_WINDOWED) {          // leave fullscreen while the dialog is open
        g_displayMode = DM_WINDOWED;
        frame->ApplyDisplay();
    }
    SetOsCursorHidden(false);                         // the dialog needs the OS cursor
    if (save) SDL_ShowSaveFileDialog(onPick, &res, parent, filters.data(), (int)filters.size(), start);
    else      SDL_ShowOpenFileDialog(onPick, &res, parent, filters.data(), (int)filters.size(), start, false);
    while (!res.done) {                               // the dialog runs on its own thread
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    SetOsCursorHidden(true);
    if (frame && g_displayMode != savedMode) {
        g_displayMode = savedMode;
        frame->ApplyDisplay();
    }
    if (res.file.empty()) return false;
    path = res.file;
    const size_t slash = path.find_last_of("\\/");
    if (save && defExt && path.find('.', slash == std::string::npos ? 0 : slash) == std::string::npos)
        path += std::string(".") + defExt;            // like lpstrDefExt
    return true;
}
