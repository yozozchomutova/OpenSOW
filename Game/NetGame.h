// NetGame.h - multiplayer in the game (state 7): player orders go through the server,
// every client runs them in server order. Each team is one shared army (blue = player 0,
// green = player 1); a team with no human is played by the computer player.
#pragma once
#include "Unit.h"
#include "NetProtocol.h"
#include <string>
#include <vector>

bool NetGame_Active();                  // in a multiplayer game
void NetGame_Begin();                   // lobby: the level starts (sets the local player)
void NetGame_End();                     // back to the menu: disconnect, local player 0
bool NetGame_AiControls(int player);    // computer player runs for this player

// Dedicated server: which players the AI plays, and running an order from a client
void NetGame_SetServerAi(int player, bool on);
void NetGame_Execute(int player, const NetProto::Order& o);
NetProto::Order NetGame_PauseOrder(bool on);

// Whole game state, zlib-packed (u32 raw size + data). Loading keeps the local
// camera and selection; false if the data is damaged.
std::vector<uint8_t> NetGame_MakeSnapshot();
bool NetGame_LoadSnapshot(const std::vector<uint8_t>& packed);

// Single player: runs now. Multiplayer: sent, runs when the server echoes it.
// The bool is a local pre-check (multiplayer checks again when it runs).
void SubmitOrder(CMobileUnit* u, const CMobileUnit::Command& c, bool queue);
bool SubmitSentry(int player, int type, int cx, int cy);
bool SubmitAirStrike(int player, int type, int x, int y);
bool SubmitRally(int player, class CBuilding* b, int x, int y);
bool SubmitUpgrade(int player, class CBuilding* b, int slot);
void SubmitStepBack(CMobileUnit* u);
void SubmitPause(bool on);              // multiplayer: pauses / resumes everybody

// In-game chat; team -1 = server message
void NetGame_SendChat(const std::string& text);
bool NetGame_PopChat(int& team, std::string& text);

void NetGame_Update();                  // once per frame before the player updates
void NetGame_DrawCursors();             // other players' cursors
