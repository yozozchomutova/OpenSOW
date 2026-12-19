// Script.h – the mission setup file data\levels\mNN.edt ("main game editor" file)
// CScript::Load(path, createUnits) CScript::Serialize
// ctor / dtor (no data members)
//
// .edt layout (CArchive, little endian), every shipped file parses to its last byte:
//   WORD  version          3 or 4
//   WORD  magic            0x268E (else CArchiveException::badSchema)
//   DWORD scaled           0: settings +0x74/+0x78 are multiplied by 4 on load
//                          (shipped files store the mission number here, only != 0 matters)
//   BYTE  settings[0x170], SowMissionSettings below
//   records until tag 0x1DE8:
//     0x0E0  object: DWORD type, player, x, y (pixels)
//     0x07B  unit or building: 17 DWORDs (+1 health % when version >= 4, else 100)
//     any other tag is skipped (only the tag itself)
// Mission scripts (convoy routes, bonuses) aren't in the file: see MissionLogic.cpp.
#pragma once
#include "SowCommon.h"
#include <vector>

#pragma pack(push, 1)
struct SowMissionSettings                              // 0x170 bytes
{
    int  a00, a04;                                     // +0x00/+0x04  credits, players 0/1
    int  _08;                                          // unused (0 in all files, never read)
    int  start1E[3];                                   // +0x0C  start bombers per player
    int  start22[3];                                   // +0x18  start meteors
    int  start1F[3];                                   // +0x24  start carryalls
    int  start21[3];                                   // +0x30  start triplers
    int  start20[3];                                   // +0x3C  start fighters
    int  _48[3];                                       // unused
    BYTE p0flags[10];                                  // +0x54 -> panel 0 +0xA5: [0..4] can build turret, [5..9] never read
    BYTE p1flags[10];                                  // +0x5E -> panel 1 +0xA5, same
    BYTE _68[0x0C];                                    // unused
    int  v74, v78;                                     // +0x74/+0x78  upgrade rates (x4 when !scaled)
    int  _7C;                                          // unused
    int  noType28[3];                                  // +0x80  1: advancers (0x28) of player 0/1/neutral skipped
    int  a8C, a90;                                     // +0x8C/+0x90  research points, players 0/1
    BYTE _94[0x64];                                    // unused
    int  gameMode;                                     // +0xF8 (2 changes the map object sprites)
    int  aFC;                                          // +0xFC  time limit on
    int  a100;                                         // +0x100 time limit, minutes
    int  a104;                                         // +0x104 1: lose when it runs out, 0: win
    BYTE _108[0x170 - 0x108];                          // unused
};
#pragma pack(pop)

struct EdtObject { int type, player, x, y; };          // tag 0xE0 (x, y in pixels)

struct EdtUnit                                         // tag 0x7B, read into a local CUnit
{
    int type;          // r0   unit +0x94   25..29 units, 100..108 buildings (100 = HQ)
    int p1;            // r1   unit +0x144 (factory production work count)
    int p2, p3, p4, p5, p6, p7, p8, p9, p10, p11;      // r2..r11 (five products + five paired params)
    int hp;            // r12  unit +0x74 hit points when saved, never read on load
    int player;        // r13  0..2
    int p14;           // r14  unit +0x114
    int cx, cy;        // r15/r16 cell
    int healthPct;     // version >= 4, else 100
};

class CScript
{
public:
    // path without ".edt"; createUnits = 1 from LoadMission, 0 from LoadLevel
    bool Load(std::string path, int createUnits);
    // loading side; fromNet copies the settings instead
    void Serialize(SowArchive& ar, int createUnits, bool fromNet);
};

// Settings part of Serialize: g_mission -> globals and panels (scaled: rates stored as is)
void ApplyMissionSettings(bool scaled, int createUnits);
// Unit record (tag 0x7B) -> building with its production and health
bool CreateEdtBuilding(const EdtUnit& u);

extern SowMissionSettings g_mission;
extern SowMissionSettings g_netMission;
// NOT original: the original creates the objects and units right away
// the reconstruction keeps the lists until the
// unit engine exists.
extern std::vector<EdtObject> g_edtObjects;
extern std::vector<EdtUnit>   g_edtUnits;
