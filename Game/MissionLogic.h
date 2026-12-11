// MissionLogic.h – the campaign checks run from state 7
//
// TimeLimitStep   once per game second (set): the
//               reinforcement clock min / s, its warnings
//               and the reinforcements of lands 7, 12 and 17
// MissionScriptStep   once per game second: land 1 bonus, land 3 / 8
//               convoy orders
// CheckMissionEnd     every frame in a single game: win (state 10)
//               or loss (state 9)
#pragma once

void TimeLimitStep();
void MissionScriptStep();
void CheckMissionEnd();
