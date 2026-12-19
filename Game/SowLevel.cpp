// SowLevel.cpp - original level files -> .sowlvl, see SowLevel.h
#include "SowLevel.h"
#include "Script.h"
#include "LauncherDlg.h"
#include <cstring>
#include <cstdio>

namespace
{
// Names for the original type ids (units, buildings, products, aircraft)
struct TypeName { int id; const char* name; };
const TypeName kTypeNames[] = {
    { 1, "antiAirLight" }, { 2, "antiAirMedium" }, { 3, "antiAirHeavy" },
    { 4, "artilleryLight" }, { 5, "artilleryMedium" }, { 6, "artilleryHeavy" },
    { 7, "tankLight" }, { 8, "tankMedium" }, { 9, "tankHeavy" },
    { 10, "flamerLight" }, { 11, "flamerMedium" }, { 12, "flamerHeavy" },
    { 13, "specialLight" }, { 14, "specialMedium" }, { 15, "specialHeavy" },
    { 16, "gold10" }, { 17, "gold20" }, { 18, "gold30" },
    { 19, "researchSpeed1" }, { 20, "researchSpeed2" }, { 21, "researchSpeed3" },
    { 22, "energy10" }, { 23, "energy20" }, { 24, "energy30" },
    { 25, "cannon" }, { 26, "antiair" }, { 27, "plasma" }, { 28, "rotary" }, { 29, "defragmentator" },
    { 30, "bomber" }, { 31, "carryall" }, { 32, "fighter" }, { 33, "tripler" }, { 34, "meteors" },
    { 40, "advancer" }, { 41, "kodiak" }, { 42, "avenger" }, { 43, "jaguar" },
    { 44, "rotator" }, { 45, "achilles" }, { 46, "nab" },
    { 100, "hq" }, { 101, "factorySmall" }, { 102, "factoryMedium" }, { 103, "factoryLarge" },
    { 104, "radar" }, { 105, "goldMine" }, { 106, "laboratory" }, { 107, "powerPlant" },
    { 108, "robotFactory" },
    { 109, "sentryTopG10" }, { 110, "sentryTopA20" }, { 111, "sentryTopG30" },
    { 112, "sentryTopG40" }, { 113, "sentryTopG50" }, { 115, "radar2" },
};

const char* kTeams[3] = { "blue", "green", "neutral" };
const char* kTurrets[5] = { "cannon", "antiair", "plasma", "rotary", "defragmentator" };

// Bounds checked little endian reader
struct Reader
{
    const uint8_t* p;
    const uint8_t* end;
    bool ok;
    Reader(const std::vector<uint8_t>& v) : p(v.data()), end(v.data() + v.size()), ok(true) {}
    bool Bytes(void* dst, size_t n)
    {
        if (!ok || (size_t)(end - p) < n) { ok = false; memset(dst, 0, n); return false; }
        memcpy(dst, p, n); p += n; return true;
    }
    uint8_t  U8()  { uint8_t v;  Bytes(&v, 1); return v; }
    uint16_t U16() { uint16_t v; Bytes(&v, 2); return v; }
    uint32_t U32() { uint32_t v; Bytes(&v, 4); return v; }
    int32_t  I32() { int32_t v;  Bytes(&v, 4); return v; }
    std::string CStr() // CArchive CString: BYTE length (0xFF -> WORD length)
    {
        uint32_t n = U8();
        if (n == 0xFF) n = U16();
        std::string s;
        if (ok && (size_t)(end - p) >= n) { s.assign((const char*)p, n); p += n; }
        else ok = false;
        return s;
    }
};

std::string Format(const char* fmt, int a, int b = 0)
{
    char buf[256];
    snprintf(buf, sizeof buf, fmt, a, b);
    return buf;
}

BinJson Block(const char* tag, const BinJson& data)
{
    BinJson b = BinJson::MakeObject();
    b.Set("data_tag", tag);
    b.Set("data", data);
    return b;
}
} // namespace

// .map -> mapTiles
bool ConvertMap(const std::vector<uint8_t>& file, BinJson& out, int& w, int& h,
                std::string& error, std::vector<std::string>& warnings)
{
    Reader r(file);
    if (r.CStr() != "VER7") { error = "map: wrong version"; return false; }
    int camX = r.I32(), camY = r.I32();
    w = r.I32(); h = r.I32();
    if (!r.ok || w <= 0 || h <= 0 || w > 128 || h > 128) { error = "map: bad size"; return false; }

    std::vector<uint8_t> tiles((size_t)w * h, 0);
    bool oddValues = false, buildings = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            r.U16();                                   // id, always (x << 8) | y
            uint32_t ground = r.U32(), air = r.U32();
            uint8_t fog = r.U8(), noLanding = r.U8(), noBuild = r.U8();
            uint32_t building = r.U32();               // runtime building handle
            uint8_t t = 0;
            if (building) { buildings = true; ground = 0; noBuild = 0; }   // savegame: the building stamp
            if (ground)    t |= MAPTILE_GROUND_BLOCKED;
            if (air)       t |= MAPTILE_AIR_BLOCKED;
            if (fog)       t |= MAPTILE_FOG;
            if (noLanding) t |= MAPTILE_NO_LANDING;
            if (noBuild)   t |= MAPTILE_NO_BUILD;
            if ((ground && ground != 0xFFFFFD) || (air && air != 0xFFFFFD) || noLanding > 1 || noBuild > 1)
                oddValues = true;
            tiles[(size_t)y * w + x] = t;
        }
    if (!r.ok) { error = "map: file too short"; return false; }
    if (oddValues) warnings.push_back("map: some layer values were not 0/1, stored as flags only");
    if (buildings) warnings.push_back("map: building stamps (savegame) removed");
    if (r.U8() == 1) warnings.push_back("map: player home views not converted");
    if (r.I32() > 0) warnings.push_back("map: map objects not converted");

    BinJson d = BinJson::MakeObject();
    d.Set("width", w);
    d.Set("height", h);
    d.Set("cameraX", camX);
    d.Set("cameraY", camY);
    d.Set("tiles", BinJson::MakeBinary(tiles.data(), tiles.size()));
    out = d;
    return true;
}

// .til frames (.tsp layout, copy runs without pixels) stamped by the .tmi grid -> bit mask
bool ConvertOverlay(const std::vector<uint8_t>& tmi, const std::vector<uint8_t>& til,
                    int mapW, int mapH, BinJson& out, std::string& error)
{
    // .til frames: DWORD size + frame, until size 0
    std::vector<std::pair<const uint8_t*, size_t>> frames;
    size_t pos = 0;
    while (pos + 4 <= til.size()) {
        uint32_t size;
        memcpy(&size, til.data() + pos, 4);
        pos += 4;
        if (size == 0 || size > til.size() - pos) break;
        frames.push_back(std::make_pair(til.data() + pos, (size_t)size));
        pos += size;
    }

    Reader r(tmi);
    int cntX = (int16_t)r.U16(), cntY = (int16_t)r.U16();
    if (!r.ok || cntX < 0 || cntY < 0) { error = "tmi: bad header"; return false; }

    const int W = mapW * 32, H = mapH * 32, stride = (W + 7) / 8;
    std::vector<uint8_t> mask((size_t)stride * H, 0);

    for (int cy = 0; cy < cntY; ++cy)
        for (int cx = 0; cx < cntX; ++cx) {
            uint16_t t = r.U16();
            if (!r.ok) { error = "tmi: file too short"; return false; }
            if (t >= frames.size() || cx >= mapW || cy >= mapH) continue;

            const uint8_t* f = frames[t].first;
            const size_t fsize = frames[t].second;
            if (fsize < 16) continue;
            int16_t hdr[4];
            memcpy(hdr, f, 8);                         // w, h, hotX, hotY
            const int rows = hdr[1];
            if (rows <= 0 || 16 + (size_t)rows * 4 > fsize) continue;
            const uint16_t* wp = (const uint16_t*)f;
            const size_t words = fsize / 2;
            const int x0 = cx * 32 - hdr[2], y0 = cy * 32 - hdr[3];

            uint32_t idx;
            memcpy(&idx, f + 16, 4);                   // rows follow each other from row 0
            for (int row = 0; row < rows; ++row) {
                if (idx + 2 > words) break;
                int segs = wp[idx], type = wp[idx + 1];
                idx += 2;
                int px = x0;
                const int py = y0 + row;
                for (int s = 0; s < segs && idx < words; ++s) {
                    int n = wp[idx++];
                    if (type == 1) {
                        for (int i = 0; i < (int16_t)n; ++i, ++px)
                            if (px >= 0 && px < W && py >= 0 && py < H)
                                mask[(size_t)py * stride + (px >> 3)] |= (uint8_t)(1 << (px & 7));
                        type = 0;
                    } else if (type == 0) {
                        px += n;
                        type = 1;
                    } else {
                        break;
                    }
                }
            }
        }

    BinJson d = BinJson::MakeObject();
    d.Set("width", W);
    d.Set("height", H);
    d.Set("mask", BinJson::MakeBinary(mask.data(), mask.size()));
    out = d;
    return true;
}

// .edt -> units, teams, timeLimit, settings
bool ConvertEdt(const std::vector<uint8_t>& file, BinJson& level, std::string& error,
                std::vector<std::string>& warnings)
{
    Reader r(file);
    uint16_t version = r.U16(), magic = r.U16();
    if (!r.ok || magic != 0x268E) { error = "edt: bad header"; return false; }
    uint32_t scaled = r.U32();
    SowMissionSettings m;
    r.Bytes(&m, sizeof m);
    if (!r.ok) { error = "edt: file too short"; return false; }

    // teams
    BinJson teams = BinJson::MakeArray();
    const int credits[2] = { m.a00, m.a04 }, research[2] = { m.a8C, m.a90 };
    const int rate[2] = { m.v74, m.v78 };
    const BYTE* flags[2] = { m.p0flags, m.p1flags };
    for (int p = 0; p < 2; ++p) {
        BinJson t = BinJson::MakeObject();
        t.Set("teamId", kTeams[p]);
        t.Set("credits", credits[p]);
        t.Set("researchPoints", research[p]);
        t.Set("upgradeRate", scaled ? rate[p] : rate[p] * 4);
        t.Set("advancersDisabled", m.noType28[p] == 1);
        BinJson canBuild = BinJson::MakeObject();
        for (int k = 0; k < 5; ++k) canBuild.Set(kTurrets[k], flags[p][k] != 0);
        t.Set("canBuild", canBuild);
        BinJson air = BinJson::MakeObject();
        air.Set("fighters", m.start20[p]);
        air.Set("bombers", m.start1E[p]);
        air.Set("triplers", m.start21[p]);
        air.Set("carryalls", m.start1F[p]);
        air.Set("meteors", m.start22[p]);
        t.Set("aircraft", air);
        teams.Push(t);
    }

    // units: objects (tag 0xE0) and buildings (tag 0x7B)
    BinJson units = BinJson::MakeArray();
    for (;;) {
        uint32_t tag = r.U32();
        if (!r.ok) { warnings.push_back("edt: no end tag"); break; }
        if (tag == 0x1DE8) break;
        if (tag == 0xE0) {
            int type = r.I32(), player = r.I32(), x = r.I32(), y = r.I32();
            if (type >= 0x6D && type <= 0x71) continue; // sentry tops, created with their base
            BinJson u = BinJson::MakeObject();
            u.Set("type", SowTypeName(type));
            u.Set("team", SowTeamName(player));
            u.Set("tileX", x >> 5);
            u.Set("tileY", y >> 5);
            units.Push(u);
        } else if (tag == 0x7B) {
            EdtUnit e;
            int* v = &e.type;
            for (int i = 0; i < 17; ++i) v[i] = r.I32();
            e.healthPct = version >= 4 ? r.I32() : 100;
            BinJson u = BinJson::MakeObject();
            u.Set("type", SowTypeName(e.type));
            u.Set("team", SowTeamName(e.player));
            u.Set("tileX", e.cx);
            u.Set("tileY", e.cy);
            u.Set("health", e.healthPct);
            const int products[5] = { e.p2, e.p3, e.p4, e.p5, e.p6 };
            const int upgrades[5] = { e.p7, e.p8, e.p9, e.p10, e.p11 };
            BinJson prod = BinJson::MakeArray();
            for (int i = 0; i < 5; ++i) {
                if (!products[i]) continue;
                BinJson pr = BinJson::MakeObject();
                pr.Set("product", SowTypeName(products[i]));
                pr.Set("unlocked", i < e.p1);
                pr.Set("maxUpgrades", upgrades[i]);
                prod.Push(pr);
            }
            if (prod.Size()) u.Set("production", prod);
            if (e.p14) u.Set("shootsInfiltrators", true);
            units.Push(u);
        }
        // other tags carry no data
    }

    level["level_data"].Push(Block("units", units));
    level["level_data"].Push(Block("teams", teams));

    if (m.aFC) {
        BinJson tl = BinJson::MakeObject();
        tl.Set("timeSecs", m.a100 * 60);
        tl.Set("onExpire", m.a104 == 1 ? "lose" : "win");
        level["level_data"].Push(Block("timeLimit", tl));
    }

    BinJson s = BinJson::MakeObject();
    s.Set("gameMode", m.gameMode);
    s.Set("neutralAdvancersDisabled", m.noType28[2] == 1);
    level["level_data"].Push(Block("settings", s));
    return true;
}

const char* SowTeamName(int player)
{
    return (player >= 0 && player < 3) ? kTeams[player] : "neutral";
}

int SowTeamFromName(const std::string& name)
{
    for (int i = 0; i < 3; ++i)
        if (name == kTeams[i]) return i;
    return -1;
}

std::string SowTypeName(int type)
{
    for (size_t i = 0; i < sizeof kTypeNames / sizeof kTypeNames[0]; ++i)
        if (kTypeNames[i].id == type) return kTypeNames[i].name;
    return Format("type_%d", type);
}

int SowTypeFromName(const std::string& name)
{
    for (size_t i = 0; i < sizeof kTypeNames / sizeof kTypeNames[0]; ++i)
        if (name == kTypeNames[i].name) return kTypeNames[i].id;
    int id = 0;
    if (SDL_sscanf(name.c_str(), "type_%d", &id) == 1) return id;
    return -1;
}

bool IsBuiltInLevelBlock(const std::string& tag)
{
    for (const char* k : { "srfImage", "mapTiles", "overlayMap", "mapObjects", "units", "teams", "timeLimit", "settings" })
        if (tag == k) return true;
    return false;
}

const BinJson* FindLevelBlock(const BinJson& level, const char* tag)
{
    const BinJson& list = level["level_data"];
    for (size_t i = 0; i < list.Size(); ++i)
        if (list[i].GetString("data_tag") == tag) return &list[i]["data"];
    return nullptr;
}

bool ConvertOriginalLevel(const OriginalLevelFiles& in, const std::string& name,
                          BinJson& out, std::string& error, std::vector<std::string>& warnings)
{
    out = BinJson::MakeObject();
    out.Set("format_version", kSowLevelFormat);
    out.Set("build_osow_version", SOW_PROJECT_VERSION);
    out.Set("level_name", name);
    out.Set("level_author", "Original");
    out.Set("level_difficulty", 0);
    out.Set("level_data", BinJson::MakeArray());

    out["level_data"].Push(Block("srfImage", BinJson::MakeBinary(in.srfJpg.data(), in.srfJpg.size())));

    int w = 0, h = 0;
    BinJson tiles;
    if (!ConvertMap(in.map, tiles, w, h, error, warnings)) return false;
    out["level_data"].Push(Block("mapTiles", tiles));

    BinJson overlay;
    if (!ConvertOverlay(in.tmi, in.til, w, h, overlay, error)) return false;
    out["level_data"].Push(Block("overlayMap", overlay));

    return ConvertEdt(in.edt, out, error, warnings);
}
