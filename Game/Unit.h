// Unit.h – the mobile-unit object list (0xA0-byte objects, 1000 per player).
// Made by CreateObject, set up by Init. Each object
// owns up to two parts:
//   +0x04  graphics part, 0x218 bytes (Init, draw)
//   +0x08  body / movement part, 0x174 bytes (draw)
//          its Init fails for the turret types, so turrets have none
// Reconstructed so far: the sentry turrets (types 0x6D..0x71), made by a sentry
// building when its construction ends: target search, rotation, the firing
// sequence with muzzle flash and sound, reload; shots go to Projectile.cpp.
#pragma once
#include "SowCommon.h"
#include "Sprites.h"
#include <vector>

enum { MAX_UNITS = 4000, UNIT_DIRS = 32 };
enum { AIR_HEIGHT = -64 };                             // +0x88 flying height at Init
// [42] (filled): the aircraft hover bob added to the
// flying height by the body draw and the hp bar
int AirBob(int i);
// +0x4C of Init: the anti-air types 1, 2, 3, 0x2A and 0x6E
bool IsAntiAirType(int type);
// the unit grids from the layers + units
void RebuildUnitGrids();

class CMobileUnit                                            // 0xA0 bytes in the original
{
public:
    // Init(cx, cy, player, type, index, id) + graphics part
    bool Init(int cx, int cy, int player, int type);
    // the graphics part at (+0x14, +0x18)
    void Draw(WORD* bits, int pitch);
    // the body part (chassis)
    void DrawBody(WORD* bits, int pitch);              // ground units
    void DrawAirShadow(WORD* bits, int pitch);         // aircraft (+0x4B)
    void DrawAirBody(WORD* bits, int pitch);           // aircraft
    // muzzle flash pass (additive, after every unit's graphics)
    void DrawFlash(WORD* bits, int pitch);
    // per-frame update (g_ticks steps); false = remove the object
    bool Update();
    // the target blink: +0x6C on, +0x70 timer 5, +0x74 phase 1, +0x78 8 toggles
    void StartBlink() { m_blinkOn = true; m_blinkTimer = 5; m_blinkPhase = 1; m_blinkCount = 8; }
    bool m_blinkOn;  int m_blinkTimer, m_blinkPhase, m_blinkCount;

    int  m_cx, m_cy;                                   // +0x0C / +0x10  cell
    int  m_x, m_y;                                     // +0x14 / +0x18  pixels, cell centre
    // multiplayer: the drawn position glides to a corrected m_x / m_y
    float m_smoothX = 0, m_smoothY = 0;
    int  DrawX() const { return m_x + (int)m_smoothX; }
    int  DrawY() const { return m_y + (int)m_smoothY; }
    unsigned m_serial = 0;                             // unique, slots are reused
    bool m_netKill = false;                            // multiplayer client: the server says it died
    void SmoothFrom(int drawnX, int drawnY);           // glide from there
    void NetPlace(int x, int y, int nextCx, int nextCy);
    void NetOrder(int order, int x, int y, bool reverse);
    int  m_type;                                       // +0x40
    int  m_player;                                     // +0x44
    bool m_dead;                                       // +0x2C  (the draw passes skip it)
    // the burning hull left (ground units with _bluesmoke frames)
    // m_dead is set, the object stays until the timer runs out
    bool m_wreck;
    int  m_wreckTimer;                                 // +0x90  0x1AE ticks
    int  m_wreckBlasts;                                // +0x94  2 / 3 / 4 blasts at the end
    bool m_wreckBlown;                                 // +0x98

    // graphics part (0x218)
    int  m_gfxKind;                                    // gfx +0x54  index into g_unitBlue / g_unitGreen
    int  m_gfxFire;                                    // gfx +0x58  index into g_unitFire, -1 none
    int  m_gfxOffX, m_gfxOffY;                         // gfx +0x5C / +0x60
    int  m_gfxFramesPerSeg;                            // gfx +0x50  32 (one per direction)
    int  m_gfxSeg;                                     // gfx +0x94[+0x8C]  animation segment
    int  m_gfxDir;                                     // gfx +0x6C  0..31
    int  m_hp, m_maxHp;                                // +0x30 / +0x34
    int  m_hpBarScale;                                 // original +0x38: 16 ground / 20 air
    int  m_idleTimer;
    int  m_hitTimer;                                   // +0x5C  180 ticks after a hit, Tab key
    bool m_airborne;                                   // +0x4B
    int  m_fireSound;                                  // sound slot, -1 none
    bool m_hasGfx, m_hasBody;                          // parts +0x04 / +0x08 present

    // NOT original: last turn step seen by the drawing, for in-between frames
    struct Turn { int from = -1, dir = -1, start = 0; void See(int now); int Ticks() const; };
    Turn m_gfxTurn, m_bodyTurn;

    // body part (0x174)
    int  m_bodyKind;                                   // body +0x1C  kChNames index
    int  m_bodyDirs, m_bodyDir;                        // body +0x08 / +0x30
    int  m_bodyAnim, m_bodyAnims, m_bodyAnimDelay;     // body +0x44 / +0x48 / +0x50
    int  m_bodySpeed;                                  // body +0x18
    int  m_bodyOffY;                                   // body +0x2C
    int  m_bodyDesiredDir;                             // body +0x34
    int  m_bodyRotTimer, m_bodyRotDelay;               // body +0x38 / +0x3C  (4, 0 for type 40)
    int  m_bodyAnimTimer;                              // body +0x4C

    // movement (body part)
    int  m_id;                                         // +0x3C  map object id, written into the grids
    bool m_selected[3];                                // +0x48  selected by player n
    int  m_order;                                      // body +0xE0  current order type, 0 none, 1 move
    int  m_targetX, m_targetY;                         // body +0x5C / +0x60  pixel target
    int  m_nextCx, m_nextCy;                           // body +0x6C / +0x70  next cell (reserved)
    int  m_repathTimer;                                // body +0x80
    std::vector<POINT> m_line;                         // body +0x98  pixel line to the next cell centre
    int  m_moveAcc;                                    // NOT original: speed table as an accumulator
    int  m_waitTimer;                                  // NOT original: ticks before a stalled body searches again
    int  m_chaseRange;                                 // body +0x154  cells from the target a chase stops at
    int  m_chaseWait;                                  // NOT original: ticks before a failed chase searches again
    std::vector<POINT> m_path;                         // body +0x88 / +0x8C  path cells, own cell first

    // SetOrder(1, x, y, time): the queue (+0xC4) becomes this one order
    void OrderMove(int x, int y);
    // SetOrder(2, x, y): drive straight to (x, y) without a path
    // (type 2 builds the pixel line at once) - a new
    // factory unit leaves its building this way
    void OrderDriveOut(int x, int y);
    // AddOrder(1, x, y): a move appended to the order queue (+0xC4)
    void QueueMove(int x, int y);
    // one cell backwards, keeping the facing; false if moving or the cell is taken
    bool StepBack();
    bool m_reverse = false;                            // driving backwards: the body doesn't turn
    std::vector<POINT> m_orderQueue;                   // body +0xC4 / +0xC8 / +0xCC (type 1 entries after the first)
    // point inside the selection rectangle (+0x1C/+0x20 = -16, +0x24 = 32
    // +0x28 = 30); never for dead units or the sentry turrets
    bool HitTest(int x, int y) const;
    // rectangle overlaps at least a third of the selection rectangle
    bool BoxTest(int x0, int y0, int x1, int y1) const;
    bool Selectable() const { return m_hasBody && !m_dead && !m_airborne && !(m_type >= 0x6D && m_type <= 0x71); }

    // weapon (graphics part)
    struct SeqEntry { int seg, flash, shot, flag; };   // gfx +0xCC + 16 * i
    struct Target { int kind, player, slot; };         // gfx +0x7C (object id); kind 0 none, 1 unit, 2 building
    int  m_reloadTimer, m_reloadBase, m_reloadSpread;  // gfx +0x24 / +0x28 / +0x2C
    int  m_rangeMin, m_rangeMax, m_spread, m_shots;    // gfx +0x18 / +0x1C / +0x20 / +0x30
    int  m_projKind, m_projValue;                      // gfx +0x34 / +0x38
    class CBuilding* m_parent;                         // +0x68  the sentry (its id in the original)
    int  m_wState;                                     // gfx +0x48  0 search, 3 aim, 4 fire, 6 reload
    int  m_desiredDir;                                 // gfx +0x70
    int  m_rotTimer, m_rotDelay;                       // gfx +0x74 / +0x78
    Target m_target;                                   // gfx +0x7C
    int  m_searchTimer;                                // gfx +0x80
    int  m_aimX, m_aimY;                               // gfx +0x84 / +0x88
    int  m_seqIdx, m_seqCount;                         // gfx +0xC4 / +0xC8
    SeqEntry m_seq[8];                                 // gfx +0xCC
    int  m_stepTimer, m_stepDelay;                     // gfx +0x20C / +0x210
    bool m_firing;                                     // gfx +0x214
    Target m_attack;                                   // +0x7C attack order target, kind 0 none
    bool m_chaseDone;                                  // body +0x158  a building target was chased once
    bool m_attackForce;                                // Ctrl/Alt: +0x7C kept after the target is reached
    bool m_attackSticky;                               // NOT original: a player command - +0x7C kept until the
                                                       // target is gone, but higher-priority targets in range
                                                       // are shot first (force ignores the priority)

    // attack order (force = Ctrl/Alt keeps the target, see Unit.cpp)
    void OrderAttack(const Target& t, bool force, bool sticky = false);

    // NOT original: the player's command list. Without Shift a command replaces
    // the list, with Shift it is appended. The head is the command being run;
    // CommandStep starts the next one when it is done.
    enum { CMD_MOVE = 1, CMD_ATTACK, CMD_REPAIR, CMD_UPGRADE, CMD_CAPTURE };
    struct Command {
        int type;
        int x, y;                                      // CMD_MOVE: pixel target
        Target target;                                 // CMD_ATTACK: unit / building, others: building slot
        bool force;                                    // CMD_ATTACK: Ctrl
        class CBuilding* bld;                          // engineer commands: the building (checked by slot)
    };
    std::vector<Command> m_cmds;
    bool m_repairAnnounceReady;                        // NOT original: "repaired" may be announced (re-armed by a player command)
    class CBuilding* m_engGuard;                    // NOT original: a repaired building the advancer keeps watching
    int  m_guardTimer;
    void IssueCommand(const Command& c, bool queue);
    // the end point of the list (or the position): where queued moves start from
    void PlannedPos(int& x, int& y) const;
    // the map point of a command, false if its target is gone
    bool CommandPos(const Command& c, int& x, int& y) const;

    // advancer (type 0x28) engineer part of the body: the action set by
    // and the "weapon" at body +0x104
    // that drops kind 0x13 / 0x14 / 0x15 projectiles on the building
    enum { ENG_NONE = 0, ENG_CAPTURE = 1, ENG_REPAIR = 2, ENG_UPGRADE = 3 };
    int  m_engAction;                                  // body +0xFC
    int  m_engX, m_engY;                               // body +0xF4 / +0xF8  entrance cell centre
    class CBuilding* m_engTarget;                      // body +0x100 (building id in the original)
    int  m_engKind;                                    // body +0x130 projectile kind (0x15 at Init)
    int  m_engState;                                   // body +0x144 weapon state: 0 ready, 2 armed, 6 reload
    int  m_engTimer;                                   // body +0x120 reload timer (base +0x124 = 10)
    int  m_engShots;                                   // body +0x15C sound every 3rd shot
    int  m_engIdle;                                    // body +0x150 "advancer disengaged" counter
    int  m_hoverFrame, m_hoverTimer;                   // body +0x40 / +0x54: the advancer's 32-frame
                                                       // hover loop; never
                                                       // gives it a direction frame
    int  m_bob;                                        // +0x84 hover bob index into AirBob() (0..41)
    bool m_engOnSite;                                  // body +0x14C upgrade: at the building, working
    // repair / upgrade / capture (building)
    void EngineerOrder(class CBuilding* b, int action, bool feedback = true);
    // drop the action
    void EngineerClear() { m_engAction = ENG_NONE; m_engX = m_engY = 0; m_engTarget = NULL; }

private:
    void BodyStep();                                   // one tick
    void EngineerStep();                               // (type 0x28, before BodyStep)
    void ClearOrder();
    bool Die();                                        // false = remove now
    bool WreckStep();                                  // false = remove
    bool PathField(int trim);
    bool StepToward();
    bool RetargetFree();
    bool NextCell();
    void GfxStep();                                    // one tick
    void Aim();
    bool Search();
    bool TargetPos(int& x, int& y) const;
    void Fire(int shot);
    void ChaseAttackTarget();
    void StartCommand(const Command& c);               // NOT original, see m_cmds
    bool CommandDone(const Command& c) const;
    void CommandStep();
    bool FindPriorityTarget(int belowClass, Target& out, int& outClass) const;
};

extern CMobileUnit* g_units[3][MAX_UNITS];
extern int    g_unitCount[3];

// CreateObject(cx, cy, player, type, id): first free slot (id 0)
// NULL on a multiplayer client: the server sends new units, SpawnUnitAt makes them
CMobileUnit* CreateUnitObject(int cx, int cy, int player, int type);
CMobileUnit* SpawnUnitAt(int player, int slot, int type, int x, int y);   // pixels; replaces what was there
void   FreeUnits();
// The unit pass of (for every object), back buffer locked here
void   DrawUnits();
// the flying units (+0x4B): shadows or bodies
void   DrawAirUnits(bool bodies);
// NOT original: the block map of the path search, rebuilt once before the unit steps
void   PrepareUnitStep();
// The unit step of for one player's list: for every object
// false -> +0x10 loss counter and (remove)
void   UpdateUnits(int player);
// the unit with map object id `id` (+0x3C), NULL if gone
CMobileUnit* UnitById(int id);
// The turret's sentry building: set when it is made, NULL once the building is gone
void   SetTurretParent(CMobileUnit* u, class CBuilding* b);
class CBuilding* TurretParent(const CMobileUnit* u);

// the building (alive or ruin) whose footprint holds the cell
class CBuilding* BuildingOnCell(int cx, int cy);
// on every advancer whose action targets building b
void   ClearEngineersOn(const class CBuilding* b, int doneEvent);
// terrain / building block map of the path search (rebuilt every unit step)
bool UnitCellBlocked(int cx, int cy);
void RebuildBlockMap();
// HP indicator pass, drawn into the 16-bit back buffer.
void DrawHealthBars(int player);

// Editor preview of a type facing east: frames drawn at the cell centre + offY; null if none / not loaded
struct UnitPreview
{
    SowFrame body = nullptr, gun = nullptr;
    int bodyOffY = 0, gunOffY = 0;
};
bool GetUnitPreview(int type, int player, UnitPreview& out);
// Gun range of a unit type in cells; false when it has no gun
bool GetUnitRange(int type, int& rangeMin, int& rangeMax);

