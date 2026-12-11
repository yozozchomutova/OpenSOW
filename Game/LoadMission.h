// LoadMission.h – game state 11: campaign mission intro video + level load
#pragma once
#include "SowCommon.h"

// index 0..30 -> "m00".."m30" (anything else: error box, falls back to "m01")
std::string GetMapName(int index);

// CGame::LoadMission(saveName, land) – level load only (no units/scripts yet)
bool LoadMission(const std::string& saveName, int land);

// custom .sowlvl level: settings, map, gfx (no units)
bool LoadCustomLevel(const std::string& path);

// State 11 handler. Returns true while the video is still playing.
bool LoadMission_StateHandler();

// state 7: the game (partly reconstructed, see LoadMission.cpp)
bool InGame_StateHandler();
// game logic of one frame, no drawing; localPlayer -1 = no local input (dedicated server)
void InGame_Step(int localPlayer);

