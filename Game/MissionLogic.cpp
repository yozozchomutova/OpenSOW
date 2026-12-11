// MissionLogic.cpp – campaign checks of state 7, see MissionLogic.h.
// Reference: Decompiled/17_InGameTick.cpp

#include "MissionLogic.h"
#include "SowGlobals.h"
#include "Building.h"
#include "Unit.h"
#include "InGameUI.h"
#include "Aircraft.h"

extern int  g_70D70C, g_70D718, g_70D708, g_70D714;    // Script.cpp: timer on, minutes, outcome, seconds
extern BYTE g_70D710;                                  // reinforcements came / timer ran out
extern int  g_lastLevel;                               // the land being played

// ---------------------------------------------------------------------------
// ctor + Init(0x1F, x, y, player), +0x88 = payload
//  added to the aircraft list: a carryall that flies
//  in and lands units (Aircraft.cpp).
// ---------------------------------------------------------------------------
static void Carryall(int x, int y, int player, int payload)
{
    LaunchAircraft(AIR_CARRYALL, x, y, player, payload);
}

// ===========================================================================
// TimeLimitStep (when && !, phase-0 ticks)
//    fire = !done && min <= 0 && s <= 0  -> done = 1
//    land 17: warnings at 20 / 10 / 5 / 2 min 1 s left: events 14 / 15 / 16 / 17
//             fire: credits and research +5000, carryalls (0x9A0,0x560) and
//             (0xB40,0x660) with payload 10, events 13, 11, 12
//    land 12: fire: credits +10000, research +2500, event 13, six meteor strikes
//             (0x22) and three bombers (0x1E), carryalls (0x600,0x4C0)
//             (0x640,0x420) (0x600,0x2E0) with payload 0x10
//    land 7:  fire: credits +5000, carryalls (0x8C0,0x600) (0x9A0,0x480) with
//             payload 0x0B, events 13 and 11
//    then the clock: s - 1, below 0 -> 59 and min - 1; min below 0 -> both 0
//  (the credit/research caps of the economy step are not applied here)
// ===========================================================================
void TimeLimitStep()
{
    const int me = g_curProfile;
    bool fire = false;
    if (!g_70D710 && g_70D718 <= 0 && g_70D714 <= 0) {
        g_70D710 = 1;
        fire = true;
    }
    switch (g_lastLevel) {
    case 17:
        if (g_70D714 == 1) {
            if (g_70D718 == 20) AddGameEvent(14, -1, -1, me);
            if (g_70D718 == 10) AddGameEvent(15, -1, -1, me);
            if (g_70D718 == 5)  AddGameEvent(16, -1, -1, me);
            if (g_70D718 == 2)  AddGameEvent(17, -1, -1, me);
        }
        if (fire) {
            g_credits[me]  += 5000;
            g_research[me] += 5000;
            Carryall(0x9A0, 0x560, me, 10);
            Carryall(0xB40, 0x660, me, 10);
            AddGameEvent(13, -1, -1, me);
            AddGameEvent(11, -1, -1, me);
            AddGameEvent(12, -1, -1, me);
        }
        break;
    case 12:
        if (fire) {
            g_credits[me]  += 10000;
            g_research[me] += 2500;
            AddGameEvent(13, -1, -1, me);
            for (int i = 0; i < 6; ++i) g_panel[me].AddSpecial(0x22);
            for (int i = 0; i < 3; ++i) g_panel[me].AddSpecial(0x1E);
            Carryall(0x600, 0x4C0, me, 0x10);
            Carryall(0x640, 0x420, me, 0x10);
            Carryall(0x600, 0x2E0, me, 0x10);
        }
        break;
    case 7:
        if (fire) {
            g_credits[me] += 5000;
            Carryall(0x8C0, 0x600, me, 0x0B);
            Carryall(0x9A0, 0x480, me, 0x0B);
            AddGameEvent(13, -1, -1, me);
            AddGameEvent(11, -1, -1, me);
        }
        break;
    }
    // the clock
    if (--g_70D714 < 0) {
        g_70D714 = 0x3B;
        --g_70D718;
    }
    if (g_70D718 < 0) g_70D718 = g_70D714 = 0;
}

// ===========================================================================
// MissionScriptStep (single game only, phase-0 ticks)
//    land 1 (once, clear): an own medium factory (0x66) with both
//      production lines fully upgraded (+0x17C >= +0x180, +0x1A4 >= +0x1A8):
//      event 13, eight bombers (0x20 -> panel kind) and three 0x1F strikes,
//    land 3: every own convoy unit (0x2E) gets SetOrder(3
//      0xB0, 0x930) (on its body)
//    land 8: every own convoy unit left of x 0xB40 and below
//      y 0x160 gets SetOrder(3, 0xB90, 0x110)
//  NOT original: order 3 is given as the move order (OrderMove).
// ===========================================================================
void MissionScriptStep()
{
    const int me = g_curProfile;
    if ((unsigned)me >= MAX_PLAYERS) return;
    switch (g_lastLevel) {
    case 1:
        if (g_70D710) return;
        for (int i = 0; i < g_buildingCount[me]; ++i) {
            CBuilding* b = GetBuilding(me, i);
            if (!b || b->m_type != 0x66 || b->m_player != me) continue;
            if (b->m_productionUpgrades[0] < b->m_productionParam[0] ||
                b->m_productionUpgrades[1] < b->m_productionParam[1]) continue;
            AddGameEvent(13, -1, -1, me);
            for (int k = 0; k < 8; ++k) g_panel[me].AddSpecial(0x20);
            for (int k = 0; k < 3; ++k) g_panel[me].AddSpecial(0x1F);
            g_70D710 = 1;
            return;
        }
        break;
    case 3:
    case 8:
        if (g_71CEFB) return;
        for (int i = 0; i < g_unitCount[me]; ++i) {
            CMobileUnit* u = g_units[me][i];
            if (!u || u->m_type != 0x2E) continue;
            if (g_lastLevel == 3)
                u->OrderMove(0xB0, 0x930);
            else if ((u->m_x & ~0x1F) < 0xB40 && (u->m_y & ~0x1F) > 0x160)
                u->OrderMove(0xB90, 0x110);
        }
        break;
    }
}

// ===========================================================================
// CheckMissionEnd (called when == -1, a single game)
//  Network games only look at the HQs; not reconstructed.
// set: nothing.
//    the timer mission ran out: 0 -> win
//      1 -> lose
//    lands 4, 8, 13, 16, 21, 22: player 1 without units and buildings -> win
//    lands 3 and 8: no own convoy (0x2E) left -> lose; land 3: a convoy in
//      cells x 4..6, y 0x48..0x4A -> win
//    others: no enemy HQ (lands 4, 13, 16, 21, 22 excepted) -> win;
//      no own HQ -> lose (after a win in the same call, the loss stands)
// is the win screen, (9) the loss screen.
// ===========================================================================
void CheckMissionEnd()
{
    if (g_71CEFB) return;
    const int me = g_curProfile;
    if (g_70D70C && g_70D710) {
        if (g_70D708 == 0) SetGameState(10);
        else if (g_70D708 == 1) SetGameState(9);
    }
    const int land = g_lastLevel;
    if (land == 4 || land == 13 || land == 16 || land == 21 || land == 22 || land == 8) {
        bool units = false;
        for (int i = 0; i < g_unitCount[1] && !units; ++i)
            if (g_units[1][i]) units = true;
        bool buildings = false;
        for (int i = 0; i < g_buildingCount[1] && !buildings; ++i)
            if (GetBuilding(1, i)) buildings = true;
        if (!buildings && !units) { SetGameState(10); return; }
    }
    if (land == 3 || land == 8) {
        int convoys = 0;
        for (int i = 0; i < g_unitCount[me]; ++i) {
            CMobileUnit* u = g_units[me][i];
            if (u && u->m_type == 0x2E && u->m_player == me) ++convoys;
        }
        if (convoys == 0) { SetGameState(9); return; }
    }
    if (land == 3) {
        for (int i = 0; i < g_unitCount[me]; ++i) {
            CMobileUnit* u = g_units[me][i];
            if (!u || u->m_type != 0x2E || u->m_player != me) continue;
            const unsigned cx = (unsigned)u->m_x >> 5, cy = (unsigned)u->m_y >> 5;
            if (cx >= 4 && cx <= 6 && cy >= 0x48 && cy <= 0x4A) { SetGameState(10); return; }
        }
        return;
    }
    bool own = false, enemy = false;
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_buildingCount[p]; ++i) {
            CBuilding* b = GetBuilding(p, i);
            if (!b || b->m_type != 100) continue;
            if (b->m_player == me) own = true; else enemy = true;
        }
    if (land != 4 && land != 13 && land != 16 && land != 21 && land != 22 && !enemy)
        SetGameState(10);
    if (!own) SetGameState(9);
}
