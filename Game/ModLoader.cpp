// ModLoader.cpp - see ModLoader.h
#include "ModLoader.h"
#include "Mod.h"
#include "Datasets.h"
#include "SowGlobals.h"
#include "Renderer.h"
#include "TextUi.h"
#include "LevelMap.h"
#include "Aircraft.h"
#include "Building.h"
#include "Projectile.h"
#include "Sound.h"
#include "LoadingScreen.h"
#include "SpritePack.h"
#include "NetGame.h"
#include "LevelEditor.h"
#include "SowLevel.h"
#include "MapObjects.h"
#include <cmath>
#include <list>
#include <memory>

namespace {

class Mask : public ModMask
{
public:
    int Width() const override { return m.Width(); }
    int Height() const override { return m.Height(); }
    const unsigned char* Pixels() const override { return m.Pixels(); }
    bool Blank() const override { return m.Blank(); }
    void Clear() override { m.Fill(0); }
    void SoftenEdges(int width) override { m.SoftenEdges(width); }
    bool LoadJpg(const void* data, int size) override { return m.LoadJpg(data, size); }
    const void* SaveJpg(int& size) override
    {
        const std::vector<uint8_t>& jpg = m.Jpg();
        size = (int)jpg.size();
        return size ? jpg.data() : nullptr;
    }

    // White with the mask as alpha; null = empty
    Gfx::Texture* Texture()
    {
        if (m_stamp == m.Stamp() && Gfx::IsValid(m_tex)) return m_tex;
        m_stamp = m.Stamp();
        Gfx::FreeTexture(m_tex);
        std::vector<DWORD> px((size_t)m.Width() * m.Height());
        for (size_t i = 0; i < px.size(); ++i) px[i] = ((DWORD)m.Pixels()[i] << 24) | 0xFFFFFF;
        return m_tex = Gfx::CreateTextureBGRA(px.data(), m.Width(), m.Height());
    }
    ~Mask() { Gfx::FreeTexture(m_tex); }

    MapMask m;

private:
    Gfx::Texture* m_tex = nullptr;
    unsigned m_stamp = 0;
};

struct Sound
{
    CWave wave;
    CVoice* voice = nullptr;
    ~Sound() { if (voice) voice->Release(); }
};
Sound* GameSound(ModSound* s) { return reinterpret_cast<Sound*>(s); }

struct SpriteSet { const char* name; SowFrame* frames; int max; };
const SpriteSet kSpriteSets[] = {
#define SPRITE_SET(id, path, max)          { #id, g_spr_##id, max },
#define SPRITE_SET_DETAIL(id, hi, lo, max) { #id, g_spr_##id, max },
#include "SpriteSets.inc"
#undef SPRITE_SET
#undef SPRITE_SET_DETAIL
};

Gfx::Shader* GfxShader(ModShader* s) { return reinterpret_cast<Gfx::Shader*>(s); }

class Host : public ModHost
{
public:
    explicit Host(const SowDataset& ds) : m_name(ds.folder), m_dir(ds.dir) {}
    const std::string& Name() const { return m_name; }

    void Log(const char* text) override { SowLog("[%s] %s", m_name.c_str(), text ? text : ""); }
    const char* Dir() override { return m_dir.c_str(); }
    bool IsServer() override { return g_dedicated; }
    int ScreenW() override { return g_screenW; }
    int ScreenH() override { return g_screenH; }
    int ViewX() override { return g_scrollX; }
    int ViewY() override { return g_scrollY; }
    void Text(int x, int y, const char* text, int height, unsigned color) override;
    int MapW() override { return g_mapW * MAP_CELL; }
    int MapH() override { return g_mapH * MAP_CELL; }
    void SpawnMeteor(int x, int y, int player) override;
    void AddEditorPanel(ModPanel* panel) override;
    ModMask* NewMask() override { m_masks.emplace_back(); return &m_masks.back(); }
    ModShader* NewShader(const void* vert, int vertBytes, const void* frag, int fragBytes) override;
    void SetShaderParams(ModShader* shader, const float* values, int count) override { Gfx::SetShaderParams(GfxShader(shader), values, count); }
    void DrawMask(ModMask& mask, ModShader* shader) override;
    void SetTreeShader(ModShader* shader) override { ::SetTreeShader(GfxShader(shader)); }
    int TreeCount() override { return (int)GameTrees().size(); }
    void SetAdvancerSparks(int count, float seconds) override { g_advancerSparks = count; g_advancerSparkTime = seconds; }
    float Seconds() override { return g_clockTotal / 60.f; }
    ModSprite* FindSprite(const char* name) override;
    int SpriteFrames(ModSprite* sprite) override;
    int AddInbetweens(const char* sprite, int first, int count, const char* folder, int step, int player) override;
    bool SetBuildingAnimSpeed(int type, int ticksPerFrame) override { return SetBuildingAnimDelay(type, ticksPerFrame); }
    void DrawSprite(ModSprite* sprite, int frame, float x, float y, float scale, float alpha, unsigned color, ModBlend blend) override;
    void DrawQuad(ModShader* shader, float x, float y, float w, float h, float r, float g, float b, float a) override;
    void HideClouds() override { SetCloudLevel(0); }
    ModSound* NewSound(const char* file) override;
    void StartSound(ModSound* sound, bool loop) override { if (sound) GameSound(sound)->voice->Play(loop); }
    void StopSound(ModSound* sound) override { if (sound) GameSound(sound)->voice->Stop(); }
    void SetSound(ModSound* sound, float volume, float pitch) override;
    int BuildingCount() override { return MAX_PLAYERS * MAX_BUILDINGS; }
    bool GetBuilding(int index, ModBuilding& out) override;
    void DrawContactShadow(int building, float alpha) override;
    int GlowCount() override { return (int)Gfx::Glows().size(); }
    void GetGlow(int index, ModGlow& out) override;
    int BlastCount() override;
    void GetBlast(int index, ModBlast& out) override;
    int FireCount() override;
    void GetFire(int index, ModFire& out) override;
    void DrawLight(float x, float y, float radiusX, float radiusY, float r, float g, float b, float strength) override;
    void DrawShockwave(float x, float y, float radiusX, float radiusY, float push) override;
    void DrawHeat(float x, float y, float radiusX, float radiusY, float wobble) override;
    void SetBloom(float strength) override;
    ~Host() { for (Gfx::Shader* s : m_shaders) Gfx::FreeShader(s); }

private:
    std::vector<Gfx::Shader*> m_shaders;
    std::list<Mask> m_masks;                           // lists: the mod holds pointers
    std::list<Sound> m_sounds;
    std::string m_name, m_dir;
};

struct LoadedMod
{
    SDL_SharedObject* lib;
    std::unique_ptr<Host> host;
    Mod* mod;
    void (*destroy)(Mod*);
};

std::vector<LoadedMod> s_mods;
bool s_ready;                                          // PostLoad done
bool s_drawing, s_drawingGround, s_drawingSky, s_drawingEffects;
std::vector<ModBlast> s_blasts;                        // of this frame, for DrawEffects
std::vector<ModFire> s_fires;
const EditorMapView* s_editorView;                     // set while a panel draws on the editor's map
bool s_ticking;

void Host::Text(int x, int y, const char* text, int height, unsigned color)
{
    if (!s_drawing || !text || height <= 0) return;
    Gfx::TextAt(x, y, text, TextUi_Font(height), Gfx::Rgba((color >> 16) & 255, (color >> 8) & 255, color & 255));
}

ModShader* Host::NewShader(const void* vert, int vertBytes, const void* frag, int fragBytes)
{
    if (g_dedicated) return nullptr;
    Gfx::Shader* s = Gfx::CreateShader(vert, max(0, vertBytes), frag, max(0, fragBytes));
    if (s) m_shaders.push_back(s);
    else Log("NewShader: not SPIR-V");
    return reinterpret_cast<ModShader*>(s);
}

void Host::DrawMask(ModMask& mask, ModShader* shader)
{
    if (!s_drawingGround || !shader) return;
    Mask& m = static_cast<Mask&>(mask);
    Gfx::Texture* t = m.Texture();
    if (!t) return;
    Gfx::UseShader(GfxShader(shader));
    const int w = m.Width() * MapMask::kScale, h = m.Height() * MapMask::kScale;
    if (const EditorMapView* v = s_editorView)
        Gfx::Draw(t, RECT{ v->ToScreenX(0), v->ToScreenY(0), v->ToScreenX((float)w), v->ToScreenY((float)h) });
    else
        Gfx::Draw(t, RECT{ -g_scrollX, -g_scrollY, w - g_scrollX, h - g_scrollY });
    Gfx::UseShader(nullptr);
}

ModSprite* Host::FindSprite(const char* name)
{
    for (const SpriteSet& s : kSpriteSets)
        if (name && !strcmp(s.name, name)) return reinterpret_cast<ModSprite*>(const_cast<SpriteSet*>(&s));
    return nullptr;
}

int Host::SpriteFrames(ModSprite* sprite)
{
    const SpriteSet* s = reinterpret_cast<const SpriteSet*>(sprite);
    int n = 0;
    while (s && n < s->max && s->frames[n]) ++n;
    return n;
}

int Host::AddInbetweens(const char* sprite, int first, int count, const char* folder, int step, int player)
{
    if (g_dedicated || !sprite || !folder) return 0;
    std::string set = sprite;
    SowStrLower(&set[0]);
    return LoadInbetweens(set, first, count, m_dir + folder + "/", step, player);
}

// Outside the view, positions relative to the screen
bool OffScreen(float x, float y, float rx, float ry)
{
    return x + rx < 0 || y + ry < 0 || x - rx > g_screenW || y - ry > g_screenH;
}

void Host::DrawSprite(ModSprite* sprite, int frame, float x, float y, float scale, float alpha, unsigned color, ModBlend blend)
{
    const SpriteSet* s = reinterpret_cast<const SpriteSet*>(sprite);
    if (!(s_drawingSky || s_drawingEffects) || !s || frame < 0 || frame >= s->max || !s->frames[frame]) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)s->frames[frame];
    const float r = ((WORD)hd->w + (WORD)hd->h + abs(hd->hotX) + abs(hd->hotY)) * scale;
    x -= g_scrollX; y -= g_scrollY;
    if (OffScreen(x, y, r, r)) return;
    Gfx::Color tint = Gfx::Rgba((color >> 16) & 255, (color >> 8) & 255, color & 255);
    tint.a = alpha;
    if (blend == MOD_BLEND_SMOKE) { Gfx::DrawSmoke(s->frames[frame], x, y, scale, tint); return; }
    Gfx::GlowScope glow(blend == MOD_BLEND_ADD);
    Gfx::DrawSpriteScaled(s->frames[frame], x, y, scale, tint,
                          blend == MOD_BLEND_ADD ? Gfx::BLEND_ADD : blend == MOD_BLEND_SUB ? Gfx::BLEND_SUB : Gfx::BLEND_ALPHA);
}

void Host::DrawQuad(ModShader* shader, float x, float y, float w, float h, float r, float g, float b, float a)
{
    if (!(s_drawingGround || s_drawingSky || s_drawingEffects) || s_editorView || !shader) return;
    x -= g_scrollX; y -= g_scrollY;
    if (OffScreen(x + w / 2, y + h / 2, w / 2, h / 2)) return;
    Gfx::UseShader(GfxShader(shader));
    Gfx::DrawQuad(x, y, x + w, y + h, Gfx::Color{ r, g, b, a });
    Gfx::UseShader(nullptr);
}

ModSound* Host::NewSound(const char* file)
{
    if (g_dedicated || !file) return nullptr;
    m_sounds.emplace_back();
    Sound& s = m_sounds.back();
    if (s.wave.Load(m_dir + file) && (s.voice = s.wave.Duplicate())) return reinterpret_cast<ModSound*>(&s);
    Log((std::string("NewSound: cannot load ") + file).c_str());
    m_sounds.pop_back();
    return nullptr;
}

void Host::SetSound(ModSound* sound, float volume, float pitch)
{
    if (!sound) return;
    const Sound& s = *GameSound(sound);
    const bool on = g_Sound.m_bSfxOn && g_Sound.m_volSfx > 0 && volume > 0.001f;
    s.voice->SetVolume(on ? (LONG)(2000 * log10f(min(volume, 1.f))) + VolumeToDS(g_Sound.m_volSfx) : DSBVOLUME_MIN);
    s.voice->SetFrequency((DWORD)(s.voice->GetFrequency() * max(pitch, 0.f)));
}

const CBuilding* BuildingAt(int index)
{
    if (index < 0 || index >= MAX_PLAYERS * MAX_BUILDINGS) return nullptr;
    const int player = index / MAX_BUILDINGS, slot = index % MAX_BUILDINGS;
    return slot < g_buildingCount[player] ? g_buildings[player][slot] : nullptr;
}

void Host::DrawContactShadow(int building, float alpha)
{
    const CBuilding* b = BuildingAt(building);
    const SowFrame f = b && s_drawingGround && !s_editorView && alpha > 0 ? b->Frame() : nullptr;
    if (!f) return;
    const int x = b->m_cx * MAP_CELL + b->m_offX - g_scrollX, y = b->m_cy * MAP_CELL + b->m_offY - g_scrollY;
    if (!OffScreen((float)x, (float)y, 160, 160)) Gfx::DrawContactShadow(f, x, y, min(alpha, 1.f));
}

bool Host::GetBuilding(int index, ModBuilding& out)
{
    const CBuilding* b = BuildingAt(index);
    if (!b) return false;
    const float cell = MAP_CELL;
    out = { b->m_type, b->m_player, b->m_cx * cell + b->m_offX, b->m_cy * cell + b->m_offY,
            b->m_cx * cell, b->m_cy * cell, (b->m_cx + b->m_w) * cell, (b->m_cy + b->m_h) * cell, b->m_hp, b->m_maxHp,
            !b->m_destroyed && (b->m_state == 3 || b->m_state == 4), 0, 0, 0, 0 };
    if (const SowFrame f = b->Frame()) {
        const SowFrameHeader* hd = (const SowFrameHeader*)f;
        out.spriteLeft = out.x - hd->hotX;
        out.spriteTop = out.y - hd->hotY;
        out.spriteRight = out.spriteLeft + hd->w;
        out.spriteBottom = out.spriteTop + hd->h;
    }
    return true;
}

void Host::GetGlow(int index, ModGlow& out)
{
    const Gfx::Glow& g = Gfx::Glows()[index];
    out = { g.x + g_scrollX, g.y + g_scrollY, g.radius, g.color.r, g.color.g, g.color.b };
}

int Host::BlastCount() { return (int)s_blasts.size(); }
void Host::GetBlast(int index, ModBlast& out) { out = s_blasts[index]; }
int Host::FireCount() { return (int)s_fires.size(); }
void Host::GetFire(int index, ModFire& out) { out = s_fires[index]; }

void Host::DrawLight(float x, float y, float radiusX, float radiusY, float r, float g, float b, float strength)
{
    x -= g_scrollX; y -= g_scrollY;
    if (s_drawingEffects && strength > 0 && !OffScreen(x, y, radiusX, radiusY))
        Gfx::DrawLight(x, y, radiusX, radiusY, Gfx::Color{ r * strength, g * strength, b * strength, 1.f });
}

void Host::DrawShockwave(float x, float y, float radiusX, float radiusY, float push)
{
    x -= g_scrollX; y -= g_scrollY;
    if (s_drawingEffects && push != 0 && !OffScreen(x, y, radiusX, radiusY)) Gfx::DrawShock(x, y, radiusX, radiusY, push);
}

void Host::DrawHeat(float x, float y, float radiusX, float radiusY, float wobble)
{
    x -= g_scrollX; y -= g_scrollY;
    if (s_drawingEffects && wobble > 0 && !OffScreen(x, y, radiusX, radiusY)) Gfx::DrawHaze(x, y, radiusX, radiusY, wobble);
}

void Host::SetBloom(float strength) { if (s_drawingEffects) Gfx::SetBloom(strength); }

// Explosions and fires of this frame
void CollectEffects()
{
    s_blasts.clear();
    s_fires.clear();
    auto add = [](const std::vector<CEffect*>& effects) {
        for (const CEffect* e : effects)
            if (e->m_blast != BLAST_NONE)
                s_blasts.push_back({ (float)e->m_x, (float)e->m_y, (int)e->m_blast,
                                     ((e->m_frame + 1) * e->m_delay - e->m_timer) / 60.f, (int)e->m_frames.size() * e->m_delay / 60.f });
    };
    add(g_effects);
    add(AirEffects());
    for (int p = 0; p < MAX_PLAYERS; ++p)
        for (int i = 0; i < g_projectileCount[p]; ++i)
            if (const CProjectile* pr = g_projectiles[p][i]) {
                const int k = pr->m_kind;
                const bool advancer = (k >= 0x13 && k <= 0x15) || k == 31;
                if (k == 8 || k == 9 || advancer)
                    s_fires.push_back({ (float)pr->m_x, (float)pr->m_y, 12.f, advancer ? MOD_FIRE_ADVANCER : MOD_FIRE_FLAMER });
            }
    std::vector<POINT> wrecks;
    SmokingWrecks(wrecks);
    for (const POINT& w : wrecks) s_fires.push_back({ (float)w.x, (float)w.y, 20.f, MOD_FIRE_WRECK });
}

void Host::SpawnMeteor(int x, int y, int player)
{
    if (!s_ticking || NetGame_Active()) return;        // multiplayer: only the server spawns
    if (x < 0 || y < 0 || x >= MapW() || y >= MapH()) return;
    DropMeteor(x, y, player);
}

// Editor window showing a ModPanel
class ModPanelWindow : public CMaskEditorWindow
{
public:
    explicit ModPanelWindow(ModPanel* panel) : CMaskEditorWindow(panel->Title()), m_panel(panel), m_ui(*this) {}
    void OnOpen() override { m_panel->OnOpen(); }
    void OnClose() override { CMaskEditorWindow::OnClose(); m_panel->OnClose(); }
    void OnMapDraw(const EditorMapView& v) override
    {
        Gfx::SetShaderFrame((SDL_GetTicks() % 3600000) / 1000.f, 0.f, 0.f);   // the mission clock stands still here
        s_editorView = &v;
        s_drawingGround = true;
        m_panel->DrawMap();
        s_drawingGround = false;
        s_editorView = nullptr;
        CMaskEditorWindow::OnMapDraw(v);
    }

protected:
    void OnGui() override { m_panel->OnGui(m_ui); }

private:
    struct Ui : ModUi
    {
        explicit Ui(ModPanelWindow& window) : w(window) {}
        void Heading(const char* text) override { w.Heading(text); }
        void Label(const char* text, bool dim) override { w.Label(text, dim ? UiStyle::Dim : UiStyle::Text); }
        void Space(int pixels) override { w.Space(pixels); }
        void SameLine() override { w.SameLine(); }
        bool Button(const char* text, int width) override { return w.Button(text, width); }
        bool Toggle(const char* label, bool& value) override { return w.Toggle(label, value); }
        bool IntField(const char* label, int& value, int minV, int maxV, int step) override
        {
            return w.IntField(label, value, minV, maxV, step);
        }
        bool FloatField(const char* label, double& value, double minV, double maxV, double step, int decimals) override
        {
            return w.FloatField(label, value, minV, maxV, step, decimals);
        }
        bool Slider(const char* label, int& value, int minV, int maxV) override { return w.Slider(label, value, minV, maxV); }
        bool Choice(const char* label, int& index, const char* const* items, int count) override
        {
            return w.Choice(label, index, std::vector<std::string>(items, items + count));
        }
        bool Color(const char* label, unsigned& color) override { return w.Color(label, color); }
        void MaskBrush(ModMask& mask, unsigned color, bool show) override
        {
            w.MaskGui(static_cast<Mask&>(mask).m, RGB((color >> 16) & 255, (color >> 8) & 255, color & 255), show);
        }
        ModPanelWindow& w;
    };

    ModPanel* m_panel;
    Ui m_ui;
};

void Host::AddEditorPanel(ModPanel* panel)
{
    if (panel && !g_dedicated) LevelEditor_AddWindow(new ModPanelWindow(panel));
}

class Data : public ModData
{
public:
    explicit Data(const BinJson& json) : j(json) {}

    bool Has(const char* key) const override { return j.Has(key); }
    bool GetBool(const char* key, bool def) const override { return j.GetBool(key, def); }
    int GetInt(const char* key, int def) const override { return (int)j.GetInt(key, def); }
    double GetFloat(const char* key, double def) const override { return j.GetFloat(key, def); }
    const char* GetString(const char* key, const char* def) const override
    {
        const BinJson* v = j.Find(key);
        return v && v->IsString() ? v->AsString().c_str() : def;
    }
    const void* GetBinary(const char* key, int& size) const override
    {
        const BinJson* v = j.Find(key);
        size = v && v->IsBinary() ? (int)v->AsBinary().size() : 0;
        return size ? v->AsBinary().data() : nullptr;
    }

    void SetBool(const char* key, bool value) override { j.Set(key, value); }
    void SetInt(const char* key, int value) override { j.Set(key, value); }
    void SetFloat(const char* key, double value) override { j.Set(key, value); }
    void SetString(const char* key, const char* value) override { j.Set(key, value); }
    void SetBinary(const char* key, const void* data, int size) override { j.Set(key, BinJson::MakeBinary(data, size)); }

    BinJson j;
};

class Level : public ModLevel
{
public:
    Level(const BinJson* level, const std::string& mod) : m_mod(mod)
    {
        if (level) m_blocks = (*level)["level_data"].Items();
    }

    const ModData* Read(const char* tag) const override
    {
        for (const BinJson& b : m_blocks)
            if (b.GetString("data_tag") == tag && b["data"].IsObject()) {
                m_read.emplace_back(b["data"]);
                return &m_read.back();
            }
        return nullptr;
    }

    ModData& Write(const char* tag) override
    {
        for (auto& w : m_written)
            if (w.first == tag) return w.second;
        Remove(tag);
        m_written.emplace_back(tag, BinJson::MakeObject());
        return m_written.back().second;
    }

    void Remove(const char* tag) override
    {
        if (IsBuiltInLevelBlock(tag)) return;
        for (size_t i = m_blocks.size(); i-- > 0;)
            if (m_blocks[i].GetString("data_tag") == tag) m_blocks.erase(m_blocks.begin() + i);
    }

    // Puts the changes back into the level
    void Store(BinJson& level)
    {
        for (const auto& w : m_written) {
            if (w.first.empty() || IsBuiltInLevelBlock(w.first)) {
                SowLog("[%s] level tag \"%s\" is not allowed, block not saved", m_mod.c_str(), w.first.c_str());
                continue;
            }
            BinJson b = BinJson::MakeObject();
            b.Set("data_tag", w.first);
            b.Set("data", w.second.j);
            m_blocks.push_back(b);
        }
        level["level_data"].Items() = std::move(m_blocks);
    }

private:
    std::string m_mod;
    std::vector<BinJson> m_blocks;
    mutable std::list<Data> m_read;                    // lists: the mod holds pointers
    std::list<std::pair<std::string, Data>> m_written;
};

void LoadMod(const SowDataset& ds)
{
    if (ds.dll.empty()) return;                        // assets only
    const std::string path = ds.dir + ds.dll;
    SDL_SharedObject* lib = SDL_LoadObject(SowNativePath(path).c_str());
    if (!lib) {
        SowLog("Mods: cannot load %s: %s", path.c_str(), SDL_GetError());
        return;
    }
    const auto version = (int (*)())SDL_LoadFunction(lib, "SowMod_ApiVersion");
    const auto create  = (Mod* (*)())SDL_LoadFunction(lib, "SowMod_Create");
    const auto destroy = (void (*)(Mod*))SDL_LoadFunction(lib, "SowMod_Destroy");
    Mod* mod = nullptr;
    if (!version || !create || !destroy)
        SowLog("Mods: %s has no SOW_MOD(...)", path.c_str());
    else if (version() != SOW_MOD_API_VERSION)
        SowLog("Mods: %s is built for mod API %d, the game has %d", path.c_str(), version(), SOW_MOD_API_VERSION);
    else
        mod = create();
    if (!mod) {
        SDL_UnloadObject(lib);
        return;
    }
    std::unique_ptr<Host> host(new Host(ds));
    mod->host = host.get();
    s_mods.push_back({ lib, std::move(host), mod, destroy });
    SowLog("Mods: loaded %s", path.c_str());
}

} // namespace

void Mods_PreLoad()
{
    const std::vector<SowDataset>& sets = Datasets_List();
    for (size_t i = sets.size(); i-- > 0;)
        if (sets[i].enabled) LoadMod(sets[i]);
    for (LoadedMod& m : s_mods) m.mod->PreLoad();
}

void Mods_PostLoad()
{
    s_ready = true;
    for (LoadedMod& m : s_mods) m.mod->PostLoad();
}

void Mods_UpdateTicks(int n)
{
    if (!s_ready) return;
    s_ticking = true;
    for (int t = 0; t < n; ++t)
        for (LoadedMod& m : s_mods) m.mod->UpdateTick();
    s_ticking = false;
}

void Mods_UpdateFrame()
{
    if (!s_ready) return;
    for (LoadedMod& m : s_mods) m.mod->UpdateFrame();
}

void Mods_DrawGround()
{
    if (!s_ready) return;
    s_drawingGround = true;
    for (LoadedMod& m : s_mods) m.mod->DrawGround();
    s_drawingGround = false;
}

void Mods_DrawSky()
{
    if (!s_ready) return;
    s_drawingSky = true;
    for (LoadedMod& m : s_mods) m.mod->DrawSky();
    s_drawingSky = false;
}

void Mods_DrawEffects()
{
    if (!s_ready || s_mods.empty()) return;
    CollectEffects();
    s_drawingEffects = true;
    for (LoadedMod& m : s_mods) m.mod->DrawEffects();
    s_drawingEffects = false;
}

void Mods_Draw()
{
    if (!s_ready) return;
    s_drawing = true;
    for (LoadedMod& m : s_mods) m.mod->Draw();
    s_drawing = false;
}

void Mods_EditorSave(BinJson& level)
{
    for (LoadedMod& m : s_mods) {
        Level l(&level, m.host->Name());
        m.mod->OnEditorSave(l);
        l.Store(level);
    }
}

void Mods_EditorLoad(const BinJson* level)
{
    for (LoadedMod& m : s_mods) m.mod->OnEditorLoad(Level(level, m.host->Name()));
}

void Mods_GameLoad(const BinJson* level)
{
    g_advancerSparks = 0;
    SetTreeShader(nullptr);
    for (LoadedMod& m : s_mods) m.mod->OnGameLoad(Level(level, m.host->Name()));
}

void Mods_PostLevelLoad()
{
    for (LoadedMod& m : s_mods) m.mod->PostLevelLoad();
}

void Mods_Exit()
{
    SetTreeShader(nullptr);
    s_ready = false;
    for (; !s_mods.empty(); s_mods.pop_back()) {
        LoadedMod& m = s_mods.back();
        m.mod->Exit();
        m.destroy(m.mod);
        SDL_UnloadObject(m.lib);
    }
}
