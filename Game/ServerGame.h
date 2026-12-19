// ServerGame.h - the game side of the dedicated server. Plain types only, so it can sit
// next to enet.h (windows.h) in OpenSOWServer.cpp without the game headers.
#pragma once
#include "NetProtocol.h"
#include <cstdint>
#include <vector>

bool ServerGame_Init(int argc, char** argv);           // game data, core tables, sprites
void ServerGame_Shutdown();
bool ServerGame_Start(const std::vector<uint8_t>& levelFile);   // loads the synced .sowlvl
void ServerGame_SetAi(int team, bool on);              // computer player for this team
void ServerGame_Tick();                                // one 1/60 s game tick
void ServerGame_Execute(int team, const NetProto::Order& o);
bool ServerGame_Paused();
NetProto::Order ServerGame_PauseOrder(bool on);
bool ServerGame_Cheat(int team, const std::string& cheat, int x, int y);    // see RunCheat
bool ServerGame_WriteUpdate(NetProto::Writer& w, bool withHash);    // changes since the last call
std::vector<uint8_t> ServerGame_Snapshot();            // packed game state (NetGame_MakeSnapshot)
