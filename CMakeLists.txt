# OpenSOW - CMake build (Windows, Linux, macOS).
# Visual Studio users can keep using OpenSOW.sln; this file is for other IDEs and platforms.
#
#   cmake -S . -B build
#   cmake --build build --config Release
#
# SDL3 is linked statically. By default it is built from source (downloaded once, or the copy
# SDL3/build_sdl3.ps1 left in SDL3/_work). -DOPENSOW_SYSTEM_SDL=ON uses an installed SDL3 instead.
#
# Everything else is compiled into the executable: ENet, volk, stb_image / stb_image_write /
# stb_truetype and pl_mpeg (ThirdParty/). Runtime needs only the Vulkan loader of the GPU
# driver (MoltenVK on macOS; without it the game falls back to the SDL window surface)
# and a TrueType font (system fonts, or OpenSOWData/Fonts).
cmake_minimum_required(VERSION 3.16)
project(OpenSOW LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

option(OPENSOW_BUILD_GAME   "Build the game"             ON)
option(OPENSOW_BUILD_SERVER "Build the dedicated server" ON)
option(OPENSOW_SYSTEM_SDL   "Use an installed SDL3 (find_package) instead of building it" OFF)
set(OPENSOW_SDL_VERSION "3.4.22" CACHE STRING "SDL3 release built from source")

# ---------------------------------------------------------------------------
# ENet (networking, game + server)
# ---------------------------------------------------------------------------
add_library(enet STATIC
    ENet/callbacks.c ENet/compress.c ENet/host.c ENet/list.c
    ENet/packet.c ENet/peer.c ENet/protocol.c
    $<IF:$<BOOL:${WIN32}>,ENet/win32.c,ENet/unix.c>)
target_include_directories(enet PUBLIC ENet/include)
if(WIN32)
    target_compile_definitions(enet PRIVATE _WINSOCK_DEPRECATED_NO_WARNINGS)
    target_link_libraries(enet PUBLIC ws2_32 winmm)
else()
    target_compile_definitions(enet PRIVATE HAS_FCNTL=1 HAS_POLL=1 HAS_GETADDRINFO=1 HAS_GETNAMEINFO=1
        HAS_INET_PTON=1 HAS_INET_NTOP=1 HAS_MSGHDR_FLAGS=1 HAS_SOCKLEN_T=1)
endif()

if(NOT OPENSOW_BUILD_GAME AND NOT OPENSOW_BUILD_SERVER)
    return()
endif()

# ---------------------------------------------------------------------------
# SDL3 (static)
# ---------------------------------------------------------------------------
if(OPENSOW_SYSTEM_SDL)
    find_package(SDL3 REQUIRED CONFIG COMPONENTS SDL3-static)
else()
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(_sdl_local "${CMAKE_CURRENT_SOURCE_DIR}/SDL3/_work/SDL3-${OPENSOW_SDL_VERSION}")
    if(EXISTS "${_sdl_local}/CMakeLists.txt" AND NOT FETCHCONTENT_SOURCE_DIR_SDL3)
        set(FETCHCONTENT_SOURCE_DIR_SDL3 "${_sdl_local}")
    endif()
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)
    endif()
    FetchContent_Declare(SDL3
        URL "https://github.com/libsdl-org/SDL/releases/download/release-${OPENSOW_SDL_VERSION}/SDL3-${OPENSOW_SDL_VERSION}.tar.gz")
    FetchContent_MakeAvailable(SDL3)
endif()

# ---------------------------------------------------------------------------
# Vulkan (headers + volk; no import lib, vulkan-1.dll comes with the GPU driver)
# ---------------------------------------------------------------------------
add_library(volk STATIC Vulkan/volk/volk.c)
target_include_directories(volk PUBLIC Vulkan/include Vulkan/volk)
target_compile_definitions(volk PUBLIC VK_NO_PROTOTYPES)
target_link_libraries(volk PUBLIC ${CMAKE_DL_LIBS})

# ---------------------------------------------------------------------------
# Game code (everything but main(); the dedicated server uses a part of it)
# ---------------------------------------------------------------------------
file(GLOB OPENSOW_SOURCES CONFIGURE_DEPENDS Game/*.cpp Game/*.h)
list(FILTER OPENSOW_SOURCES EXCLUDE REGEX "/Game/Main\\.cpp$")

# Single-header libraries (stb, pl_mpeg)
add_library(thirdparty STATIC ThirdParty/ThirdParty.c)
target_include_directories(thirdparty PUBLIC ThirdParty)
if(NOT WIN32)
    target_link_libraries(thirdparty PUBLIC m)
endif()

# ---------------------------------------------------------------------------
# Game
# ---------------------------------------------------------------------------
if(OPENSOW_BUILD_GAME)
    add_library(opensow_core STATIC ${OPENSOW_SOURCES})
    target_include_directories(opensow_core PUBLIC Game)
    target_link_libraries(opensow_core PUBLIC enet SDL3::SDL3-static volk thirdparty)
    if(WIN32)
        target_compile_definitions(opensow_core PUBLIC _MBCS)
        if(MSVC)
            target_compile_options(opensow_core PRIVATE /MP /sdl)
        endif()
    endif()

    add_executable(OpenSOW WIN32 MACOSX_BUNDLE Game/Main.cpp)
    target_link_libraries(OpenSOW PRIVATE opensow_core)
    if(WIN32)
        target_sources(OpenSOW PRIVATE OpenSOW.rc)
        target_compile_definitions(OpenSOW PRIVATE _WINDOWS)
    endif()
endif()

# ---------------------------------------------------------------------------
# Dedicated server (console; runs the game logic, needs the OpenSOWData folder)
# Headless: no renderer, sound, video or UI files and no SDL library (SDL headers only).
# OpenSOWServer/ServerStubs.cpp and ServerSdl.cpp stand in for what the game logic calls.
# ---------------------------------------------------------------------------
if(OPENSOW_BUILD_SERVER)
    set(OPENSOW_SERVER_SOURCES ${OPENSOW_SOURCES})
    foreach(f Renderer LevelEditorWindows LevelEditorMask MainMenu Intro SgvPlayer LauncherDlg InGameMenu
              Sound SpriteFont Font UiWindow UiButton Input KeyBindings Options GameFrame States
              WinLose Statistics NetworkLobby)
        list(FILTER OPENSOW_SERVER_SOURCES EXCLUDE REGEX "/Game/${f}\\.cpp$")
    endforeach()
    add_executable(OpenSOWServer OpenSOWServer/OpenSOWServer.cpp OpenSOWServer/ServerStubs.cpp
                   OpenSOWServer/ServerSdl.cpp ${OPENSOW_SERVER_SOURCES})
    target_include_directories(OpenSOWServer PRIVATE Game)
    find_package(Threads REQUIRED)
    target_link_libraries(OpenSOWServer PRIVATE enet SDL3::Headers thirdparty Threads::Threads ${CMAKE_DL_LIBS})
    if(WIN32)
        target_compile_definitions(OpenSOWServer PRIVATE _MBCS)
        if(MSVC)
            target_compile_options(OpenSOWServer PRIVATE /MP /sdl)
        endif()
    endif()
endif()
