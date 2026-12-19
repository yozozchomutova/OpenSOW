// LauncherDlg.h - start window: background image, text buttons, monitor and GPU choice, version, dataset manager
#pragma once
#include "SowCommon.h"
#include <atomic>
#include <map>
#include <mutex>

#define SOW_PROJECT_VERSION "4.1.0"

class CLauncherDlg
{
public:
    ~CLauncherDlg();
    int DoModal();                                   // IDOK = start the game, IDCANCEL = quit

private:
    enum { BTN_LAUNCH, BTN_BUILD, BTN_DATASETS, BTN_GITHUB, BTN_EXIT, BTN_COUNT };

    bool Create();
    void Paint();
    void OnMouseMove(int x, int y);
    void OnClick(int x, int y);
    int  HitTest(int x, int y) const;
    int  ComboAt(int x, int y) const;                // closed combo box under (x, y), -1 none
    int  ComboItemAt(int x, int y) const;            // open combo list: item under (x, y), -1 none
    void PaintCombo(int c);
    void StartBuild();                               // confirm, then build on a worker thread
    void OnBuildDone();
    void PaintBuild();                               // overlay with the build progress
    void InitCombos();
    void SelectItem(int c, int i);
    void DrawText(const char* s, const RECT& r, SowFont* font, COLORREF col, UINT fmt, BYTE alpha = 255);
    void DrawShadowText(const char* s, const RECT& r, SowFont* font, COLORREF col, UINT fmt, int off, BYTE alpha = 255);
    static SDL_HitTestResult SDLCALL HitTestCb(SDL_Window* w, const SDL_Point* pt, void* self);

    // "Manage DS": enabled (left) / disabled (right) datasets
    struct DsHit { int list = -1, row = -1, part = -1; };   // part: DS_* in the .cpp
    void OpenDatasets();
    void CloseDatasets();
    void PaintDatasets();
    void DsClick(int x, int y);
    void DsWheel(int x, int y, float dy);
    DsHit DsHitTest(int x, int y) const;
    std::vector<int> DsRows(int list) const;         // indices into Datasets_List()
    SDL_Texture* DsIcon(const std::string& folder, const std::string& dir);

    SDL_Window*   m_window   = NULL;
    SDL_Renderer* m_renderer = NULL;
    SDL_Texture*  m_bg       = NULL;
    SDL_Cursor*   m_hand     = NULL;
    SDL_Cursor*   m_arrow    = NULL;
    SowFont*      m_font     = NULL;
    SowFont*      m_small    = NULL;
    SowFont*      m_bold     = NULL;
    std::map<std::string, SDL_Texture*> m_texts;     // white text, by font + string
    RECT  m_btn[BTN_COUNT] = {};
    int   m_hover = -1;
    int   m_result = 0;                              // IDOK / IDCANCEL once closed

    // drop-downs: COMBO_* in the .cpp, item [0] = auto
    struct Combo { std::vector<std::string> items; int sel = 0; };
    Combo m_combo[2];
    int   m_comboOpen = -1;                          // open drop-down, -1 none
    int   m_comboHover = -1;                         // item under the mouse in the open list

    bool  m_dsOpen = false;
    bool  m_dsChanged = false;
    DsHit m_dsHover;
    int   m_dsScroll[2] = { 0, 0 };                  // first visible row per list
    std::map<std::string, SDL_Texture*> m_icons;     // icon.png by dataset folder (NULL = none)

    std::atomic<bool> m_building{ false };
    std::atomic<bool> m_buildDone{ false };
    bool  m_buildOk = false;
    std::mutex  m_buildLock;                         // guards the two below
    std::string m_buildItem;
    int         m_buildPercent = 0;
    std::string m_buildRoot, m_buildMsg, m_buildVersion;
};
