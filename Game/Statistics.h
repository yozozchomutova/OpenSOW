// Statistics.h - game state 22: the end-of-mission statistics
// screen (statistic.srf + growing bars for both players' counters).
#pragma once
#include "SowCommon.h"

class CStatistics                                      // screen object
{
public:
    bool Init();
    bool Tick();
    void Draw();
    void DrawBar(int x, int y, int kind, int value, int maxValue, bool done);
    void RowSound(bool done, int row);

    int  m_time;                                       // +0x04  ticks shown (1e6 = skip)
    int  m_budget;                                     // +0x08  bar pixels still to grow this frame
    bool m_step;                                       // +0x0C  a 4-tick step passed this frame
    int  m_stepAcc;                                    // +0x10
    bool m_played[20];                                 // +0x14  row "complete" sound played
    bool m_finished;                                   // +0x28  next click leaves
};

extern CStatistics g_Statistics;

void Statistics_StateHandler();
