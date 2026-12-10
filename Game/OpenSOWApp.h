// OpenSOWApp.h - application: startup, launcher, main loop
#pragma once
#include "SowCommon.h"

class CGameFrame;

class COpenSOWApp
{
public:
    BOOL InitInstance();
    int  Run();

    CGameFrame* GetGameFrame();

    HICON LoadIcon(UINT id) const { return ::LoadIconA(m_hInstance, MAKEINTRESOURCEA(id)); }
    bool  RecheckAssets();                           // after "Build assets"

    HINSTANCE m_hInstance    = NULL;
    CWnd*     m_pMainWnd     = NULL;
    bool      m_bAssetsReady = false;                // OpenSOWData is built

private:
    bool LocateGameFolder();
    void ParseOptions();
};

extern COpenSOWApp theApp;
