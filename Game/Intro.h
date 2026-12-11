// Intro.h - game state 23: logo slideshow shown after the loading
// screen: CI.srf, CS.srf, presents.srf, nazov.srf, each with uvod.wav.
#pragma once
#include "SowCommon.h"

class CIntro                                           // screen object
{
public:
    bool Init();
    bool Tick();
    void Draw();

    int m_time;                                        // +0x04  ticks shown (1/60 s)
    int m_stage;                                       // +0x08  0..8
};

extern CIntro g_Intro;

void Intro_StateHandler();
