// NetSync.h - keeps the clients' game equal to the server's (messages S_UPDATE / S_SNAPSHOT).
// The server decides what exists, who owns it and its hit points, and sends only what changed;
// unchanged (idle) units cost nothing. Clients simulate in between and glide to the server's state.
#pragma once
#include "NetProtocol.h"
#include <vector>

// ---- server ----
void NetSync_ServerReset();                             // level loaded: the clients know this state
void NetSync_NoteLaunch(int type, int x, int y, int player);    // aircraft not launched by an order
// Appends everything that changed since the last call; false = nothing to send
bool NetSync_WriteUpdate(NetProto::Writer& w, bool withHash);

// ---- client ----
void NetSync_ClientReset();                             // a snapshot was loaded
bool NetSync_ReadUpdate(const std::vector<uint8_t>& data);      // false = real desync, ask for a snapshot
void NetSync_ClientStep();                              // once per frame: units back to their server state
void NetSync_NoteOrder(int unitId);                     // an order just ran: leave the unit alone for a moment
