// States.h – the per-frame game-state handlers (in Game.exe)
#pragma once
#include "SowCommon.h"

void RunStateHandler(int state);   // one frame of the current screen
void OnStateChar(UINT ch);         // typed character (SDL text input, was WM_CHAR)
