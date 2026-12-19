// LoadingScreen.h – game state 3: shows data\pictures\adapting.srf with a
// loading bar and loads every unit, building and effect sprite from the package.
#pragma once
#include "SowCommon.h"
#include "Sprites.h"

// --- unit sprite tables (index = position in the name lists in LoadingScreen.cpp) ---
enum { UNIT_KINDS = 25, CH_KINDS = 6, BOOM_KINDS = 17, FIRE_KINDS = 9, BUILD_KINDS = 12 };

extern SowFrame g_unitBlue [UNIT_KINDS][150];          // Units\<n>_blue
extern SowFrame g_unitGreen[UNIT_KINDS][150];          // Units\<n>_gren
extern SowFrame g_unitShadow[UNIT_KINDS][150];         // _blue.sha (if present)
extern SowFrame g_chBlue   [CH_KINDS][200];            // Units\ch?_blue
extern SowFrame g_chGreen  [CH_KINDS][200];            // Units\ch?_gren
extern SowFrame g_chBlueSmoke [CH_KINDS][40];          // _bluesmoke (if present)
extern SowFrame g_chGreenSmoke[CH_KINDS][40];          // _grensmoke (if present)
extern SowFrame g_chBlueShadow[CH_KINDS][200];         // _blue.sha (if present)
extern SowFrame g_chSmokeShadow[CH_KINDS][200];        // _bluesmoke.sha (if present)
extern SowFrame g_boomBlue [BOOM_KINDS][80];           // _blueboom
extern SowFrame g_boomGreen[BOOM_KINDS][80];           // _grenboom
extern SowFrame g_unitFire [FIRE_KINDS][164];          // _fire
extern SowFrame g_buildBlue  [BUILD_KINDS][30];        // builds\blue\<n>
extern SowFrame g_buildGreen [BUILD_KINDS][30];        // builds\green\<n>
extern SowFrame g_buildMask  [BUILD_KINDS][30];        // builds\mask\<n>.msk
extern SowFrame g_buildShadow[BUILD_KINDS][30];        // builds\shadow\<n>.sha

extern const char* const kUnitNames[UNIT_KINDS];      // "Units/1AA" ...
extern const char* const kChNames[CH_KINDS];
extern const char* const kBoomNames[BOOM_KINDS];
extern const char* const kFireNames[FIRE_KINDS];
extern const char* const kBuildNames[BUILD_KINDS];     // "_base" ... "sentry03"

// --- single sets: g_spr_<id>[max], see SpriteSets.inc ---
#define SPRITE_SET(id, path, max)               extern SowFrame g_spr_##id[max];
#define SPRITE_SET_DETAIL(id, hi, lo, max)      extern SowFrame g_spr_##id[max];
#include "SpriteSets.inc"
#undef SPRITE_SET
#undef SPRITE_SET_DETAIL

// state 3 handler (CGameFrame method in the original)
bool LoadingScreen_StateHandler();
// NOT original: smaller line below the stage text, the exact file being loaded
void LoadingSetDetail(const char* detail);
// LoadBuildingSprites(set): skipped when set == g_lastLevel
bool LoadBuildingSprites(int set);
// every game sprite, no loading screen (dedicated server)
bool LoadGameSprites();
