// NetworkLobby.h - multiplayer screen (game state 21): connect page + lobby (teams, bots, chat).
#pragma once
#include "SowCommon.h"

void NetworkLobby_StateHandler();
void NetworkLobby_Char(UINT ch);        // WM_CHAR while state 21
