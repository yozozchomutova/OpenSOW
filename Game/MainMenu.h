// MainMenu.h – the main menu screen (game state 28).
// State handler drives the menu object g_MainMenu.
#pragma once
#include "SowCommon.h"
#include "Sprites.h"

class CMainMenu
{
public:
    // Item ids stored in m_hover. 0..5 match the labels painted in MainMenu.srf.
    enum Item {
        NONE        = -1,
        NEW_GAME    = 0,    // "nová hra"        -> state 25
        LOAD_GAME   = 1,    // "načíst hru"      -> state 17
        LEVEL_EDITOR = 2,   // replaces "seminář o hře" (tutorial) -> level editor
        NETWORK     = 3,    // "síťová hra"      -> state 21
        OPTIONS     = 4,    // "možnosti"        -> state 19
        QUIT        = 5,    // "ukončit hru"     -> quit
        CREDITS     = 10,   // CINEMAX / CYPRON logos -> state 8
    };

    CMainMenu() : m_vtbl(0), m_hover(NONE), m_prevHover(NONE) {}
    bool Init();            // load picture + sprite sets
    bool Tick();            // hover, draw, click
    void Draw();
    void Release();         // tail of when the state changed

    DWORD m_vtbl;           // +0x00 (unused here)
    int   m_hover;          // +0x04
    int   m_prevHover;      // +0x08
};

extern CMainMenu g_MainMenu;

void MainMenu_StateHandler();
