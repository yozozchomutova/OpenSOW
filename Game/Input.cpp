// Input.cpp - see Input.h
#include "Input.h"
#include "KeyCodes.h"

static BYTE  s_keys[256];
static float s_wheel;                            // notches, fractional for smooth wheels

static const struct { SDL_Scancode sc; BYTE dik; } kKeyMap[] = {
    { SDL_SCANCODE_ESCAPE, DIK_ESCAPE },
    { SDL_SCANCODE_1, DIK_1 }, { SDL_SCANCODE_2, DIK_2 }, { SDL_SCANCODE_3, DIK_3 }, { SDL_SCANCODE_4, DIK_4 },
    { SDL_SCANCODE_5, DIK_5 }, { SDL_SCANCODE_6, DIK_6 }, { SDL_SCANCODE_7, DIK_7 }, { SDL_SCANCODE_8, DIK_8 },
    { SDL_SCANCODE_9, DIK_9 }, { SDL_SCANCODE_0, DIK_0 },
    { SDL_SCANCODE_MINUS, DIK_MINUS }, { SDL_SCANCODE_EQUALS, DIK_EQUALS },
    { SDL_SCANCODE_BACKSPACE, DIK_BACK }, { SDL_SCANCODE_TAB, DIK_TAB },
    { SDL_SCANCODE_Q, DIK_Q }, { SDL_SCANCODE_W, DIK_W }, { SDL_SCANCODE_E, DIK_E }, { SDL_SCANCODE_R, DIK_R },
    { SDL_SCANCODE_T, DIK_T }, { SDL_SCANCODE_Y, DIK_Y }, { SDL_SCANCODE_U, DIK_U }, { SDL_SCANCODE_I, DIK_I },
    { SDL_SCANCODE_O, DIK_O }, { SDL_SCANCODE_P, DIK_P },
    { SDL_SCANCODE_LEFTBRACKET, DIK_LBRACKET }, { SDL_SCANCODE_RIGHTBRACKET, DIK_RBRACKET },
    { SDL_SCANCODE_RETURN, DIK_RETURN }, { SDL_SCANCODE_LCTRL, DIK_LCONTROL },
    { SDL_SCANCODE_A, DIK_A }, { SDL_SCANCODE_S, DIK_S }, { SDL_SCANCODE_D, DIK_D }, { SDL_SCANCODE_F, DIK_F },
    { SDL_SCANCODE_G, DIK_G }, { SDL_SCANCODE_H, DIK_H }, { SDL_SCANCODE_J, DIK_J }, { SDL_SCANCODE_K, DIK_K },
    { SDL_SCANCODE_L, DIK_L },
    { SDL_SCANCODE_SEMICOLON, DIK_SEMICOLON }, { SDL_SCANCODE_APOSTROPHE, DIK_APOSTROPHE },
    { SDL_SCANCODE_GRAVE, DIK_GRAVE }, { SDL_SCANCODE_LSHIFT, DIK_LSHIFT },
    { SDL_SCANCODE_BACKSLASH, DIK_BACKSLASH }, { SDL_SCANCODE_NONUSHASH, DIK_BACKSLASH },
    { SDL_SCANCODE_Z, DIK_Z }, { SDL_SCANCODE_X, DIK_X }, { SDL_SCANCODE_C, DIK_C }, { SDL_SCANCODE_V, DIK_V },
    { SDL_SCANCODE_B, DIK_B }, { SDL_SCANCODE_N, DIK_N }, { SDL_SCANCODE_M, DIK_M },
    { SDL_SCANCODE_COMMA, DIK_COMMA }, { SDL_SCANCODE_PERIOD, DIK_PERIOD }, { SDL_SCANCODE_SLASH, DIK_SLASH },
    { SDL_SCANCODE_RSHIFT, DIK_RSHIFT }, { SDL_SCANCODE_KP_MULTIPLY, DIK_MULTIPLY },
    { SDL_SCANCODE_LALT, DIK_LMENU }, { SDL_SCANCODE_SPACE, DIK_SPACE }, { SDL_SCANCODE_CAPSLOCK, DIK_CAPITAL },
    { SDL_SCANCODE_F1, DIK_F1 }, { SDL_SCANCODE_F2, DIK_F2 }, { SDL_SCANCODE_F3, DIK_F3 }, { SDL_SCANCODE_F4, DIK_F4 },
    { SDL_SCANCODE_F5, DIK_F5 }, { SDL_SCANCODE_F6, DIK_F6 }, { SDL_SCANCODE_F7, DIK_F7 }, { SDL_SCANCODE_F8, DIK_F8 },
    { SDL_SCANCODE_F9, DIK_F9 }, { SDL_SCANCODE_F10, DIK_F10 },
    { SDL_SCANCODE_NUMLOCKCLEAR, DIK_NUMLOCK }, { SDL_SCANCODE_SCROLLLOCK, DIK_SCROLL },
    { SDL_SCANCODE_KP_7, DIK_NUMPAD7 }, { SDL_SCANCODE_KP_8, DIK_NUMPAD8 }, { SDL_SCANCODE_KP_9, DIK_NUMPAD9 },
    { SDL_SCANCODE_KP_MINUS, DIK_SUBTRACT },
    { SDL_SCANCODE_KP_4, DIK_NUMPAD4 }, { SDL_SCANCODE_KP_5, DIK_NUMPAD5 }, { SDL_SCANCODE_KP_6, DIK_NUMPAD6 },
    { SDL_SCANCODE_KP_PLUS, DIK_ADD },
    { SDL_SCANCODE_KP_1, DIK_NUMPAD1 }, { SDL_SCANCODE_KP_2, DIK_NUMPAD2 }, { SDL_SCANCODE_KP_3, DIK_NUMPAD3 },
    { SDL_SCANCODE_KP_0, DIK_NUMPAD0 }, { SDL_SCANCODE_KP_PERIOD, DIK_DECIMAL },
    { SDL_SCANCODE_NONUSBACKSLASH, 0x56 },          // DIK_OEM_102
    { SDL_SCANCODE_F11, DIK_F11 }, { SDL_SCANCODE_F12, DIK_F12 },
    { SDL_SCANCODE_KP_ENTER, DIK_NUMPADENTER }, { SDL_SCANCODE_RCTRL, DIK_RCONTROL },
    { SDL_SCANCODE_KP_DIVIDE, DIK_DIVIDE }, { SDL_SCANCODE_PRINTSCREEN, DIK_SYSRQ },
    { SDL_SCANCODE_RALT, DIK_RMENU }, { SDL_SCANCODE_PAUSE, DIK_PAUSE },
    { SDL_SCANCODE_HOME, DIK_HOME }, { SDL_SCANCODE_UP, DIK_UP }, { SDL_SCANCODE_PAGEUP, DIK_PRIOR },
    { SDL_SCANCODE_LEFT, DIK_LEFT }, { SDL_SCANCODE_RIGHT, DIK_RIGHT }, { SDL_SCANCODE_END, DIK_END },
    { SDL_SCANCODE_DOWN, DIK_DOWN }, { SDL_SCANCODE_PAGEDOWN, DIK_NEXT },
    { SDL_SCANCODE_INSERT, DIK_INSERT }, { SDL_SCANCODE_DELETE, DIK_DELETE },
    { SDL_SCANCODE_LGUI, DIK_LWIN }, { SDL_SCANCODE_RGUI, DIK_RWIN }, { SDL_SCANCODE_APPLICATION, DIK_APPS },
};

int Input_ScancodeToDik(SDL_Scancode sc)
{
    for (const auto& k : kKeyMap) if (k.sc == sc) return k.dik;
    return 0;
}

SDL_Scancode Input_DikToScancode(int dik)
{
    for (const auto& k : kKeyMap) if (k.dik == dik) return k.sc;
    return SDL_SCANCODE_UNKNOWN;
}

void Input_Reset()
{
    memset(s_keys, 0, sizeof s_keys);
    s_wheel = 0;
}

void Input_HandleEvent(const SDL_Event& e)
{
    switch (e.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (const int dik = Input_ScancodeToDik(e.key.scancode)) s_keys[dik] = e.key.down ? 0x80 : 0;
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        s_wheel += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
        break;
    }
}

void Input_Read(BYTE keys[256]) { memcpy(keys, s_keys, 256); }

int Input_TakeWheel()
{
    const int n = (int)s_wheel;                  // towards zero
    s_wheel -= (float)n;
    return n;
}

unsigned Input_ControlChar(SDL_Scancode sc)
{
    switch (sc) {
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return '\r';
    case SDL_SCANCODE_ESCAPE:    return 0x1B;
    case SDL_SCANCODE_TAB:       return '\t';
    case SDL_SCANCODE_BACKSPACE: return 8;
    default:                     return 0;
    }
}

// Windows-1250 0x80..0xFF as Unicode (0 = unused)
static const Uint16 kCp1250[128] = {
    0x20AC, 0, 0x201A, 0, 0x201E, 0x2026, 0x2020, 0x2021, 0, 0x2030, 0x0160, 0x2039, 0x015A, 0x0164, 0x017D, 0x0179,
    0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0, 0x2122, 0x0161, 0x203A, 0x015B, 0x0165, 0x017E, 0x017A,
    0x00A0, 0x02C7, 0x02D8, 0x0141, 0x00A4, 0x0104, 0x00A6, 0x00A7, 0x00A8, 0x00A9, 0x015E, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x017B,
    0x00B0, 0x00B1, 0x02DB, 0x0142, 0x00B4, 0x00B5, 0x00B6, 0x00B7, 0x00B8, 0x0105, 0x015F, 0x00BB, 0x013D, 0x02DD, 0x013E, 0x017C,
    0x0154, 0x00C1, 0x00C2, 0x0102, 0x00C4, 0x0139, 0x0106, 0x00C7, 0x010C, 0x00C9, 0x0118, 0x00CB, 0x011A, 0x00CD, 0x00CE, 0x010E,
    0x0110, 0x0143, 0x0147, 0x00D3, 0x00D4, 0x0150, 0x00D6, 0x00D7, 0x0158, 0x016E, 0x00DA, 0x0170, 0x00DC, 0x00DD, 0x0162, 0x00DF,
    0x0155, 0x00E1, 0x00E2, 0x0103, 0x00E4, 0x013A, 0x0107, 0x00E7, 0x010D, 0x00E9, 0x0119, 0x00EB, 0x011B, 0x00ED, 0x00EE, 0x010F,
    0x0111, 0x0144, 0x0148, 0x00F3, 0x00F4, 0x0151, 0x00F6, 0x00F7, 0x0159, 0x016F, 0x00FA, 0x0171, 0x00FC, 0x00FD, 0x0163, 0x02D9,
};

unsigned Input_AnsiToUnicode(BYTE c)
{
    return c < 0x80 ? c : (kCp1250[c - 0x80] ? kCp1250[c - 0x80] : '?');
}

std::string Input_TextToAnsi(const char* utf8)
{
    std::string out;
    size_t left = SDL_strlen(utf8);
    for (Uint32 cp; left && (cp = SDL_StepUTF8(&utf8, &left)) != 0;) {
        if (cp < 0x80) { out += (char)cp; continue; }
        for (int i = 0; i < 128; ++i)
            if (kCp1250[i] == cp) { out += (char)(0x80 + i); break; }
    }
    return out;
}
