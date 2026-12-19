// InGameUI.h – the in-game interface drawn over the level in state 7.
//
// Per player there is one 0xC68-byte panel record + player * 0xC68
// (three records)
// Init(player)          after the mission script copied the flags
// LevelInit             radar frame, after the level load
// AddSpecial(id)        air strikes granted by the script / later
// Update (selected factory)
// HitTest(mx, my, click) -> hover id (+0x04)
// Draw                  radar, minimap, info box, buttons, counters
// DrawMinimap(bits, pitch)
// DrawSpecialCount(x, y, n, bits, pitch)
// Screen layout (640x480):
//   top-left      credits and research counters
//   left column   air strike icons (bomber, meteors, carry-all, tripler, fighter)
//   top-right     radar frame + minimap (if the land has a radar and RADAR is on)
//   below it      the info box, slides in when an own factory is selected
//   bottom-right  sentry buttons, keys 1..5
//   centre        F1: keyboard shortcut card
#pragma once
#include "SowCommon.h"
#include "UiButton.h"

class CBuilding;

// economy, one value per player
extern int g_research[3];                              // labs (type 106),  max 9999
extern int g_credits[3];                               // mines (type 105), max 99999
extern int g_power[3];                                 // wind-power output (type 107)

// hover ids returned by HitTest (also shown by the tooltip, names)
enum {
    HOVER_NONE   = -1,
    HOVER_SENTRY = 0x19,                               // 0x19..0x1D  sentry 1..5
    HOVER_SPECIAL = 0x23,                              // 0x23..0x27  air strikes (= ikony frame)
    HOVER_RADAR  = 0x73,
    HOVER_CHAT   = 0x7A,
    HOVER_UPGRADE = 0x7B,                              // the rally-point button (ikonyrpoints)
    HOVER_PRODUCE = 1000,                              // 1000 + unit type
};

class CPlayerPanel                                     // 0xC68 bytes in the original
{
public:
    enum { MAX_BTN = 5 };
    // air strike kinds, index of the count at +0x10
    enum { SP_BOMBER, SP_METEOR, SP_CARRYALL, SP_TRIPLER, SP_FIGHTER, NUM_SP };

    void Init(int player);
    void LevelInit();
    void AddSpecial(int id, bool announce = true);     // id 0x1E..0x22; announce = banner + speech
    int  SpecialCount(int id) const;                   // +0x10 count of id 0x1E..0x22
    void UseSpecial(int id);                           // one less; the button goes at 0
    void Update();
    int  HitTest(int mx, int my, bool click);
    void Draw();

private:
    void UpdateSelection();
    void UpdateButtons();
    void DrawMinimap(WORD* bits, int pitch);

public:
    int        m_hover;                                // +0x04
    int        m_infoLine;                             // HitTest local: hovered product line, -1 none
    bool       m_infoLocked;                           // HitTest local: that line isn't running (+0x1D8)
    int        m_player;                               // +0x0C
    int        m_spCount[NUM_SP];                      // +0x10
    int        m_spTimer;                              // +0x40  air strike cool-down (ticks)
    bool       m_chat;                                 // +0xA4  network chat button
    BYTE       m_flags[10];                            // +0xA5  [0..4] sentry 1..5 allowed (.edt)
    int        m_nProd, m_nSpecial, m_nSentry;         // +0xB0 / +0xB4 / +0xB8
    CSowButton m_prodLevel[MAX_BTN];                   // +0x0BC level marks (ikonyrpoints 0/2), click = upgrade
    CSowButton m_prod[MAX_BTN];                        // +0x29C unit icons (ikony[product])
    CBuilding* m_shown;                                // local: selected own building, else the hovered one
    bool       m_shownSelected;                        // [esp+0x13]: m_shown is the selection
    bool       m_hoverLevel;                           // HitTest: the mouse is on a level mark (+0xBC)
    CSowButton m_special[MAX_BTN];                     // +0x47C air strike icons
    int        m_specialNum[MAX_BTN];                  //        button +0x44: how many
    int        m_specialId[MAX_BTN];                   //        button +0x48: hover id (ikony frame)
    int        m_prodChoice[MAX_BTN];                  // 1..23 choice passed to
    CSowButton m_sentry[MAX_BTN];                      // +0x65C sentry icons
    int        m_sentryId[MAX_BTN];                    //        button +0x48: 0x19..0x1D
    CBuilding* m_selected;                             // selected own building: opens the info box
                                                       // (+0x83C itself holds m_shown in the original)
    CSowButton m_upgrade;                              // +0x840 factory upgrade button
    CSowButton m_info;                                 // +0x8A0 info box frame
    CSowButton m_radar;                                // +0x900 radar frame (additive)
    // +0x960 the info box contents
};

extern CPlayerPanel g_panel[3];

// ---- called from the level loader / state 7 ----
// script part: copy the .edt flags, Init the three panels, grant
// the start air strikes (createUnits only)
void InitPanels(bool createUnits);
void InGameUI_ForgetObjects();          // object lists rebuilt (multiplayer snapshot)
// LevelInit on the three panels (after the .map is loaded)
void LevelInitPanels();
// on the ticks of phase 0 (once per game second): labs and mines produce
void EconomyStep();                                    // one game second of labs and mines
void SetEconomy(int player, int credits, int research);   // new values + "can afford" events
void UpdatePower(int player);                          // wind plants (0x6B) -> g_power
// per frame: keys (F1 card, 1..5 sentries), panel Update + HitTest of the local player
void UpdateInGameUI();
bool MouseOverPanel();
// toggled by RMB on the minimap: the "no signal" picture instead of the map
void ToggleRadarPicture();
// render: panel of the local player and the F1 card
void DrawInGameUI();
// (CEventBar::Add)  event type 1..24: banner (bottom-left) + speech
void AddGameEvent(int type, int x, int y, int player);
// map position of the last event while its banner is shown
bool LastEventPos(int player, int* x, int* y);
// a chat line is being typed (no shortcuts, no key scrolling)
bool ChatTyping();
// WM_CHAR in state 7: the chat line being typed (and the cheats)
void InGameChar(UINT ch);
// "gm 500", "s 3"...: runs a cheat for a player; x / y = world point for s and b
bool RunCheat(const std::string& text, int player, int x, int y);

// NOT original: unit groups 1..5 of the local player (keys: KeyBindings.h)
enum { NUM_UNIT_GROUPS = 5 };
class CMobileUnit;
void UnitGroups_Clear();                               // FreeUnits
void UnitGroups_Forget(CMobileUnit* u);                // the unit is being deleted
extern bool g_showShortcuts;                           // F1 card
extern int  g_placeSentry;                             // profile +0x16C, sentry type to place (-1)
