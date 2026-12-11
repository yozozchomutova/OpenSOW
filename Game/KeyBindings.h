// KeyBindings.h - NOT original. Every in-game keyboard input is an ACTION; each
// action has two bindings (primary / alternate), each a key (DIK_* scan code)
// plus a modifier mask. Bindings are kept in playerSettings.cfg [Keys] and edited in
// the Options screen (key bindings column).
#pragma once
#include "SowCommon.h"

enum KeyMod { KMOD_SHIFT = 1, KMOD_CTRL = 2, KMOD_ALT = 4 };

enum GameAction {
    // sentry guns (panel order, first = cheapest) and air strikes (panel list order)
    ACT_TURRET_1, ACT_TURRET_2, ACT_TURRET_3, ACT_TURRET_4, ACT_TURRET_5,
    ACT_AIR_1, ACT_AIR_2, ACT_AIR_3, ACT_AIR_4, ACT_AIR_5,
    // unit groups
    ACT_GROUP_SELECT_1, ACT_GROUP_SELECT_2, ACT_GROUP_SELECT_3, ACT_GROUP_SELECT_4, ACT_GROUP_SELECT_5,
    ACT_GROUP_SET_1, ACT_GROUP_SET_2, ACT_GROUP_SET_3, ACT_GROUP_SET_4, ACT_GROUP_SET_5,
    // held modifiers of the mouse orders
    ACT_QUEUE_ORDER, ACT_FORCE_ATTACK,
    // map scrolling (held)
    ACT_SCROLL_LEFT, ACT_SCROLL_RIGHT, ACT_SCROLL_UP, ACT_SCROLL_DOWN,
    // selection / view
    ACT_NEXT_ADVANCER, ACT_NEXT_DAMAGED, ACT_CENTRE_SELECTION, ACT_LAST_EVENT, ACT_GOTO_HQ,
    ACT_SELECT_SCREEN_ALL, ACT_SELECT_SCREEN_AA, ACT_SELECT_SCREEN_GROUND, ACT_SELECT_SAME_TYPE,
    ACT_RALLY_POINT, ACT_STEP_BACK,
    ACT_BOOKMARK_GO_1, ACT_BOOKMARK_GO_2, ACT_BOOKMARK_GO_3, ACT_BOOKMARK_GO_4, ACT_BOOKMARK_GO_5,
    ACT_BOOKMARK_GO_6, ACT_BOOKMARK_GO_7, ACT_BOOKMARK_GO_8, ACT_BOOKMARK_GO_9,
    ACT_BOOKMARK_SET_1, ACT_BOOKMARK_SET_2, ACT_BOOKMARK_SET_3, ACT_BOOKMARK_SET_4, ACT_BOOKMARK_SET_5,
    ACT_BOOKMARK_SET_6, ACT_BOOKMARK_SET_7, ACT_BOOKMARK_SET_8, ACT_BOOKMARK_SET_9,
    // game
    ACT_CHAT, ACT_SHORTCUTS, ACT_BRIEFING, ACT_PAUSE, ACT_MENU,
    ACT_QUICK_SAVE, ACT_QUICK_LOAD, ACT_QUIT,
    NUM_ACTIONS
};

struct KeyBinding { BYTE key; BYTE mods; };            // key 0 = unbound
enum { KEYBIND_SLOTS = 2 };

extern KeyBinding g_keyBind[NUM_ACTIONS][KEYBIND_SLOTS];

const char* Action_Name(int action);                    // shown in the Options screen
void KeyBind_Defaults();
void KeyBind_Load();                                    // playerSettings.cfg [Keys] (missing = default)
void KeyBind_Save();

int  KeyBind_CurrentMods();                             // modifiers held now (g_keys)
bool KeyBind_IsModifierKey(int dik);
// pressed this frame: keyHit[] are the caller's key edges; the modifiers must match exactly
// (a binding that is itself a modifier key ignores the others)
bool Action_Hit(int action, const bool keyHit[256]);
// held now: the key and (at least) its modifiers
bool Action_Down(int action);

// "Ctrl+Shift+E", "" when unbound
void KeyBind_Text(const KeyBinding& b, char* buf, int size);
// assigns b to (action, slot) and clears the same binding anywhere else
void KeyBind_Assign(int action, int slot, KeyBinding b);
