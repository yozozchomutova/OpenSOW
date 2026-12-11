// InGameMenu.h – the in-game ESC menu, game state 20 (handler).
// Object g_InGameMenu: Init, Tick, Draw.
// Sprites: "menu\ingame" (g_spr_menu_ingame, original table)
//   0       background with all six labels (drawn at the screen centre)
//   1..6    highlighted label of each item (drawn only while hovered / pressed)
//   7 / 8   "NE" normal / hover          9 / 10  "ANO" normal / hover
#pragma once
#include "SowCommon.h"
#include "UiButton.h"

class CInGameMenu
{
public:
    enum Item {
        I_CONTINUE,                                    // 0 -> state 7
        I_LOAD,                                        // 1 -> state 12 (load mode)
        I_SAVE,                                        // 2 -> state 13 (save mode)
        I_OPTIONS,                                     // 3 -> state 14
        I_RESTART,                                     // 4 -> asks "ANO / NE"
        I_QUIT,                                        // 5 -> asks "ANO / NE", then state 28
        NUM_ITEMS
    };
    enum { MODE_NONE = -1, MODE_LOAD = 1, MODE_SAVE = 2, MODE_OPTIONS = 3,
           MODE_ASK_RESTART = 4, MODE_ASK_QUIT = 5 };

    void Init();
    int  Tick();                                       // returns 0x74 (unused)
    void Draw();

    DWORD      m_vtbl;                                 // +0x00
    bool       m_active;                               // +0x04
    int        m_mode;                                 // +0x08
    CSowButton m_yes;                                  // +0x0C  frames 9 / 10, click sound 0x26
    CSowButton m_no;                                   // +0x6C  frames 7 / 8,  click sound 0x27
    CSowButton m_item[NUM_ITEMS];                      // +0xCC  frames 1..6,   click sound 0x25
};

extern CInGameMenu g_InGameMenu;

// state 20
void InGameMenu_StateHandler();

