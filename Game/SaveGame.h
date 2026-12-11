// SaveGame.h – CGameFrame::Serialize: the whole game state of a savegame.
// Reference: Decompiled/27_SaveLoad.cpp; layout checked with ClaudeOutput/tools/savestream.py.
#pragma once
#include "SowCommon.h"

// Writes (ar.IsStoring) or reads the game state. Loading first resets the game
// and loads the level and then replaces every object list.
// Errors are thrown as ArchiveError (the caller reports them).
void SerializeGameState(SowArchive& ar);
