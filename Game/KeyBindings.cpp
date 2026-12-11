// KeyBindings.cpp - NOT original: the action -> key table, see KeyBindings.h
#include "KeyBindings.h"
#include "SowGlobals.h"
#include "Input.h"
#include "Ini.h"

KeyBinding g_keyBind[NUM_ACTIONS][KEYBIND_SLOTS];

struct ActionDef {
    const char* id;                                     // playerSettings.cfg [Keys] name
    const char* name;                                   // Options label
    KeyBinding  def[KEYBIND_SLOTS];
};

// Turret keys are scan codes of the physical row E R T (Y/Z) U, i.e. E R T Z U on
// a QWERTZ keyboard. DIK_Y is the key labelled Z there.
static const ActionDef kActions[NUM_ACTIONS] = {
    { "Turret1",  "Build turret 1",  { { DIK_Q, 0 }, {} } },
    { "Turret2",  "Build turret 2",  { { DIK_W, 0 }, {} } },
    { "Turret3",  "Build turret 3",  { { DIK_E, 0 }, {} } },
    { "Turret4",  "Build turret 4",  { { DIK_T, 0 }, {} } },
    { "Turret5",  "Build turret 5",  { { DIK_Z, 0 }, {} } },
    { "Air1",     "Air strike 1",    { { DIK_Q, KMOD_SHIFT }, {} } },
    { "Air2",     "Air strike 2",    { { DIK_W, KMOD_SHIFT }, {} } },
    { "Air3",     "Air strike 3",    { { DIK_E, KMOD_SHIFT }, {} } },
    { "Air4",     "Air strike 4",    { { DIK_T, KMOD_SHIFT }, {} } },
    { "Air5",     "Air strike 5",    { { DIK_Z, KMOD_SHIFT }, {} } },
    { "GroupSelect1", "Select group 1", { { DIK_1, 0 }, {} } },
    { "GroupSelect2", "Select group 2", { { DIK_2, 0 }, {} } },
    { "GroupSelect3", "Select group 3", { { DIK_3, 0 }, {} } },
    { "GroupSelect4", "Select group 4", { { DIK_4, 0 }, {} } },
    { "GroupSelect5", "Select group 5", { { DIK_5, 0 }, {} } },
    { "GroupSet1", "Set / reset group 1", { { DIK_1, KMOD_CTRL }, {} } },
    { "GroupSet2", "Set / reset group 2", { { DIK_2, KMOD_CTRL }, {} } },
    { "GroupSet3", "Set / reset group 3", { { DIK_3, KMOD_CTRL }, {} } },
    { "GroupSet4", "Set / reset group 4", { { DIK_4, KMOD_CTRL }, {} } },
    { "GroupSet5", "Set / reset group 5", { { DIK_5, KMOD_CTRL }, {} } },
    { "QueueOrder",  "Queue orders / add (hold)",  { { DIK_LSHIFT, 0 }, {} } },
    { "ForceAttack", "Force attack (hold)",  { { DIK_LCONTROL, 0 }, { DIK_LMENU, 0 } } },
    { "ScrollLeft",  "Scroll left",  { { DIK_LEFT, 0 }, {} } },
    { "ScrollRight", "Scroll right", { { DIK_RIGHT, 0 }, {} } },
    { "ScrollUp",    "Scroll up",    { { DIK_UP, 0 }, {} } },
    { "ScrollDown",  "Scroll down",  { { DIK_DOWN, 0 }, {} } },
    { "NextAdvancer",   "Next advancer",          { { DIK_H, 0 }, { DIK_ADD, 0 } } },
    { "NextDamaged",    "Next unit under fire",   { { DIK_TAB, 0 }, {} } },
    { "CentreSelection","Centre on selection",    { { DIK_NUMPADENTER, 0 }, {} } },
    { "LastEvent",      "Go to last event",       { { DIK_SPACE, 0 }, { DIK_NUMPAD0, 0 } } },
    { "GotoHQ",         "Go to HQ",               { { DIK_BACK, 0 }, {} } },
    { "SelectScreenAll",    "Select all on screen",       { { DIK_MULTIPLY, 0 }, {} } },
    { "SelectScreenAA",     "Select anti-air on screen",  { { DIK_DIVIDE, 0 }, {} } },
    { "SelectScreenGround", "Select ground on screen", { { DIK_SUBTRACT, 0 }, {} } },
    { "SelectSameType", "Select same types on screen", { { DIK_W, KMOD_CTRL }, {} } },
    { "RallyPoint",     "Set rally point",        { { DIK_F, 0 }, {} } },
    { "StepBack",       "Step back (stopped units)", { { DIK_X, 0 }, {} } },
    { "BookmarkGo1", "Go to view 1", { { DIK_NUMPAD1, 0 }, {} } },
    { "BookmarkGo2", "Go to view 2", { { DIK_NUMPAD2, 0 }, {} } },
    { "BookmarkGo3", "Go to view 3", { { DIK_NUMPAD3, 0 }, {} } },
    { "BookmarkGo4", "Go to view 4", { { DIK_NUMPAD4, 0 }, {} } },
    { "BookmarkGo5", "Go to view 5", { { DIK_NUMPAD5, 0 }, {} } },
    { "BookmarkGo6", "Go to view 6", { { DIK_NUMPAD6, 0 }, {} } },
    { "BookmarkGo7", "Go to view 7", { { DIK_NUMPAD7, 0 }, {} } },
    { "BookmarkGo8", "Go to view 8", { { DIK_NUMPAD8, 0 }, {} } },
    { "BookmarkGo9", "Go to view 9", { { DIK_NUMPAD9, 0 }, {} } },
    { "BookmarkSet1", "Store view 1", { { DIK_NUMPAD1, KMOD_SHIFT }, {} } },
    { "BookmarkSet2", "Store view 2", { { DIK_NUMPAD2, KMOD_SHIFT }, {} } },
    { "BookmarkSet3", "Store view 3", { { DIK_NUMPAD3, KMOD_SHIFT }, {} } },
    { "BookmarkSet4", "Store view 4", { { DIK_NUMPAD4, KMOD_SHIFT }, {} } },
    { "BookmarkSet5", "Store view 5", { { DIK_NUMPAD5, KMOD_SHIFT }, {} } },
    { "BookmarkSet6", "Store view 6", { { DIK_NUMPAD6, KMOD_SHIFT }, {} } },
    { "BookmarkSet7", "Store view 7", { { DIK_NUMPAD7, KMOD_SHIFT }, {} } },
    { "BookmarkSet8", "Store view 8", { { DIK_NUMPAD8, KMOD_SHIFT }, {} } },
    { "BookmarkSet9", "Store view 9", { { DIK_NUMPAD9, KMOD_SHIFT }, {} } },
    { "Chat",      "Chat",                { { DIK_RETURN, 0 }, {} } },
    { "Shortcuts", "Shortcuts card",      { { DIK_F1, 0 }, {} } },
    { "Briefing",  "Briefing",            { { DIK_F2, 0 }, {} } },
    { "Pause",     "Pause",               { { DIK_P, 0 }, {} } },
    { "Menu",      "Game menu",           { { DIK_ESCAPE, 0 }, {} } },
    { "QuickSave", "Quick save",          { { DIK_F5, KMOD_SHIFT }, {} } },
    { "QuickLoad", "Quick load",          { { DIK_F5, 0 }, {} } },
    { "Quit",      "Quit game",           { { DIK_F12, 0 }, {} } },
};

const char* Action_Name(int a) { return (unsigned)a < NUM_ACTIONS ? kActions[a].name : ""; }

void KeyBind_Defaults()
{
    for (int a = 0; a < NUM_ACTIONS; ++a)
        for (int s = 0; s < KEYBIND_SLOTS; ++s) g_keyBind[a][s] = kActions[a].def[s];
}

void KeyBind_Load()
{
    KeyBind_Defaults();
    std::string ini = SowIniPath();
    for (int a = 0; a < NUM_ACTIONS; ++a) {
        const std::string v = IniGetString(ini, "Keys", kActions[a].id);
        int k0, m0, k1, m1;
        if (sscanf(v.c_str(), "%d/%d %d/%d", &k0, &m0, &k1, &m1) != 4) continue;
        g_keyBind[a][0].key = (BYTE)k0;  g_keyBind[a][0].mods = (BYTE)(m0 & 7);
        g_keyBind[a][1].key = (BYTE)k1;  g_keyBind[a][1].mods = (BYTE)(m1 & 7);
    }
}

void KeyBind_Save()
{
    std::string ini = SowIniPath();
    for (int a = 0; a < NUM_ACTIONS; ++a) {
        char buf[64];
        sprintf(buf, "%d/%d %d/%d", g_keyBind[a][0].key, g_keyBind[a][0].mods,
                g_keyBind[a][1].key, g_keyBind[a][1].mods);
        IniSetString(ini, "Keys", kActions[a].id, buf);
    }
}

static bool Held(int dik) { return (g_keys[dik & 0xFF] & 0x80) != 0; }

bool KeyBind_IsModifierKey(int dik)
{
    return dik == DIK_LSHIFT || dik == DIK_RSHIFT || dik == DIK_LCONTROL || dik == DIK_RCONTROL ||
           dik == DIK_LMENU || dik == DIK_RMENU;
}

// the other side's key of a modifier (Shift / Ctrl / Alt count on either side)
static int Twin(int dik)
{
    switch (dik) {
    case DIK_LSHIFT:   return DIK_RSHIFT;   case DIK_RSHIFT:   return DIK_LSHIFT;
    case DIK_LCONTROL: return DIK_RCONTROL; case DIK_RCONTROL: return DIK_LCONTROL;
    case DIK_LMENU:    return DIK_RMENU;    case DIK_RMENU:    return DIK_LMENU;
    }
    return dik;
}

int KeyBind_CurrentMods()
{
    int m = 0;
    if (Held(DIK_LSHIFT) || Held(DIK_RSHIFT))     m |= KMOD_SHIFT;
    if (Held(DIK_LCONTROL) || Held(DIK_RCONTROL)) m |= KMOD_CTRL;
    if (Held(DIK_LMENU) || Held(DIK_RMENU))       m |= KMOD_ALT;
    return m;
}

bool Action_Hit(int a, const bool keyHit[256])
{
    if ((unsigned)a >= NUM_ACTIONS) return false;
    const int mods = KeyBind_CurrentMods();
    for (int s = 0; s < KEYBIND_SLOTS; ++s) {
        const KeyBinding& b = g_keyBind[a][s];
        if (!b.key) continue;
        if (KeyBind_IsModifierKey(b.key)) {
            if (keyHit[b.key] || keyHit[Twin(b.key)]) return true;
        } else if (keyHit[b.key] && mods == b.mods)
            return true;
    }
    return false;
}

bool Action_Down(int a)
{
    if ((unsigned)a >= NUM_ACTIONS) return false;
    const int mods = KeyBind_CurrentMods();
    for (int s = 0; s < KEYBIND_SLOTS; ++s) {
        const KeyBinding& b = g_keyBind[a][s];
        if (!b.key) continue;
        if ((Held(b.key) || Held(Twin(b.key))) && (mods & b.mods) == b.mods) return true;
    }
    return false;
}

static void KeyName(int dik, char* buf, int size)
{
    const char* name = NULL;
    switch (dik) {                                      // short names for the modifiers
    case DIK_LSHIFT: case DIK_RSHIFT:     name = "Shift"; break;
    case DIK_LCONTROL: case DIK_RCONTROL: name = "Ctrl"; break;
    case DIK_LMENU: case DIK_RMENU:       name = "Alt"; break;
    case DIK_NUMPADENTER:                 name = "Num Enter"; break;
    }
    const SDL_Scancode sc = Input_DikToScancode(dik);
    if (!name && sc != SDL_SCANCODE_UNKNOWN) {          // keyboard layout name, like GetKeyNameText
        name = SDL_GetKeyName(SDL_GetKeyFromScancode(sc, SDL_KMOD_NONE, false));
        if (!name || !*name) name = SDL_GetScancodeName(sc);
    }
    if (name && *name) SDL_snprintf(buf, size, "%s", name);
    else SDL_snprintf(buf, size, "Key %02X", dik);
}

void KeyBind_Text(const KeyBinding& b, char* buf, int size)
{
    buf[0] = 0;
    if (!b.key) return;
    char name[48];
    KeyName(b.key, name, sizeof name);
    _snprintf(buf, size, "%s%s%s%s",
              (b.mods & KMOD_CTRL) ? "Ctrl+" : "", (b.mods & KMOD_ALT) ? "Alt+" : "",
              (b.mods & KMOD_SHIFT) ? "Shift+" : "", name);
    buf[size - 1] = 0;
}

static bool SameBinding(const KeyBinding& x, const KeyBinding& y)
{
    if (!x.key || !y.key) return false;
    if (KeyBind_IsModifierKey(x.key) || KeyBind_IsModifierKey(y.key))
        return Twin(x.key) == y.key || x.key == y.key;
    return x.key == y.key && x.mods == y.mods;
}

void KeyBind_Assign(int a, int slot, KeyBinding b)
{
    if ((unsigned)a >= NUM_ACTIONS || (unsigned)slot >= KEYBIND_SLOTS) return;
    if (KeyBind_IsModifierKey(b.key)) b.mods = 0;
    for (int o = 0; o < NUM_ACTIONS; ++o)
        for (int s = 0; s < KEYBIND_SLOTS; ++s)
            if (!(o == a && s == slot) && SameBinding(g_keyBind[o][s], b)) g_keyBind[o][s] = KeyBinding();
    g_keyBind[a][slot] = b;
}
