// OpenSOWApp.h - application: startup, launcher, main loop
#pragma once
#include "SowCommon.h"

class CGameFrame;

class COpenSOWApp
{
public:
    BOOL InitInstance();
    bool InitDedicated();                            // dedicated server instead of InitInstance + Run
    int  Run();
    void ExitInstance();

    CGameFrame* GetGameFrame();
    bool  RecheckAssets();                           // after "Build assets"

    int       m_argc         = 0;
    char**    m_argv         = NULL;
    CGameFrame* m_pMainWnd   = NULL;
    bool      m_bAssetsReady = false;                // OpenSOWData is built

private:
    bool LocateGameFolder();
    void ParseOptions();
};

extern COpenSOWApp theApp;
