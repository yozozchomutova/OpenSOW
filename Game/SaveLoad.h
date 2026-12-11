// SaveLoad.h – the load / save screen (states 12 / 13 in game, 17 / 18 from the
// main menu) and the savegame files. Reference: Decompiled/27_SaveLoad.cpp.
#pragma once
#include "SowCommon.h"
#include "Sprites.h"
#include "UiButton.h"
#include <vector>

class CProjectile;

class CSaveLoadMenu
{
public:
    enum { SLOTS = 10, THUMB_W = 160, THUMB_H = 120 };

    bool Init(bool load);
    void Update();
    void Draw();
    void CaptureThumbnail();                           // (ESC menu, before it darkens the frame)
    bool LoadPreview(int slot);
    void FreeLights();

    int     m_hover = -1;                              // +0x04
    int     m_prevHover = -1;                          // +0x08
    int     m_active = -1;                             // +0x0C
    bool    m_load = true;                             // +0x10
    bool    m_used[SLOTS] = {};                        // +0x11
    std::string m_label[SLOTS];                        // +0x1C
    std::string m_name[SLOTS];                         // +0x44
    std::string m_time[SLOTS];                         // +0x6C
    std::string m_date[SLOTS];                         // +0x94
    CSowButton m_action;                               // +0xBC
    CSowButton m_back;                                 // +0x11C
    WORD    m_thumb[THUMB_W * THUMB_H] = {};           // +0x18C
    std::vector<CProjectile*> m_lights;                // (shared with the main menu there)
};
extern CSaveLoadMenu g_saveMenu;

// name / time / date of a slot's.info; false when missing or damaged
bool ReadSlotInfo(int slot, std::string* name, std::string* time, std::string* date);
bool SaveGameSlot(const std::string& name, int slot);
bool LoadGameSlot(int slot);

// (states 12 / 17) and (states 13 / 18)
void SaveLoad_StateHandler(bool load);
// WM_CHAR while the screen collects typing (-> queue)
void SaveLoadChar(UINT ch);
