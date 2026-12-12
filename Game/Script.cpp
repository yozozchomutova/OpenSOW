// Script.cpp – the mission setup file (.edt), see Script.h
// CScript::Load CScript::Serialize
#include "InGameUI.h"
#include "OpenData.h"
#include "Script.h"
#include "SaveArchive.h"
#include "SowGlobals.h"
#include "CoreInit.h"
#include "Building.h"
#include "Unit.h"

static_assert(sizeof(SowMissionSettings) == 0x170, "settings block");
static_assert(offsetof(SowMissionSettings, p0flags)  == 0x54, "p0flags");
static_assert(offsetof(SowMissionSettings, v74)      == 0x74, "v74");
static_assert(offsetof(SowMissionSettings, noType28) == 0x80, "noType28");
static_assert(offsetof(SowMissionSettings, a8C)      == 0x8C, "a8C");
static_assert(offsetof(SowMissionSettings, gameMode) == 0xF8, "gameMode");
static_assert(sizeof(EdtUnit) == 18 * 4, "unit record");

SowMissionSettings g_mission;
SowMissionSettings g_netMission;
std::vector<EdtObject> g_edtObjects;                   // NOT original
std::vector<EdtUnit>   g_edtUnits;                     // NOT original

// Globals the settings are copied into (several are used by the mission state)
int  g_70D728, g_70D72C;
int  g_70D71C, g_70D720;
int  g_gameMode;
int  g_70D70C, g_70D718, g_70D708, g_70D714;
BYTE g_70D710;
BYTE g_718425;                                         // 1 once the start items are granted

enum { EDT_MAGIC = 0x268E, TAG_OBJECT = 0xE0, TAG_UNIT = 0x7B, TAG_END = 0x1DE8 };

// ===========================================================================
// Serialize – loading side
// ===========================================================================
void CScript::Serialize(SowArchive& ar, int createUnits, bool fromNet)
{
    WORD version, magic;
    ar >> version;
    ar >> magic;
    if (magic != EDT_MAGIC)
        throw ArchiveError("Unexpected object in the archive.");

    // CUnit tmp and a 0xA0-byte helper live on the stack
    DWORD scaled;
    ar >> scaled;
    ar.Read(&g_mission, sizeof g_mission);
    if (fromNet)
        memcpy(&g_mission, &g_netMission, sizeof g_mission);   // rep movs 0x5C dwords

    ApplyMissionSettings(scaled != 0, createUnits);
    if (!createUnits) return;

    const SowMissionSettings& m = g_mission;
    g_edtObjects.clear();
    g_edtUnits.clear();
    for (;;) {
        DWORD tag;
        ar >> tag;
        if (tag == TAG_END) break;
        if (tag == TAG_OBJECT) {
            EdtObject o;
            ar >> o.type >> o.player >> o.x >> o.y;
            if (o.type >= 0x6D && o.type <= 0x71) continue;
            if (o.type == 0x28 && (unsigned)o.player < 3 && m.noType28[o.player] == 1) continue;
            if (!CreateUnitObject(o.x >> 5, o.y >> 5, o.player, o.type))
                g_edtObjects.push_back(o);             // NOT original: kept to mark what isn't reconstructed
        }
        else if (tag == TAG_UNIT) {
            EdtUnit u;
            int* v = &u.type;
            for (int i = 0; i < 17; ++i) ar >> v[i];
            if (version >= 4) ar >> u.healthPct;
            else              u.healthPct = 100;
            CreateEdtBuilding(u);
            g_edtUnits.push_back(u);
        }
        // any other tag: ignored
    }
    // End: every unit of type 0x28 (+0x40) gets linked as +0xFC of the first unit of type
    // 100 of its player that has none
    LinkAdvancers();
}

void ApplyMissionSettings(bool scaled, int createUnits)
{
    const SowMissionSettings& m = g_mission;
    if (!scaled) { g_70D728 = m.v74 * 4; g_70D72C = m.v78 * 4; }
    else         { g_70D728 = m.v74;     g_70D72C = m.v78;     }
    g_70D71C = m.noType28[0];
    g_70D720 = m.noType28[1];
    g_gameMode = m.gameMode;
    g_70D718 = m.a100;
    g_70D714 = 0;
    g_70D710 = 0;
    g_70D70C = m.aFC;
    g_70D708 = m.a104;
    // p0flags / p1flags -> panel records (+0xA5), on the three panels
    // and (createUnits) the start air strikes - see InGameUI.cpp
    InitPanels(createUnits != 0);
    if (!createUnits) return;

    g_718425 = 1;
    g_credits[0]  = m.a00;
    g_credits[1]  = m.a04;
    g_research[0] = m.a8C;
    g_research[1] = m.a90;
}

bool CreateEdtBuilding(const EdtUnit& u)
{
    CBuilding* p = CreateBuilding(u.cx, u.cy, u.player, u.type, true);
    if (!p) return false;
    const int production[10] = { u.p2, u.p3, u.p4, u.p5, u.p6,
                                 u.p7, u.p8, u.p9, u.p10, u.p11 };
    p->SetupProduction(production);
    p->m_144 = u.p1;
    if (u.player != 2) {
        p->m_hp = p->m_maxHp * u.healthPct / 100;
        if (p->m_hp > p->m_maxHp) p->m_hp = p->m_maxHp;
    }
    p->m_114 = u.p14;                                  // +0x11C = 0
    return true;
}

// ===========================================================================
// CScript::Load(path, createUnits)
//  An empty path opens a "main game editor (*.edt)" file dialog (editor leftover).
// ===========================================================================
bool CScript::Load(std::string path, int createUnits)
{
    if (path.empty()) return false;                  // NOT original: no file dialog
    path += ".edt";
    path = ResolveDataPath(path);                      // NOT original: OpenSOWData
    SowArchive ar(false);
    if (!ar.LoadFile(path)) {
        FatalError("UnableToOpenFile '" + path + "'");
        return false;
    }
    bool ok = true;
    try {
        Serialize(ar, createUnits, false);
    }
    catch (const std::exception& e) {
        FatalError(std::string("Cannot load script.\nCause: ") + e.what());
        ok = false;
    }
    if (ok)
        SowLog("Script %s: mode %d, %d objects, %d units", path.c_str(), createUnits,
               (int)g_edtObjects.size(), (int)g_edtUnits.size());
    return ok;
}
