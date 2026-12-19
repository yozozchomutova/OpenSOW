// LoadMission.cpp – game state 11 "LoadCampaignMission"
//   Reached from the briefing O.K. button (state 25/27). Plays data\levels\mNN.sgv
//   (the MPEG-1 mission intro), then loads level NN and switches to the game (state 7).
//
// state handler GetMapName
// CGame::LoadMission   (level only; LoadLevel is in LevelMap.cpp)
#include "LoadMission.h"
#include "ModLoader.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "CoreInit.h"
#include "Briefing.h"
#include "SgvPlayer.h"
#include "Renderer.h"
#include "Font.h"
#include "LevelMap.h"
#include "Script.h"
#include "Building.h"
#include "Unit.h"
#include "Projectile.h"
#include "InGameUI.h"
#include "PlayerInput.h"
#include "NetGame.h"
#include "Sound.h"
#include "MissionLogic.h"
#include "ComputerPlayer.h"
#include "Aircraft.h"
#include "KeyBindings.h"
#include "LevelEditor.h"

extern int g_70D70C;                                   // reinforcement timer on (Script.cpp)

// ===========================================================================
// GetMapName
// ===========================================================================
std::string GetMapName(int index)
{
    if (index < 0 || index > 30) {
        std::string msg;
        msg = StrFormat("Wrong level to load. Unable to open level %d", index);
        SowMessageBox(msg.c_str());
        index = 1;
    }
    std::string s;
    s = StrFormat("m%02d", index);                          // table of literals
    return s;
}

// ===========================================================================
// CGame::LoadMission(saveName, land)
//    LoadLevel(land, saveName) (see LevelMap.cpp)
//    new game: then the mission script "data\levels\mNN" (mode 1)
//    savegame
//    per profile: (+ i*0x338), (+ i*0x20)
//                 clears 0x78 bytes + i*0x80
//    g_Map.m_dirty = 1, rebuild the occupancy grids, x2
//    extra objects for lands 1 and 4
//    then centres the view on the player's unit of type 100 (+0x94) with
// and ScrollTo.
//  Only the level load is real; the rest needs the unit engine.
// ===========================================================================
// Custom .sowlvl level (land 0 with g_customLevelPath set)
static EditorLevel s_custom;

void EditorLevelToMission(const EditorLevel& L, SowMissionSettings& m)
{
    memset(&m, 0, sizeof m);
    const EditorTeam& t0 = L.teams[0];
    const EditorTeam& t1 = L.teams[1];
    m.a00 = t0.credits;          m.a04 = t1.credits;
    m.a8C = t0.researchPoints;   m.a90 = t1.researchPoints;
    m.v74 = t0.upgradeRate;      m.v78 = t1.upgradeRate;
    m.noType28[0] = t0.advancersDisabled ? 1 : 0;
    m.noType28[1] = t1.advancersDisabled ? 1 : 0;
    m.noType28[2] = L.neutralAdvancersDisabled ? 1 : 0;
    for (int p = 0; p < 2; ++p) {
        const EditorTeam& t = L.teams[p];
        BYTE* flags = p ? m.p1flags : m.p0flags;
        for (int k = 0; k < 5; ++k) flags[k] = t.canBuild[k] ? 1 : 0;
        m.start20[p] = t.aircraft[0];                  // fighters
        m.start1E[p] = t.aircraft[1];                  // bombers
        m.start21[p] = t.aircraft[2];                  // triplers
        m.start1F[p] = t.aircraft[3];                  // carryalls
        m.start22[p] = t.aircraft[4];                  // meteors
    }
    m.gameMode = L.gameMode;
    m.aFC  = L.timeLimit ? 1 : 0;
    m.a100 = L.timeMinutes;
    m.a104 = L.loseOnExpire ? 1 : 0;
}

void EditorUnitToEdt(const EditorUnit& u, EdtUnit& e)
{
    memset(&e, 0, sizeof e);
    e.type = u.type;
    e.player = u.team;
    e.cx = u.tileX;
    e.cy = u.tileY;
    e.hp = BuildingTypeMaxHp(u.type);
    e.healthPct = u.health;
    e.p14 = u.shootsInfiltrators ? 1 : 0;
    int* products = &e.p2;
    for (int i = 0; i < 5; ++i) {
        products[i] = u.production[i].product;
        products[i + 5] = u.production[i].product ? EditorMaxUpgrades(u.type) : 0;
        if (u.production[i].product && u.production[i].unlocked) e.p1 = i + 1;
    }
}

// LoadLevel for a custom level: file, settings, map, gfx
bool LoadCustomLevel(const std::string& path)
{
    ResetFrameEvent();
    std::string error;
    BinJson j;
    EditorLevel L;
    if (LoadLevelAsSowLevel(path, j, error) && EditorLevelFromSowLevel(j, L, error) &&
        (!L.HasMap() || L.mapJpg.empty()))
        error = "The level has no terrain";
    if (error.empty()) {
        s_custom = std::move(L);
        EditorLevelToMission(s_custom, g_mission);
        ApplyMissionSettings(true, 0);
        g_Map.FreeObjects();
        if (!g_Map.LoadTiles(s_custom.tilesW, s_custom.tilesH, s_custom.cameraX, s_custom.cameraY, s_custom.tiles))
            error = "Bad map size";
        else if (!LoadLevelGfxFromMemory(s_custom.mapJpg, s_custom.overlay, s_custom.OverlayW(), s_custom.OverlayH()))
            error = "The terrain picture is damaged";
    }
    g_lastLevel = 0;                                   // not a campaign land; campaign gfx reload next time
    SetFrameEvent();
    if (!error.empty()) {
        SowMessageBox(("Cannot load the level:\n" + path + "\n" + error).c_str());
        return false;
    }
    LevelInitPanels();
    if (!g_dedicated) SetGameTrees(GrowTrees(s_custom.trees));
    Mods_GameLoad(&j);
    SowLog("LoadLevel: custom %s %dx%d cells, %d units", path.c_str(), g_Map.m_w, g_Map.m_h, (int)s_custom.units.size());
    return true;
}

// Mission script part for a custom level: credits, air strikes, units
static void CreateCustomUnits()
{
    ApplyMissionSettings(true, 1);
    g_edtObjects.clear();
    g_edtUnits.clear();
    int failed = 0;
    for (const EditorUnit& u : s_custom.units) {
        if ((unsigned)u.team > 2) continue;
        if (!EditorIsBuilding(u.type)) {
            if (u.type == 0x28 && g_mission.noType28[u.team] == 1) continue;
            if (!CreateUnitObject(u.tileX, u.tileY, u.team, u.type)) ++failed;
            continue;
        }
        EdtUnit e;
        EditorUnitToEdt(u, e);
        if (!CreateEdtBuilding(e)) { ++failed; continue; }
        g_edtUnits.push_back(e);
    }
    if (failed) SowLog("Custom level: %d units not created (bad type or team list full)", failed);
    LinkAdvancers();
}

bool LoadMission(const std::string& saveName, int land)
{
    g_paused = false;
    const bool custom = land == 0 && !g_customLevelPath.empty();
    FreeProjectiles();                                 // part of ResetGame
    FreeUnits();
    FreeBuildings();
    FreeAircraft();
    FreeClouds();
    PlayerInput_ResetChains();
    g_Sound.SetActive(false);                          // no sounds while loading
    if (custom ? !LoadCustomLevel(g_customLevelPath) : !LoadLevel(land, saveName))
        return false;
    g_Sound.SetActive(true);
    for (int p = 0; p < 3; ++p)                        // 0x78 bytes + p*0x80
        memset(&g_playerStats[p][1], 0, 0x78);
    ResetComputerPlayers();                            // lists
    if (saveName.empty()) {
        ResetTicks();
        CScript script;
        if (custom) CreateCustomUnits();
        else if (!script.Load("data/levels/" + GetMapName(land), 1))   // objects + buildings
            return false;
    } else
        SowLog("LoadMission: savegame %s not reconstructed", saveName.c_str());

    SetCloudLevel(g_settings[(unsigned)g_curProfile < MAX_PLAYERS ? g_curProfile : 0].clouds);
    // extra objects for lands 1 and 4: carryalls that land the opening forces
    // (+0x88 payload / x shift)
    if (saveName.empty() && !g_71CEFB && (unsigned)g_curProfile < MAX_PLAYERS) {
        if (land == 1) {
            LaunchAircraft(AIR_CARRYALL, 0x620, 0x6E0, g_curProfile, 12, -200);
            LaunchAircraft(AIR_CARRYALL, 0x6E0, 0x720, g_curProfile, 12,  200);
        } else if (land == 4) {
            LaunchAircraft(AIR_CARRYALL, 0x360, 0x0E0, g_curProfile, 0x11, -300);
        }
    }

    // Centre the view on the player's HQ: the first building of type 100 (+0x94),
    // at the middle of its footprint (+0x04/+0x08 cell, +0x14/+0x18 size).
    ResetZoom();
    g_Map.ScrollTo(g_Map.m_viewX[0], g_Map.m_viewY[0], g_curProfile);   // .map start camera
    int me = g_curProfile;
    for (int i = 0; (unsigned)me < MAX_PLAYERS && i < g_buildingCount[me]; ++i) {
        CBuilding* b = GetBuilding(me, i);
        if (b && b->m_type == 100) {
            int x = (b->m_cx * 2 + b->m_w) * MAP_CELL / 2;
            int y = (b->m_cy * 2 + b->m_h) * MAP_CELL / 2;
            g_Map.SetHome(x, y, me);
            g_Map.ScrollTo(g_Map.m_p08[me], g_Map.m_p14[me], me);
            break;
        }
    }
    g_Map.m_dirty = 1;
    int n = 0;
    for (int p = 0; p < MAX_PLAYERS; ++p) n += g_buildingCount[p];
    SowLog("LoadMission: land %d, %d buildings", land, n);
    Mods_PostLevelLoad();
    return true;
}

// ===========================================================================
// state 7: the game (reference: Decompiled/17_InGameTick.cpp)
//    1. first frame: level music level01..04.wav
//    2. the tick ring: every tick of phase 0 (once per game second):
// reinforcements
//         mission script, the 7 occupancy grids, labs and mines
//    3. cursor animation, chat line timers
// (empty), network
//    4. per player 0..2: input (local) or computer player (0 / 1)
//       wind power, buildings, aircraft, units, projectiles
//    5. network sync; the object lists: meteor showers
//       effects
// clouds
//    6. panels (players 0..), CheckMissionEnd
//       (single game), the advancer respawn, hover id
//    7. CLevelMap::Draw and the render (false -> false)
//       then the draw-list flip unless state 7 left
// ===========================================================================
// Game logic of one frame (g_ticks ticks); localPlayer -1 = no local input (dedicated server)
void InGame_Step(int localPlayer, bool input)
{
    const bool sim = !g_paused;                        // paused: only the local input runs
    // 2. the tick ring
    for (int t = 0; sim && t < g_ticks && t < TICK_RING; ++t) {
        if (g_tickRing[t] != 0) continue;              // phase 0 only
        if (g_70D70C && !g_71CEFB) TimeLimitStep();
        MissionScriptStep();
        // rebuild the grids from the layers + units (the
        // position / reservation ones; the others aren't used here)
        RebuildUnitGrids();
        EconomyStep();
    }
    // ---- 3. ----
    // cursor frame every 4 ticks: GameFrame.cpp (g_cursorFrame)
    // chat lines: network game only

    // 4. per player
    const bool netGame = NetGame_Active() || g_dedicated;
    NetGame_Update();                                  // orders from the server
    PrepareUnitStep();                                 // NOT original: path-search block map
    for (int p = 0; p < MAX_PLAYERS; ++p) {
        if (p == localPlayer && input) {
            // mouse / input record / controller
            // (keys, mouse)
            // keys scroll keyScroll * ticks; ScrollBy applies it twice.
            const SowSettings& set = g_settings[g_curProfile];
            int kx = 0, ky = 0;
            if (!ChatTyping()) {                       // keys aren't read while typing
            if (Action_Down(ACT_SCROLL_LEFT))  kx--;   // NOT original: bindable (KeyBindings.h)
            if (Action_Down(ACT_SCROLL_RIGHT)) kx++;
            if (Action_Down(ACT_SCROLL_UP))    ky--;
            if (Action_Down(ACT_SCROLL_DOWN))  ky++;
            }
            int dx = g_ticks * kx * set.keyScroll;
            int dy = g_ticks * ky * set.keyScroll;
            if (dx || dy) g_Map.ScrollBy(dx, dy, g_curProfile);
            UpdateInGameUI();                          // panel keys / Update / HitTest
            UnitsMouseInput(p);
        }
        if (!sim) continue;
        if (p != localPlayer && g_prevSelection == -1 && !g_71CEFB && p != 2 && (!netGame || NetGame_AiControls(p))) {
            ComputerPlayer(p);
        }
        UpdatePower(p);                                // wind plants
        UpdateBuildings(p);
        UpdateAircraft(p);
        UpdateUnits(p);
        UpdateProjectiles(p);
    }
    if (!sim) return;
    // 5. the object lists
    // meteor showers  and  are
    // not reconstructed; the effect lists are one list here, except the air
    // effects (Aircraft.cpp)
    UpdateWreckSmoke();
    UpdateEffects();
    UpdateAirEffects();
    UpdateClouds();
    // ---- 6. ----
    if (g_prevSelection == -1 && localPlayer >= 0) CheckMissionEnd();
    RespawnAdvancers();
    Mods_UpdateTicks(g_ticks);
}

// bottom-center pause label on a dark box
static void DrawPauseBanner()
{
    static SowFont* s_font = Font_Create(0x1C, true, "Courier New CE", false);
    const char* t = "P A U Z A";
    const SIZE sz = Gfx::TextSize(t, s_font);
    const int x = g_screenW / 2 - sz.cx / 2, y = g_screenH - sz.cy - 90;
    const RECT box = { x - 16, y - 6, x + sz.cx + 16, y + sz.cy + 6 };
    Gfx::Fill(box, Gfx::Rgba(0, 0, 0, 170), Gfx::BLEND_ALPHA);
    Gfx::TextAt(x, y, t, s_font, Gfx::White);
}

static int LocalPlayer() { return (unsigned)g_curProfile < MAX_PLAYERS ? g_curProfile : 0; }

bool InGame_StateHandler()
{
    if (g_49FBAC) {                                    // first frame after SetGameState
        g_49FBAC = 0;
        static const char* const kMusic[4] = { "level01.wav", "level02.wav", "level03.wav", "level04.wav" };
        g_Sound.PlayMusic(kMusic[Random(4)]);          // (kept while a level track is current)
        g_Map.m_dirty = 1;
    }
    const int localPlayer = LocalPlayer();
    CheckZoom(localPlayer);
    InGame_Step(localPlayer);
    InGame_Draw();
    // ESC and the other keys: UpdateInGameUI (InGameUI.cpp)
    return true;
}

void InGame_StepBehindMenu(int state)
{
    // options, ESC menu, briefing
    if (!NetGame_Active() || (state != 14 && state != 20 && state != 26)) return;
    InGame_Step(LocalPlayer(), false);
}

void InGame_Draw()
{
    const int localPlayer = LocalPlayer();
    g_Map.m_dirty = 1;                                // NOT original: no map-object layer, redraw each frame
    BeginWorldView();                                  // zoomed world layer
    g_Map.Draw();
    Mods_DrawGround();                                 // e.g. water
    DrawTreeShadows();
    DrawBuildings();                                   // building pass
    DrawUnits();                                       // unit pass + trees
    DrawAirStrikeMarkers();                            // queued air strike targets
    DrawAircraftShadows();
    DrawCloudShadows();
    DrawAirUnits(false);
    Mods_DrawSky();                                    // e.g. smoke
    Gfx::LightPoint();                                 // mod lights shine on everything above
    DrawProjectiles();
    DrawAirUnits(true);                                // above the projectiles
    DrawHealthBars(localPlayer);                       // raster pass
    DrawAircraft();                                    // sorted by y + air effects
    DrawSatLasers();                                   // satellite lasers
    Mods_DrawEffects();                                // e.g. lights of the explosions
    DrawSelection(localPlayer);                        // drag-selection rectangle
    DrawBuildingSelection(localPlayer);                // selected building/tower overlay
    DrawSentryPlacement(localPlayer);                  // sentry footprint
    DrawClouds();                                      // additive, y - 200
    NetGame_DrawCursors();                             // other players' cursors
    // map objects from the .edt aren't reconstructed: a cross each
    const WORD cyan = SowSurface::Color(RGB(0, 200, 255));
    for (size_t i = 0; i < g_edtObjects.size(); ++i) {
        const EdtObject& o = g_edtObjects[i];
        int x = o.x - g_scrollX, y = o.y - g_scrollY;
        if (x < -20 || y < -20 || x > g_screenW + 20 || y > g_screenH + 20) continue;
        ScreenLine(x - 6, y - 6, x + 6, y + 6, cyan, 2);
        ScreenLine(x + 6, y - 6, x - 6, y + 6, cyan, 2);
    }
    EndWorldView();
    DrawInGameUI();                                    // panel/cursor layer
    if (g_paused) DrawPauseBanner();
}

// ---------------------------------------------------------------------------
//  ESC edge (the original tests the profile key table +0x65 == 1, "pressed this frame")
// ---------------------------------------------------------------------------
static BYTE s_prevEsc;                                 // NOT original
static bool EscHit()
{
    bool hit = (g_keys[DIK_ESCAPE] & 0x80) && !(s_prevEsc & 0x80);
    s_prevEsc = g_keys[DIK_ESCAPE];
    return hit;
}

// ===========================================================================
// state 11 handler
// ===========================================================================
bool LoadMission_StateHandler()
{
    if (g_49FBAC) {                                    // first frame after SetGameState
        g_49FBAC = 0;
        ResetFrameEvent();

        int land = g_curLand;
        if ((unsigned)(land - 1) <= 22) {              // lands 1..23 have mNN.sgv
            std::string file;
            file = StrFormat("data/levels/m%02d.sgv", land);
            g_Video.Open(file, 0, 0);
        }
        s_prevEsc = g_keys[DIK_ESCAPE];                // NOT original: ignore an ESC held over
    }

    // CGameFrame::UpdateMouse / profile key table
    bool esc = EscHit();
    if (!g_mouse.clicked && !esc && g_Video.Update()) {
        Gfx::Fill(RECT{ 0, 0, g_screenW, g_screenH }, Gfx::Rgba(0, 0, 0), Gfx::BLEND_OPAQUE);
        g_Video.DrawGpu(true);
        return true;
    }

    g_Video.Close();
    // FreeSaveList and ResetGame belong to the in-game engine
    if (!LoadMission(std::string(""), g_curLand)) {
        SetGameState(28);                              // NOT original: the original carries on
        return true;
    }
    LoadConfig(&g_settings[g_curProfile]);
    SetGameState(7);
    return true;
}
