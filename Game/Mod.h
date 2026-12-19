// Mod.h - base class of every code mod. The only header a mod needs.
// The library lies in the dataset folder, named by "dll_name" in dataset.json
// (always written with .dll; Linux loads .so and macOS .dylib with the same name).
// Only plain types cross the library border, so a mod works with any compiler settings.
#pragma once

// Bump on any change of Mod or ModHost; mods built for another version are not loaded.
#define SOW_MOD_API_VERSION 17

// Made with ModHost::NewShader, only passed around
class ModShader;

// Found with ModHost::FindSprite, only passed around
class ModSprite;

// Made with ModHost::NewSound, only passed around
class ModSound;

// Normal, brighter, darker; SMOKE = the sprite's brightness is the opacity of one flat color
enum ModBlend { MOD_BLEND_ALPHA, MOD_BLEND_ADD, MOD_BLEND_SUB, MOD_BLEND_SMOKE };

// What happens on the map right now. Positions and sizes are map pixels
struct ModGlow { float x, y, radius, r, g, b; };       // shining sprite: explosion, shot, muzzle flash; color 0..1
enum ModBlastSize { MOD_BLAST_SMALL = 1, MOD_BLAST_MEDIUM, MOD_BLAST_BIG, MOD_BLAST_HUGE };   // shell, unit, bomb, building
struct ModBlast { float x, y; int size; float age, length; };      // explosion, seconds
enum ModFireKind { MOD_FIRE_FLAMER, MOD_FIRE_WRECK, MOD_FIRE_ADVANCER };   // ADVANCER: its repair, upgrade, capture or attack shot
struct ModFire { float x, y, radius; int kind; };
struct ModBuilding
{
    int type;                                          // 100 = HQ, 101 / 102 / 103 = light / medium / heavy factory ...
    int player;                                        // 0 blue, 1 green, 2 neutral
    float x, y;                                        // sprite hotspot
    float left, top, right, bottom;                    // footprint
    int hp, maxHp;
    bool working;                                      // finished, not destroyed
    float spriteLeft, spriteTop, spriteRight, spriteBottom;   // picture drawn now, all 0 = none
};

// Greyscale picture over the whole map, 0 black .. 255 white. Made with ModHost::NewMask.
// One mask pixel covers 4 x 4 map pixels, counted from the map's top-left corner; outside = 0.
class ModMask
{
public:
    virtual int Width() const = 0;                     // mask pixels, 0 = empty
    virtual int Height() const = 0;
    virtual const unsigned char* Pixels() const = 0;   // row by row, valid until the mask changes
    virtual bool Blank() const = 0;                    // all black
    virtual void Clear() = 0;
    // Every edge becomes an even 0..255 fade, width map pixels wide; the edge is where the mask passes 50%
    virtual void SoftenEdges(int width) = 0;
    virtual bool LoadJpg(const void* data, int size) = 0;   // false = cleared (no data or damaged)
    virtual const void* SaveJpg(int& size) = 0;        // valid until the mask changes; null if empty

protected:
    ~ModMask() {}
};

// Widgets of an editor panel, stacked top-down. The ones with a value return true when it changed.
// The value must live on between frames: use a member of your mod or panel, not a local variable.
class ModUi
{
public:
    virtual void Heading(const char* text) = 0;
    virtual void Label(const char* text, bool dim = false) = 0;
    virtual void Space(int pixels = 8) = 0;
    virtual void SameLine() = 0;                       // next widget to the right of the last one
    virtual bool Button(const char* text, int width = 0) = 0;   // true = clicked; width 0 = whole row
    virtual bool Toggle(const char* label, bool& value) = 0;
    virtual bool IntField(const char* label, int& value, int minV, int maxV, int step = 1) = 0;
    virtual bool FloatField(const char* label, double& value, double minV, double maxV, double step, int decimals) = 0;
    virtual bool Slider(const char* label, int& value, int minV, int maxV) = 0;
    virtual bool Choice(const char* label, int& index, const char* const* items, int count) = 0;
    virtual bool Color(const char* label, unsigned& color) = 0;   // 0xRRGGBB, a click opens its sliders
    // Brush settings; the mask is shown on the map in color (0xRRGGBB) and painted with the mouse.
    // One mask per panel, call it every frame while it should be paintable. show false = paint without seeing it.
    virtual void MaskBrush(ModMask& mask, unsigned color, bool show = true) = 0;

protected:
    ~ModUi() {}
};

// Page of the level editor, listed on the left with the built-in ones. The mod owns it.
class ModPanel
{
public:
    virtual ~ModPanel() {}
    virtual const char* Title() = 0;
    virtual void OnGui(ModUi& ui) = 0;                 // every frame while the page is open
    virtual void OnOpen() {}
    virtual void OnClose() {}
    virtual void DrawMap() {}                          // every frame while open, on the map picture of the editor
};

// Values of one data block. Pointers from the getters are valid until the hook returns.
class ModData
{
public:
    virtual bool Has(const char* key) const = 0;
    virtual bool GetBool(const char* key, bool def) const = 0;
    virtual int GetInt(const char* key, int def) const = 0;
    virtual double GetFloat(const char* key, double def) const = 0;
    virtual const char* GetString(const char* key, const char* def) const = 0;
    virtual const void* GetBinary(const char* key, int& size) const = 0;   // null if missing

    virtual void SetBool(const char* key, bool value) = 0;
    virtual void SetInt(const char* key, int value) = 0;
    virtual void SetFloat(const char* key, double value) = 0;
    virtual void SetString(const char* key, const char* value) = 0;
    virtual void SetBinary(const char* key, const void* data, int size) = 0;

protected:
    ~ModData() {}
};

// Data blocks of a .sowlvl level, found by tag. Put your name in the tag: "meteor_storm_yzch".
// Blocks of mods that are not loaded are kept when the level is saved.
class ModLevel
{
public:
    virtual const ModData* Read(const char* tag) const = 0;   // null if the level has no such block
    virtual ModData& Write(const char* tag) = 0;       // new empty block, replaces the saved one
    virtual void Remove(const char* tag) = 0;          // deletes the saved block

protected:
    ~ModLevel() {}
};

// What the game offers to a mod
class ModHost
{
public:
    virtual void Log(const char* text) = 0;            // clientLog.txt / serverLog.txt, with the mod's folder name
    virtual const char* Dir() = 0;                     // the mod's dataset folder, trailing '/'
    virtual bool IsServer() = 0;                       // dedicated server: no UpdateFrame, no Draw
    // Inside DrawGround(), DrawSky() and DrawEffects(): size of the view in map pixels
    virtual int ScreenW() = 0;
    virtual int ScreenH() = 0;
    virtual int ViewX() = 0;                           // map position of the view's top-left corner
    virtual int ViewY() = 0;
    // Only inside Draw(); (x, y) = top-left, color = 0xRRGGBB
    virtual void Text(int x, int y, const char* text, int height, unsigned color) = 0;

    // Map size in pixels (a tile is 32 x 32)
    virtual int MapW() = 0;
    virtual int MapH() = 0;
    // Only inside UpdateTick(); a meteor of the meteor air strike falls on (x, y), map pixels.
    // player = who gets the buildings it destroys: 0 blue, 1 green, 2 neutral
    virtual void SpawnMeteor(int x, int y, int player = 2) = 0;

    // Adds a page to the level editor, call it once in PostLoad()
    virtual void AddEditorPanel(ModPanel* panel) = 0;
    // New empty mask, freed by the game after Exit()
    virtual ModMask* NewMask() = 0;

    // Custom shader from SPIR-V bytes, freed by the game after Exit(). Pass null / 0 for a stage to keep the
    // game's own. Null = not SPIR-V, or a server. Write GLSL with the inputs of Game/Shaders/sprite.vert,
    // sprite.frag and sprite_inst.vert (trees), compile it with Game/Shaders/compile_shaders.py.
    // Both stages can read: layout(push_constant) uniform PC { vec4 xf; vec4 frame; vec4 params[6]; }
    //   frame.x = seconds of game time, .y = zoom, .zw = map position of the screen's top-left corner
    virtual ModShader* NewShader(const void* vert, int vertBytes, const void* frag, int fragBytes) = 0;
    virtual void SetShaderParams(ModShader* shader, const float* values, int count) = 0;   // params above, up to 24
    // Only inside Mod::DrawGround() and ModPanel::DrawMap(): the mask over the whole map, blended by the alpha your fragment shader returns.
    // The mask is in texture(tex, uv).a, not smoothed; map pixel = uv * textureSize(tex, 0) * 4
    virtual void DrawMask(ModMask& mask, ModShader* shader) = 0;
    // Draws every tree and tree shadow of the mission with this shader (sprite_inst.vert inputs).
    // Call it in PostLevelLoad(); a new mission starts with the game's own shader
    virtual void SetTreeShader(ModShader* shader) = 0;
    virtual int TreeCount() = 0;                       // trees of the running mission

    // An advancer damaging a building: count red sparks fly away from each hit and live that long.
    // Call it in PostLevelLoad(); a new mission starts with 0 = the original picture
    virtual void SetAdvancerSparks(int count, float seconds) = 0;

    virtual float Seconds() = 0;                       // game time, stands still while paused

    // Sprite set by its name in Game/SpriteSets.inc ("fighter_smoke"), null = unknown. Call it from PostLoad() on
    virtual ModSprite* FindSprite(const char* name) = 0;
    virtual int SpriteFrames(ModSprite* sprite) = 0;
    // Smoother animation: in-between frames of a game sprite, only for the eye. Call it in PostLoad().
    // sprite = folder in Sprites/ without _ps6 ("units/cha_blue"); its frames first .. first + count - 1 are a loop.
    // folder (in the mod's dataset folder): 004_1.png, 004_2.png ... are shown between frame 004 and the next one,
    // the middle of the picture is the sprite's hotspot. Missing files are fine. Returns the number of pictures loaded.
    // step > 1: frame i leads to i + step instead, the last ones fade to nothing. For muzzle flames (units/1c_fire):
    // step = 32 directions. Both teams share the flames: player = 0 shows them smooth only for blue, 1 green, -1 all
    // Used by: hulls (units/ch?_blue, _gren), turrets, animated buildings, specials/tripler and effects (extras/bigexplo/e_bubg)
    virtual int AddInbetweens(const char* sprite, int first, int count, const char* folder, int step = 1, int player = -1) = 0;
    // Animation speed of a building type (108 = walker factory), only for the eye: ticks per frame, 60 ticks = 1 second.
    // Call it in PostLoad(). In-betweens are spread over these ticks. False = unknown type
    virtual bool SetBuildingAnimSpeed(int type, int ticksPerFrame) = 0;
    // Only inside DrawSky() and DrawEffects(). (x, y) = the sprite's hotspot, map pixels; color = 0xRRGGBB, multiplied.
    // MOD_BLEND_ADD also feeds the bloom
    virtual void DrawSprite(ModSprite* sprite, int frame, float x, float y, float scale = 1, float alpha = 1,
                            unsigned color = 0xFFFFFF, ModBlend blend = MOD_BLEND_ALPHA) = 0;

    // Only inside DrawGround(), DrawSky() and DrawEffects(): a rectangle drawn by your shader, blended by the
    // alpha it returns. x, y = top-left corner, map pixels. The shader gets uv 0..1 and r, g, b, a as color (any numbers)
    virtual void DrawQuad(ModShader* shader, float x, float y, float w, float h,
                          float r = 1, float g = 1, float b = 1, float a = 1) = 0;
    // Removes the game's own clouds, call it in PostLevelLoad(); a new mission has them again
    virtual void HideClouds() = 0;

    // WAV file in the mod's dataset folder ("sounds/wind.wav"), freed by the game after Exit().
    // One ModSound plays once at a time. Null = cannot be read, or a server
    virtual ModSound* NewSound(const char* file) = 0;
    virtual void StartSound(ModSound* sound, bool loop) = 0;   // from the beginning
    virtual void StopSound(ModSound* sound) = 0;
    // Also while it plays. volume 0..1 of the player's effects volume, pitch 1 = as recorded
    virtual void SetSound(ModSound* sound, float volume, float pitch) = 0;

    // Only inside DrawGround(), DrawSky() and DrawEffects(), index 0 .. count - 1
    virtual int BuildingCount() = 0;
    virtual bool GetBuilding(int index, ModBuilding& out) = 0;   // false = empty slot
    // Only inside DrawGround(): soft dark line where the building or tower touches the ground, alpha 0..1
    virtual void DrawContactShadow(int building, float alpha) = 0;
    // Only inside DrawEffects()
    virtual int GlowCount() = 0;
    virtual void GetGlow(int index, ModGlow& out) = 0;
    virtual int BlastCount() = 0;
    virtual void GetBlast(int index, ModBlast& out) = 0;
    virtual int FireCount() = 0;
    virtual void GetFire(int index, ModFire& out) = 0;

    // Only inside DrawEffects(), for this frame. Centre and radii in map pixels
    // Brightens terrain, buildings and ground units; color 0..1, strength 1 = twice as bright in the middle
    virtual void DrawLight(float x, float y, float radiusX, float radiusY, float r, float g, float b, float strength) = 0;
    // Ring pushing the picture outwards by up to push pixels; call it every frame with a growing radius
    virtual void DrawShockwave(float x, float y, float radiusX, float radiusY, float push) = 0;
    // Hot air: the picture wobbles by up to wobble pixels
    virtual void DrawHeat(float x, float y, float radiusX, float radiusY, float wobble) = 0;
    // Soft glow around shining sprites, 1 = strong
    virtual void SetBloom(float strength) = 0;

protected:
    ~ModHost() {}
};

// Base class: override only what you need
class Mod
{
public:
    virtual ~Mod() {}

    virtual void PreLoad() {}                          // before the game data is loaded
    virtual void PostLoad() {}                         // all game data is loaded
    virtual void UpdateTick() {}                       // game logic, 60x per game second, only while a mission runs
    virtual void UpdateFrame() {}                      // every shown frame, menus too (no game logic here)
    virtual void DrawGround() {}                       // every frame of a mission, on the terrain, under everything else
    virtual void DrawSky() {}                          // ... over ground units and buildings, under shots and aircraft
    virtual void DrawEffects() {}                      // ... after shots, explosions and aircraft, under the interface
    virtual void Draw() {}                             // every shown frame, on top of the game, under the cursor
    virtual void Exit() {}                             // game is closing, everything still loaded

    // Level data (.sowlvl). The editor and the game can hold different levels: keep separate values.
    virtual void OnEditorSave(ModLevel&) {}            // the editor saves a level
    virtual void OnEditorLoad(const ModLevel&) {}      // a level was opened in the editor; no blocks = new level
    virtual void OnGameLoad(const ModLevel&) {}        // a mission loads (also restart / savegame), before its units
                                                       // are made; no blocks = campaign mission
    virtual void PostLevelLoad() {}                    // after OnGameLoad, units and trees are in place

    ModHost* host = nullptr;                           // set before PreLoad (not in the constructor yet)
};

#ifdef _WIN32
#define SOW_MOD_EXPORT extern "C" __declspec(dllexport)
#else
#define SOW_MOD_EXPORT extern "C" __attribute__((visibility("default")))
#endif

// Once in one .cpp of the mod: SOW_MOD(MyMod)
#define SOW_MOD(Class) \
    SOW_MOD_EXPORT int  SowMod_ApiVersion()      { return SOW_MOD_API_VERSION; } \
    SOW_MOD_EXPORT Mod* SowMod_Create()          { return new Class; } \
    SOW_MOD_EXPORT void SowMod_Destroy(Mod* mod) { delete mod; }
