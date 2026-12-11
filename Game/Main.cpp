// Main.cpp - entry point of the game (the dedicated server has its own in OpenSOWServer.cpp)
#include "OpenSOWApp.h"
#include <SDL3/SDL_main.h>                          // SDL provides WinMain / main and calls main() below

int main(int argc, char* argv[])
{
    theApp.m_argc = argc;
    theApp.m_argv = argv;
    const int ret = theApp.InitInstance() ? theApp.Run() : 0;
    theApp.ExitInstance();
    return ret;
}
