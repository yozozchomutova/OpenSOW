# OpenSOW - CMake build (Windows now; Linux / macOS prepared, see below).
# Visual Studio users can keep using OpenSOW.sln; this file is for other IDEs and platforms.
#
#   cmake -S . -B build
#   cmake --build build --config Release
#
# SDL3 is linked statically. By default it is built from source (downloaded once, or the copy
# SDL3/build_sdl3.ps1 left in SDL3/_work). -DOPENSOW_SYSTEM_SDL=ON uses an installed SDL3 instead.
#
# Linux / macOS: OpenSOWServer builds today. The game still has Windows-only parts
# (D3D11 renderer + GDI text, WIC images, Media Foundation video, Win32 launcher),
# listed in OPENSOW_WINDOWS_ONLY below; they need portable replacements first.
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

# ---------------------------------------------------------------------------
# Dedicated server (portable)
# ---------------------------------------------------------------------------
if(OPENSOW_BUILD_SERVER)
    add_executable(OpenSOWServer OpenSOWServer/OpenSOWServer.cpp)
    target_link_libraries(OpenSOWServer PRIVATE enet)
endif()

if(NOT OPENSOW_BUILD_GAME)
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
if(WIN32)
    target_compile_definitions(volk PUBLIC VK_USE_PLATFORM_WIN32_KHR)
endif()
target_link_libraries(volk PUBLIC ${CMAKE_DL_LIBS})

# ---------------------------------------------------------------------------
# Game
# ---------------------------------------------------------------------------
file(GLOB OPENSOW_SOURCES CONFIGURE_DEPENDS Game/*.cpp Game/*.h)

# Still tied to Windows APIs (to be replaced for Linux / macOS)
set(OPENSOW_WINDOWS_ONLY
    Game/Renderer.cpp       # Direct3D 11 + GDI text
    Game/SgvPlayer.cpp      # Media Foundation video
    Game/JpegLoader.cpp     # WIC
    Game/OpenData.cpp       # WIC (PNG sprites)
    Game/AssetBuilder.cpp   # WIC
    Game/LauncherDlg.cpp    # Win32 dialog + GDI
)

add_executable(OpenSOW WIN32 ${OPENSOW_SOURCES})
target_include_directories(OpenSOW PRIVATE Game)
target_link_libraries(OpenSOW PRIVATE enet SDL3::SDL3-static volk)

if(WIN32)
    target_sources(OpenSOW PRIVATE OpenSOW.rc)
    target_compile_definitions(OpenSOW PRIVATE _WINDOWS _MBCS)
    target_link_libraries(OpenSOW PRIVATE d3d11 dxgi d3dcompiler windowscodecs msimg32
                                          mfplat mfreadwrite mfuuid)
    if(MSVC)
        target_compile_options(OpenSOW PRIVATE /MP /sdl)
    endif()
else()
    string(REPLACE ";" "\n  " _list "${OPENSOW_WINDOWS_ONLY}")
    message(WARNING "OpenSOW game: these sources still use Windows APIs and will not compile here yet:\n  ${_list}\n"
                    "Configure with -DOPENSOW_BUILD_GAME=OFF to build only the server.")
endif()
