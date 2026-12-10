// LauncherDlg.h - start window: background image, four text buttons, GPU choice, version
#pragma once
#include "SowCommon.h"

#define IDD_LAUNCHER 191
#define SOW_PROJECT_VERSION "3.0.0"

class CLauncherDlg
{
public:
    ~CLauncherDlg();
    INT_PTR DoModal();                               // IDOK = start the game, IDCANCEL = quit

private:
    enum { BTN_LAUNCH, BTN_BUILD, BTN_GITHUB, BTN_EXIT, BTN_COUNT };

    static INT_PTR CALLBACK DlgProc(HWND h, UINT msg, WPARAM wp, LPARAM lp);
    void OnInit();
    void OnPaint();
    void OnMouseMove(POINT pt);
    void OnClick(POINT pt);
    int  HitTest(POINT pt) const;
    void StartBuild();                               // confirm, then build on a worker thread
    void OnBuildDone();
    void InitGpuList();
    void OnGpuChanged();

    HWND    m_hWnd  = NULL;
    HBITMAP m_bg    = NULL;
    HFONT   m_font  = NULL;
    HFONT   m_small = NULL;
    HWND    m_gpu   = NULL;                          // GPU drop-down list
    RECT    m_btn[BTN_COUNT] = {};
    int     m_hover = -1;
    bool    m_tracking = false;
    volatile bool m_building = false;
    bool    m_buildOk = false;
    std::string m_buildRoot, m_buildMsg;
};
