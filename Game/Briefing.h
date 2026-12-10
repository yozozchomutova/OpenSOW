// Briefing.h – the campaign screens: world map ("lands") and mission briefing.
//
// Game states 25/26/27 all drive the same object g_Briefing (0x0071D1D0):
//   25  0x0042A2D0  New campaign (main menu "NOVÁ HRA"): mA.sgv intro video, white flash,
//                   world map, pick a land, briefing, start the mission (state 11)
//   26  0x0042A360  Briefing opened from the game (F2): text shown at once, any key/click
//                   returns to the game (state 7)
//   27  0x0042A3F0  Briefing of the current land (g_curLand) before the next mission
// Campaign progress (which lands are open/finished) is CPlayerConfig, saved in
// savegame\player.cfg.
#pragma once
#include "SowCommon.h"

// ---------------------------------------------------------------------------
//  CPlayerConfig – 0x0072C750, CObject (vtable 0x0048E28C, Serialize 0x0044B170)
// ---------------------------------------------------------------------------
enum LandStatus : BYTE
{
    LAND_LOCKED    = 0,     // red on the map, "Data nejsou k dispozici"
    LAND_DONE      = 1,     // blue, can be replayed
    LAND_AVAILABLE = 2,     // blue and blinking: the next missions
};

class CPlayerConfig
{
public:
    enum { MAX_LANDS = 50 };                // only 1..22 are used
    enum { FILE_SIZE = 317 };               // player.cfg bytes
    void Load();                            // savegame\player.cfg (defaults on error)
    void Save();
    void SetDefaults();                     // lands 1, 2 and 9 available
    bool Serialize(BYTE* buf, bool storing); // FILE_SIZE bytes (CArchive in the original)

    DWORD m_vtbl;                           // +0x00
    BYTE  m_land[MAX_LANDS];                // +0x04  LandStatus per land number
};

extern CPlayerConfig g_PlayerCfg;
extern int  g_curLand;                      // 0x0070D760  land of the mission being played (0x00424DE0 / 0x00424DF0)
extern std::string g_customLevelPath;      // custom .sowlvl picked on the map screen (empty = campaign)

// ---------------------------------------------------------------------------
//  CBriefing – 0x0071D1D0
// ---------------------------------------------------------------------------
class CBriefing
{
public:
    enum Mode  { MODE_NEW = 0, MODE_INGAME = 1, MODE_NEXT = 2 };
    enum Phase { PH_INTRO = 0, PH_FLASH = 1, PH_OPEN_ANIM = 2, PH_MAP = 3, PH_BRIEFING = 4 };

    bool Init(int mode);
    void SetLand(int land);                 // texts + layout for a land
    bool Tick();
    bool MapScreen();                       // false = leave the screen
    bool BriefingScreen();                  // false = leave the screen
    void MapLayer();                        // NOT original: land sprites in the stretched 640x480 map layer
    void BriefingLayer();                   // NOT original: land point + marker zoom in the map layer
    void TypeSound(int kind);               // "typewriter" click every 4 ticks
    void Release();                         // tail of Tick (0x00438FE2)
    bool DrawTypedLine(const std::string& text, int start, int end, int x, int y);   // inlined in 0x00439750

    DWORD   m_vtbl;                         // +0x000 (not seen)
    int     m_phase;                        // +0x004  Phase
    std::string m_title;                    // +0x008  "OBLAST : 01   OBTÍŽNOST : 1 z 10"
    std::string m_coords;                   // +0x00C  "Souřadnice: X8A   Území: Kanada"
    std::string m_text;                     // +0x010  briefing text
    std::string m_goal;                     // +0x014  "Cíl mise: ..."
    int     m_textStart[50];                // +0x018  word-wrapped lines of m_text
    int     m_textEnd[50];                  // +0x0E0
    int     m_goalStart[50];                // +0x1A8  word-wrapped lines of m_goal
    int     m_goalEnd[50];                  // +0x270
    int     m_time;                         // +0x338  ticks since the land/briefing was shown
    int     m_budget;                       // +0x33C  per-frame copy of m_time consumed by the animations
    int     m_timer;                        // +0x340  ticks since Init (video skip after 60)
    int     m_markerX, m_markerY;           // +0x344  land marker (top-left of its lands_points frame)
    RECT    m_textRect;                     // +0x34C  briefing text box
    int     m_goalCX, m_goalCY;             // +0x35C  centre of the goal box (it opens from here)
    RECT    m_goalRect;                     // +0x364  goal box
    bool    m_inGame;                       // +0x374  MODE_INGAME
    bool    m_sndLocation;                  // +0x375  sounds played once per briefing
    bool    m_sndRect1;                     // +0x376
    bool    m_sndRect2;                     // +0x377
    bool    m_sndBlink;                     // +0x378
    bool    m_flags379[6];                  // +0x379 .. +0x37E (cleared together, unused here)
    int     m_typeTimer;                    // +0x380
    int     m_land;                         // +0x384  hovered / selected land, -1 = none
};

extern CBriefing g_Briefing;

bool Briefing_StateHandler(int mode);
