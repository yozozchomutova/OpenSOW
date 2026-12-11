// Input.h - keyboard + mouse wheel from SDL3 events (replaces Raw Input).
// Keys are kept as DIK_* scan codes (KeyCodes.h) so g_keys[] and saved bindings stay the same.
#pragma once
#include "Platform.h"
#include <string>

void Input_Reset();                              // focus lost: release all keys
void Input_HandleEvent(const SDL_Event& e);      // key and wheel events
void Input_Read(BYTE keys[256]);                 // key states, 0x80 = down
int  Input_TakeWheel();                          // whole wheel notches since the last call (+ = away)

int          Input_ScancodeToDik(SDL_Scancode sc);   // 0 = not mapped
SDL_Scancode Input_DikToScancode(int dik);

// Text entry (was WM_CHAR): control char for Enter / Esc / Tab / Backspace, else 0
unsigned Input_ControlChar(SDL_Scancode sc);
// UTF-8 text -> Windows-1250 bytes (the game's fonts); unknown characters dropped
std::string Input_TextToAnsi(const char* utf8);
// One Windows-1250 byte as Unicode
unsigned Input_AnsiToUnicode(BYTE c);
