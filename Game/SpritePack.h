// SpritePack.h – the sprite package data\sprites.info + data\sprites.data
// and the loaders that read from it.
//
// sprites.info:
//   DWORD version          0x01010101 (kept at +0x48, not checked)
//   DWORD count            379 in the shipped data
//   count x { name bytes + 10, 0-terminated  (e.g. "units\1aa_blue.ps6", lower case)
//             DWORD offset in sprites.data
//             DWORD size }
// A lookup lower-cases the asked name and returns the first entry whose whole
// stored name equals the start of it.
//
// .ps6 (sprites) / .sha (shadows) / .msk (masks) inside the package use the same
// block format as .tsp: repeat { DWORD size; BYTE frame[size]; } until size == 0,
// frames in the format described in Sprites.h.
#pragma once
#include "SowCommon.h"
#include "Sprites.h"
#include <vector>

class CSpritePackage
{
public:
    CSpritePackage();
    // opens <base>.info, reads the index, keeps <base>.data open
    bool Open(const std::string& base);
    // closes the data file and frees the index
    void Close();
    // index of `name` (already lower case) or Count() if missing
    int  Find(const std::string& name) const;
    // malloc'ed copy of the file, NULL (with an error box) if missing
    BYTE* Read(std::string name);
    // size of the file, 0 if missing
    DWORD Size(std::string name) const;
    int  Count() const { return (int)m_names.size(); }

private:
    std::vector<std::string> m_names;                  // +0x04 CStringArray
    std::vector<DWORD>   m_offsets;                    // +0x18 CDWordArray
    std::vector<DWORD>   m_sizes;                      // +0x2C CDWordArray
    FILE*                m_file;                       // +0x40
    DWORD                m_version;                    // +0x48
};

extern CSpritePackage g_SpritePack;

// LoadPs6(name, frames, maxFrames): ".ps6" is appended when the name has
// no extension (and only then are the frames converted to 555 on 555 screens).
// Every loaded block is kept in g_spriteBlocks until shutdown.
bool LoadPs6(std::string name, SowFrame* frames, int maxFrames);

// --- in-between frames of mods (picture only, the game logic never sees them) ---
// Frames first .. first + count - 1 of a loaded set ("units/cha_blue") are a loop. Reads
// <dir>NNN_1.png, NNN_2.png ...: shown after frame NNN. Returns the number of pictures loaded.
int LoadInbetweens(const std::string& set, int first, int count, const std::string& dir, int step = 1, int player = -1);
bool InbetweensFor(SowFrame from, int player);         // false = only for another player
// Picture `tick` ticks into a step of `ticks` ticks: from, then its in-betweens (`to` comes next)
SowFrame FrameBefore(SowFrame from, SowFrame to, int tick, int ticks);
// The same, but the step has already happened: the in-betweens, then `to`
SowFrame FrameAfter(SowFrame from, SowFrame to, int tick, int ticks);

// loading bar: adds `size` (or the file's size when 0) to the total
// and fills [0, total / 40347) x [469, 472) in white while g_loadingBar is set.
void LoadingProgress(std::string path, DWORD size);
void LoadingSetStage(const char* stage);

bool PackFileExists(const std::string& name);
BYTE* ReadSpriteEntry(const std::string& name, DWORD* outSize);   // OpenSOWData, else the package

extern std::vector<BYTE*> g_spriteBlocks;

// Unit muzzle (shot) and target offset tables, 32 directions each, hardcoded
// in UnitMuzzleData.cpp - used to be read from UnitData\Stock\*.po1/*.po2.
extern const short* const g_unitPo1[];                 // [kind][muzzle * 64 + dir * 2]
extern const DWORD        g_unitPo1Count[];            // muzzle count per unit kind
extern const short* const g_unitPo2[];                 // [kind][dir * 2]

extern bool  g_loadingBar;
extern DWORD g_loadedBytes;

// cursor + sprite fonts, loaded by CGameFrame::LoadSpriteFonts
extern SowFrame g_sprCursor[200];
extern SowFrame g_sprSmallI[100], g_sprSmallO[100];
extern SowFrame g_sprMediumI[100], g_sprMediumO[100];
extern SowFrame g_sprBigI[100], g_sprBigO[100];
extern SowFrame g_sprMsgI[100], g_sprMsgO[100];
extern SowFrame g_sprFont02Dark[100], g_sprFont02Light[100];
extern SowFrame g_sprFontMsg2[100];
extern SowFrame g_sprBriefS[100], g_sprBriefB[100];
