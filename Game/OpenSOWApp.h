// Application object: startup, launcher, main loop
#pragma once
#include "SowCommon.h"

class CGameFrame;

class COpenSOWApp
{
public:
    BOOL InitInstance();
    int  Run();

    CGameFrame* GetGameFrame();
    void SetActive()      { m_bActive = true; }
    void SetInactive()    { m_bActive = false; }
    bool IsActive() const { return m_bActive; }

    HICON LoadIcon(UINT id) const { return ::LoadIconA(m_hInstance, MAKEINTRESOURCEA(id)); }
    bool  RecheckAssets();                           // after "Build assets"

    HINSTANCE m_hInstance    = NULL;
    CWnd*     m_pMainWnd     = NULL;
    CString   m_exeName;                             // exe name without ".exe"
    int       m_exitCode     = 0;
    bool      m_bActive      = false;
    bool      m_bAssetsReady = false;                // OpenSOWData is built

private:
    bool LocateGameFolder();
    void ParseOptions();
    void InitGpu();
};

extern COpenSOWApp theApp;
