// PlayerInput.h – the player's mouse handler in the game (state 7).
//
// CProfileController::Mouse(dx, dy, left, right) runs once per frame
// for the local player. Controller fields (+ player)
//   +0x08 left held  +0x0A pressed  +0x0B released  +0x0C frames held
//   +0x10 / +0x14 summed |motion| while the left button is held
//   +0x18 right held +0x1A pressed  +0x1B released  +0x1C right click still valid
//   +0x20..+0x28 the same sums for the right button
//   +0x2C drag box   +0x30 / +0x34 drag start (world pixels)
//   +0x38 / +0x3C mouse (screen)  +0x40 / +0x44 world  +0x48 / +0x4C cell
//   +0x50 cursor mode +0x168 panel hover id
//   +0x16C sentry type to place (-1 none)     +0x170 footprint cell states
//   +0x1D4 / +0x1D8 sentry footprint w / h    +0x1E0 placement allowed
//   +0x1E4 air strike type, +0x1E8 air strike target mode
//   +0x1E9 rally-point mode, +0x1EC its factory id
//   +0x1F0 engineer mode (repair instead of upgrade, toggled by RMB on own building)
// Cursor modes (cursor.ps6 groups of eight frames):
//   0 arrow  1 not allowed  2 select  3 move  4 attack  5 forced attack
//   6 repair  7 capture  8 upgrade  9 rally point  10 air strike target
//   11..18 edge scroll: up-left, up-right, down-right, down-left, down, left, right, up
#pragma once
#include "SowCommon.h"

// cursor mode, selection, orders, panel clicks, sentry placement
void UnitsMouseInput(int player);
// MoveSelected(x, y): the selected units of `player` keep their formation
void MoveSelected(int player, int x, int y, bool queue = false);   // queue: Shift appends the move
// drag box (NOT original drawing)
void DrawSelection(int player);
// the sentry footprint under the cursor, extras\sizer 0 (free) / 1 (blocked)
void DrawSentryPlacement(int player);
// SelectOnly(object, player): exactly this unit or building selected, NULL = none
void SelectOnly(void* object, int player);
// key parts: keys 1..5 pick a sentry, R starts the factory rally-point mode
void PickSentry(int player, int type);
// NOT original: Shift + 1..5 picks the air strike button `slot` (0 = top) of the panel
void PickAirStrike(int player, int slot);
void StartRallyMode(int player);

// sentry costs 200..1000
int  SentryCost(int type);

// Player actions, checked before they run (false = not allowed now)
class CBuilding;
bool PlaceSentry(int player, int type, int cx, int cy);     // type 0x19..0x1D, pays the cost
bool OrderAirStrike(int player, int type, int x, int y);    // type 0x1E..0x22, uses one strike
bool SetRallyPoint(int player, CBuilding* b, int x, int y); // own factory
// the building under the local cursor (pick grid), NULL over the panel
class CBuilding;
const CBuilding* HoveredBuilding();
// the object lists were rebuilt (multiplayer snapshot): drop held object pointers
void PlayerInput_ForgetObjects();
// drops the planned and running turret chains (new level)
void PlayerInput_ResetChains();
