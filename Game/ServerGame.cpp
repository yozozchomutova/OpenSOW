// ServerGame.cpp - see ServerGame.h
#include "ServerGame.h"
#include "OpenSOWApp.h"
#include "SowGlobals.h"
#include "Briefing.h"
#include "LoadMission.h"
#include "NetGame.h"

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
    return true;
}

void ServerGame_SetAi(int team, bool on) { NetGame_SetServerAi(team, on); }

void ServerGame_Tick()
{
    StepTicks(1);
    InGame_Step(-1);
}

void ServerGame_Execute(int team, const NetProto::Order& o) { NetGame_Execute(team, o); }

std::vector<uint8_t> ServerGame_Snapshot() { return NetGame_MakeSnapshot(); }
