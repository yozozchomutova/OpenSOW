// OpenSOWApp.h - application: startup, launcher, main loop
#pragma once
#include "SowCommon.h"

class CGameFrame;

class COpenSOWApp
{
public:
    BOOL InitInstance();
    int  Run();
    void ExitInstance();

    CGameFrame* GetGameFrame();
    bool  RecheckAssets();                           // after "Build assets"

#ifdef _WIN32
    HICON LoadIcon(UINT id) const { return ::LoadIconA(m_hInstance, MAKEINTRESOURCEA(id)); }
    HINSTANCE m_hInstance    = GetModuleHandleA(NULL);   // resources (launcher)
#endif
    int       m_argc         = 0;
    char**    m_argv         = NULL;
    CGameFrame* m_pMainWnd   = NULL;
    bool      m_bAssetsReady = false;                // OpenSOWData is built

private:
    bool LocateGameFolder();
    void ParseOptions();
};

extern COpenSOWApp theApp;
