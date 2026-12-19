// ServerGame.cpp - see ServerGame.h
#include "ServerGame.h"
#include "OpenSOWApp.h"
#include "SowGlobals.h"
#include "Briefing.h"
#include "LoadMission.h"
#include "NetGame.h"
#include "NetSync.h"
#include "InGameUI.h"
#include "GameFrame.h"

bool ServerGame_Init(int argc, char** argv)
{
    theApp.m_argc = argc;
    theApp.m_argv = argv;
    return theApp.InitDedicated();
}

void ServerGame_Shutdown() { theApp.ExitInstance(); }

bool ServerGame_Start(const std::vector<uint8_t>& levelFile)
{
    const std::string dir = g_strCDRoot + "Server";
    SowMakeDirs(dir);
    const std::string path = dir + "/level.sowlvl";
    if (!WriteFileBytes(path, levelFile.data(), levelFile.size())) return false;
    g_customLevelPath = path;
    g_curLand = 0;
    g_curProfile = 0;
    if (!LoadMission("", 0)) return false;
    ResetTicks();
    NetSync_ServerReset();
    return true;
}

void ServerGame_SetAi(int team, bool on) { NetGame_SetServerAi(team, on); }

void ServerGame_Tick()
{
    StepTicks(1);
    InGame_Step(-1);
}

void ServerGame_Execute(int team, const NetProto::Order& o) { NetGame_Execute(team, o); }

bool ServerGame_Paused() { return g_paused; }

NetProto::Order ServerGame_PauseOrder(bool on) { return NetGame_PauseOrder(on); }

bool ServerGame_Cheat(int team, const std::string& cheat, int x, int y) { return RunCheat(cheat, team, x, y); }

bool ServerGame_WriteUpdate(NetProto::Writer& w, bool withHash) { return NetSync_WriteUpdate(w, withHash); }

std::vector<uint8_t> ServerGame_Snapshot() { return NetGame_MakeSnapshot(); }
