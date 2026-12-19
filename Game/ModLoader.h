// ModLoader.h - loads the code mods of the enabled datasets and calls their hooks (see Mod.h)
#pragma once
class BinJson;

// Lowest dataset priority first, so the top mod has the last word
void Mods_PreLoad();                                   // loads the libraries, then Mod::PreLoad
void Mods_PostLoad();
void Mods_UpdateTicks(int n);                          // Mod::UpdateTick n times
void Mods_UpdateFrame();
void Mods_DrawGround();                                // world view, right after the terrain
void Mods_DrawSky();                                   // world view, over units and buildings, under shots and aircraft
void Mods_DrawEffects();                               // world view, after shots, explosions and aircraft
void Mods_Draw();
// Level data hooks, level = root of a .sowlvl (see SowLevel.h); null = no mod data
void Mods_EditorSave(BinJson& level);
void Mods_EditorLoad(const BinJson* level);
void Mods_GameLoad(const BinJson* level);
void Mods_PostLevelLoad();                             // the mission is ready to play
void Mods_Exit();                                      // Mod::Exit in reverse order, then unloads
