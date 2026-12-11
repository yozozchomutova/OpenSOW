// CoreInit.h – engine setup called from CGameFrame::Init (see CoreInit.cpp)
#pragma once
#include "SowCommon.h"

bool  InitCore();
void  ShutdownCore();

void  ResetFrameEvent();
void  SetFrameEvent();
void  BuildColorTables();
struct SowSettings;
bool  LoadConfig(SowSettings* settings);        // (+ sound settings)
bool  SaveConfig(const SowSettings* settings);
void  LoadDefaultConfig(SowSettings* settings);
WORD  Random(WORD n);                           // g_pRandom[g_randomPos++] % n
