// SaveGame.h – CGameFrame::Serialize: the whole game state of a savegame.
// Reference: Decompiled/27_SaveLoad.cpp; layout checked with ClaudeOutput/tools/savestream.py.
#pragma once
#include "SowCommon.h"

// Writes (ar.IsStoring) or reads the game state. Loading first resets the game
// and loads the level and then replaces every object list.
// Errors are thrown as ArchiveError (the caller reports them).
// snapshot: multiplayer state (keeps the loaded level, the camera and campaignSave.cfg, adds the clock)
void SerializeGameState(SowArchive& ar, bool snapshot = false);
