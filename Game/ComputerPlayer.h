// ComputerPlayer.h – the computer opponent of state 7.
// Reference: Decompiled/18_ComputerPlayer.cpp
#pragma once

class CMobileUnit;

// one frame of the computer player p (single game, p != 2, p not local)
void ComputerPlayer(int p);
// (mission load): clears the advancer loss lists and the AI modes
void ResetComputerPlayers();
// (when an object is removed): a lost advancer (type
// 0x28) leaves its cell in its owner's list (last 5)
void NoteAdvancerGone(const CMobileUnit* u);
