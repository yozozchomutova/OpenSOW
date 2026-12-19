// Sound.cpp – CSoundSystem (g_Sound), reconstructed.
// Reference decompilation: Decompiled/24_Sound.cpp
// Audio output: SDL3 audio streams (the original used DirectSound; volume/pan math is unchanged).
#include "Sound.h"
#include "OpenData.h"
#include "SowGlobals.h"
#include "CoreInit.h"
#include "Sprites.h"
#include "LevelMap.h"
#include <cmath>

CSoundSystem g_Sound;

// ===========================================================================
//  SDL playback device
// ===========================================================================
static SDL_AudioDeviceID s_device;
static bool              s_deviceTried;

SDL_AudioDeviceID SoundDevice()
{
    if (s_deviceTried) return s_device;
    s_deviceTried = true;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        FatalError(std::string("Unable to start audio: ") + SDL_GetError());
        return 0;
    }
    s_device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);
    if (!s_device) {
        FatalError(std::string("Unable to open the audio output: ") + SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    return s_device;
}

static void ShutdownDevice()
{
    if (s_device) { SDL_CloseAudioDevice(s_device); s_device = 0; }
    if (s_deviceTried) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    s_deviceTried = false;
}

// hundredths of a dB (DirectSound units) -> linear gain
static float DbToGain(LONG v)
{
    if (v <= DSBVOLUME_MIN) return 0.0f;
    if (v >= 0) return 1.0f;
    return powf(10.0f, (float)v / 2000.0f);
}

// ===========================================================================
//  CWave::Load  (with helpers)
//  SDL reads the WAV (PCM, float, ADPCM); kept as float stereo at its own rate.
// ===========================================================================
bool CWave::Load(const std::string& pathIn)
{
    const std::string path = SowNativePath(ResolveDataPath(pathIn));   // NOT original: OpenSOWData
    SDL_AudioSpec spec;
    Uint8* data = NULL;
    Uint32 len = 0;
    if (!SDL_LoadWAV(path.c_str(), &spec, &data, &len)) return false;
    const SDL_AudioSpec dst = { SDL_AUDIO_F32, 2, spec.freq };
    Uint8* conv = NULL;
    int convLen = 0;
    const bool ok = SDL_ConvertAudioSamples(&spec, data, (int)len, &dst, &conv, &convLen) && convLen > 0;
    SDL_free(data);
    if (!ok) { SDL_free(conv); return false; }
    m_pcm.assign((const float*)conv, (const float*)conv + convLen / sizeof(float));
    m_rate = spec.freq;
    SDL_free(conv);
    return true;
}

// a fresh voice sharing the sample memory (NULL when not available)
CVoice* CWave::Duplicate()
{
    if (m_pcm.empty() || !SoundDevice()) return NULL;
    CVoice* v = new CVoice(this);
    if (!v->Create()) { delete v; return NULL; }
    return v;
}

// ===========================================================================
//  CVoice – one SDL audio stream fed from the wave on the audio thread
// ===========================================================================
CVoice::~CVoice()
{
    if (m_stream) { SDL_DestroyAudioStream(m_stream); m_stream = NULL; }
}

bool CVoice::Create()
{
    const SDL_AudioSpec src = { SDL_AUDIO_F32, 2, m_wave->m_rate };
    m_stream = SDL_CreateAudioStream(&src, &src);     // output side follows the device once bound
    if (!m_stream || !SDL_SetAudioStreamGetCallback(m_stream, Feed, this) ||
        !SDL_BindAudioStream(SoundDevice(), m_stream)) {
        SowLog("Audio stream failed: %s", SDL_GetError());
        return false;
    }
    return true;
}

// Audio thread, stream locked: hand out the next frames with the pan applied
void SDLCALL CVoice::Feed(void* self, SDL_AudioStream* stream, int needed, int)
{
    CVoice* v = (CVoice*)self;
    const size_t total = v->m_wave->Frames();
    float buf[2 * 512];
    for (int frames = needed / (int)(2 * sizeof(float)) + 1; frames > 0 && v->m_feeding;) {
        if (v->m_pos >= total) {
            if (v->m_loop && total) { v->m_pos = 0; continue; }
            v->m_feeding = false;
            SDL_FlushAudioStream(stream);            // play out the resampler tail
            break;
        }
        const size_t n = min((size_t)frames, min(total - v->m_pos, (size_t)512));
        const float* s = v->m_wave->m_pcm.data() + v->m_pos * 2;
        for (size_t i = 0; i < n; ++i) {
            buf[i * 2]     = s[i * 2] * v->m_gainL;
            buf[i * 2 + 1] = s[i * 2 + 1] * v->m_gainR;
        }
        SDL_PutAudioStreamData(stream, buf, (int)(n * 2 * sizeof(float)));
        v->m_pos += n;
        frames -= (int)n;
    }
}

bool CVoice::Play(bool loop)
{
    if (!m_stream) return false;
    SDL_LockAudioStream(m_stream);
    SDL_ClearAudioStream(m_stream);
    m_pos = 0;
    m_loop = loop;
    m_feeding = true;
    SDL_UnlockAudioStream(m_stream);
    return true;
}

void CVoice::Stop()
{
    if (!m_stream) return;
    SDL_LockAudioStream(m_stream);
    m_feeding = false;
    SDL_ClearAudioStream(m_stream);
    SDL_UnlockAudioStream(m_stream);
}

bool CVoice::IsPlaying() const
{
    if (!m_stream) return false;
    SDL_LockAudioStream(m_stream);
    const bool playing = m_feeding || SDL_GetAudioStreamQueued(m_stream) > 0 || SDL_GetAudioStreamAvailable(m_stream) > 0;
    SDL_UnlockAudioStream(m_stream);
    return playing;
}

void CVoice::SetVolume(LONG dsVol)
{
    if (m_stream) SDL_SetAudioStreamGain(m_stream, DbToGain(dsVol));
}

// DirectSound pan: > 0 attenuates the left side by pan/100 dB, < 0 the right side.
void CVoice::SetPan(LONG dsPan)
{
    if (!m_stream) return;
    SDL_LockAudioStream(m_stream);
    m_gainL = dsPan > 0 ? DbToGain(-dsPan) : 1.0f;
    m_gainR = dsPan < 0 ? DbToGain(dsPan) : 1.0f;
    SDL_UnlockAudioStream(m_stream);
}

void CVoice::SetFrequency(DWORD f)
{
    if (!m_stream || m_wave->m_rate <= 0) return;
    float r = (float)f / (float)m_wave->m_rate;
    if (r < 0.01f) r = 0.01f;
    if (r > 4.0f) r = 4.0f;
    SDL_SetAudioStreamFrequencyRatio(m_stream, r);
}

// ===========================================================================
//  CSoundStream – stands in for the DirectShow stream of the original
// ===========================================================================
bool CSoundStream::Open(const std::string& path)
{
    Close();
    if (!SoundDevice() || !FileExists(ResolveDataPath(path))) return false;   // CWave::Load resolves too
    m_pWave = new CWave;
    if (!m_pWave->Load(path) || !(m_pVoice = m_pWave->Duplicate())) {
        SowLog("Stream not loaded: %s", path.c_str());
        delete m_pWave; m_pWave = NULL;
        return false;
    }
    return true;
}

void CSoundStream::Close()
{
    Stop();
    if (m_pVoice) { m_pVoice->Release(); m_pVoice = NULL; }
    delete m_pWave; m_pWave = NULL;
}

bool CSoundStream::Run()                                              // IMediaControl::Run
{
    return m_pVoice && m_pVoice->Play(false);
}

bool CSoundStream::Stop()                                             // IMediaControl::Stop
{
    if (!m_pVoice) return false;
    m_pVoice->Stop();
    return true;
}

bool CSoundStream::IsPlaying() const                                  // position < stop time
{
    return m_pVoice && m_pVoice->IsPlaying();
}

// IBasicAudio::put_Volume(-(100 - v) * 30). For v == 0 the original
// passes +10000 (a negated -10000), which put_Volume rejects; here it is silence.
bool CSoundStream::SetVolume(int v)
{
    if (!m_pVoice) return false;
    m_pVoice->SetVolume(VolumeToDS(v));
    return true;
}

// ===========================================================================
//  CSoundSystem
// ===========================================================================
CSoundSystem::CSoundSystem()
    : m_bEnabled(false), m_bActive(true), m_bMusicPlaying(false), m_musicRepeat(0)
{
    ZeroMemory(m_chan, sizeof m_chan);
    ZeroMemory(m_explChan, sizeof m_explChan);
    ZeroMemory(m_slot, sizeof m_slot);
    m_volMusic = m_volVoice = m_volSfx = 100;
    m_bMusicOn = m_bVoiceOn = m_bSfxOn = true;
}

CSoundSystem::~CSoundSystem() { Release(); }

// the streams, the channels, the WAVs, the engine
void CSoundSystem::Release()
{
    m_music.Close();
    m_speech.Close();
    for (SChannel& c : m_chan)     { if (c.buf) { c.buf->Release(); c.buf = NULL; } }
    for (SChannel& c : m_explChan) { if (c.buf) { c.buf->Release(); c.buf = NULL; } }
    ReapOneShots(true);
    for (CWave*& w : m_slot) { delete w; w = NULL; }
    ShutdownDevice();
    m_bEnabled = false;
}

// NOT original: DirectSound (priority level, no global focus) went silent while
// the game window was in the background; SDL does not, so mute the output.
void CSoundSystem::SetFocused(bool on)
{
    if (s_device) SDL_SetAudioDeviceGain(s_device, on ? 1.0f : 0.0f);
}

// NOT original: fire-and-forget WAV (launcher clicks; was sndPlaySound)
void CSoundSystem::ReapOneShots(bool all)
{
    for (size_t i = 0; i < m_oneShots.size();) {
        if (all || !m_oneShots[i].second->IsPlaying()) {
            m_oneShots[i].second->Release();
            delete m_oneShots[i].first;
            m_oneShots.erase(m_oneShots.begin() + i);
        } else ++i;
    }
}

void CSoundSystem::PlayFile(const std::string& path)
{
    ReapOneShots(false);
    CWave* w = new CWave;
    CVoice* v = w->Load(path) ? w->Duplicate() : NULL;
    if (!v) { delete w; return; }
    v->Play(false);
    m_oneShots.push_back(std::make_pair(w, v));
}

void CSoundSystem::LoadWav(const std::string& file, int slot)
{
    if (slot < 0 || slot >= MAX_SLOTS || m_slot[slot] || !m_bEnabled)
        return;
    std::string path = "data/" + file;
    m_slot[slot] = new CWave;
    if (!m_slot[slot]->Load(path)) {
        SowLog("WAV not loaded: %s", path.c_str());
        delete m_slot[slot];
        m_slot[slot] = NULL;
    }
}

// ===========================================================================
// distance drop for a map point (hundredths of a dB), 0xFFFF = out of earshot
//  Two listeners at 1/4 and 3/4 of the view width, half height; the nearest one counts.
// ===========================================================================
int CSoundSystem::DistanceDrop(int x, int y)
{
    const float w = (float)ViewW(), h = (float)ViewH();
    const float dx = fabsf(fabsf(x - g_scrollX - w / 2) - w / 4);
    const float dy = fabsf(y - g_scrollY - h / 2);
    // big views stretch the falloff: a view corner is never further than 400 (-7 dB)
    const float corner = sqrtf(w * w / 16 + h * h / 4);
    const float d = sqrtf(dx * dx + dy * dy) * min(1.0f, 400.0f / corner);

    const int drop = max(0, (int)(d * 3) - 500);       // full volume up to 167, silent from 667
    return drop >= 1500 ? 0xFFFF : drop;
}

// same falloff as a linear gain, 0 = out of earshot
float CSoundSystem::DistanceGain(int x, int y)
{
    const int drop = DistanceDrop(x, y);
    return drop == 0xFFFF ? 0.f : powf(10.f, -drop / 2000.f);
}

// volume for a map point (hundredths of a dB), 0xFFFF = out of earshot
int CSoundSystem::SfxVolume(int x, int y) const
{
    if (m_volSfx == 0) return DSBVOLUME_MIN;
    const int base = (m_volSfx - 100) * 30;
    if (x == -1 || y == -1) return base;               // not positional
    const int drop = DistanceDrop(x, y);
    return drop == 0xFFFF ? 0xFFFF : base - drop;
}

// 0 in the view centre, +-1920 at its edges, clamped to +-4000; -1 -> centre
int CSoundSystem::SfxPan(int x)
{
    if (x == -1) return 0;
    const float half = ViewW() / 2.0f;
    const int p = (int)((x - g_scrollX - half) / half * 1920);
    return max(-4000, min(4000, p));
}

// ===========================================================================
//  Common body: take a free channel (or the first
//  one that has stopped), duplicate the slot's buffer into it, set volume and
//  pan, optionally detune by +-freqPct %, and play.
// ===========================================================================
bool CSoundSystem::PlayOn(SChannel* chans, int n, int slot, int x, int y, bool randFreq, int freqPct, bool loop)
{
    if (slot < 0 || slot >= MAX_SLOTS) return false;
    if (!m_bEnabled || !m_bActive || !m_bSfxOn) return false;
    if (!m_slot[slot]) return false;

    const int vol = SfxVolume(x, y);
    const int pan = SfxPan(x);
    if (vol == 0xFFFF || pan == 0xFFFF || vol == DSBVOLUME_MIN) return false;

    int i = 0;
    while (i < n && chans[i].buf) ++i;
    if (i == n) {                                      // all taken: reuse the first stopped one
        for (i = 0; i < n; ++i)
            if (!chans[i].buf->IsPlaying()) break;
        if (i == n) return false;
        chans[i].buf->Release();
        chans[i].buf = NULL;
    }

    SChannel& c = chans[i];
    c.buf = m_slot[slot]->Duplicate();
    if (!c.buf) return false;
    c.buf->SetVolume(vol);
    c.buf->SetPan(pan);
    if (randFreq) {
        DWORD f = c.buf->GetFrequency();
        const WORD d = (WORD)((f / 100) * freqPct);       // freqPct % of the frequency
        if (Random(2)) f += Random(d);
        else           f -= Random(d);
        c.buf->SetFrequency(f);
    }
    if (!c.buf->Play(loop)) SowLog("cannot play");
    c.x = x; c.y = y; c.pan = pan; c.vol = vol;
    return true;
}

bool CSoundSystem::Play(int slot, int x, int y, bool randFreq, bool loop)
{
    if (slot == -1) return false;
    return PlayOn(m_chan, NUM_CHANNELS, slot, x, y, randFreq, 10, loop);
}

bool CSoundSystem::PlayExplosion(int slot, int x, int y, bool randFreq, bool loop)
{
    if (slot == -1) {
        switch (Random(4)) {
        case 1:  slot = SFX_EXPL_BUILDING; break;      // 0x18
        case 2:  slot = SFX_EXPL_SENTRY;   break;      // 0x1A
        case 3:  slot = SFX_EXPL_UNIT;     break;      // 0x1B
        default: slot = SFX_EXPL_AIRUNIT;  break;      // 0x17
        }
    }
    return PlayOn(m_explChan, NUM_EXPL_CHANNELS, slot, x, y, randFreq, 30, loop);
}

void CSoundSystem::LoadDefaults()
{
    SetMusicVolume(100);
    SetVoiceVolume(100);
    SetSfxVolume(100);
    SetMusicEnabled(true);
    m_bVoiceOn = true;
    m_bSfxOn = true;
}

static int Clamp100(int v) { return v < 0 ? 0 : (v > 100 ? 100 : v); }

void CSoundSystem::SetMusicVolume(int v) { m_volMusic = Clamp100(v); m_music.SetVolume(m_volMusic); }
void CSoundSystem::SetVoiceVolume(int v) { m_volVoice = Clamp100(v); m_speech.SetVolume(m_volVoice); }
void CSoundSystem::SetSfxVolume(int v)   { m_volSfx   = Clamp100(v); }

// data\sounds\music\<folder>\<file> (the original also tried the CD)
bool CSoundSystem::OpenMusicStream(CSoundStream& s, const std::string& file)
{
    return s.Open(ResolveDataPath("data/sounds/music/" + std::string(SowMusicFolder(file)) + "/" + file));
}

// off stops the stream; on reopens the current track (+0x220) if
// PlayMusic was called (+0x5F)
void CSoundSystem::SetMusicEnabled(bool on)
{
    m_bMusicOn = on;
    if (!on) { m_music.Stop(); return; }
    if (!m_bMusicPlaying) return;
    if (OpenMusicStream(m_music, m_strMusic)) {
        m_music.SetVolume(m_volMusic);
        m_music.Run();
    }
}

// ===========================================================================
// per-frame music rotation
//  When the stream has ended: the replay counter +0x60 (clamped to 2) counts
//  down and the same track is requested again; at 0 the next group is picked:
//  level01-04 -> random of 05-07 -> 08-10 -> 11-13 -> 01-04. Other tracks
//  (menu.wav, ...) are requested again. PlayMusic ignores a level01-04 request
//  while a level track is current, so those requests are silent frames.
// ===========================================================================
void CSoundSystem::Update()
{
    if (!m_bActive) return;
    if (m_music.IsPlaying()) return;
    m_music.Close();
    if (m_musicRepeat > 2) m_musicRepeat = 2;
    if (--m_musicRepeat == 0) {
        m_musicRepeat = 1;
        static const char* const kLevel[13] = {
            "level01.wav", "level02.wav", "level03.wav", "level04.wav", "level05.wav",
            "level06.wav", "level07.wav", "level08.wav", "level09.wav", "level10.wav",
            "level11.wav", "level12.wav", "level13.wav" };
        static const int kGroup[13] = { 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3 };
        int group = 100;
        for (int i = 0; i < 13; ++i)
            if (m_strMusic == kLevel[i]) group = kGroup[i];
        if (group != 100) {
            group = (group + 1) % 4;
            switch (group) {
            case 0: { static const char* t[4] = { "level01.wav", "level02.wav", "level03.wav", "level04.wav" };
                      m_strMusic = t[Random(4)]; break; }
            case 1: { static const char* t[3] = { "level05.wav", "level06.wav", "level07.wav" };
                      m_strMusic = t[Random(3)]; break; }
            case 2: { static const char* t[3] = { "level08.wav", "level09.wav", "level10.wav" };
                      m_strMusic = t[Random(3)]; break; }
            case 3: { static const char* t[3] = { "level11.wav", "level12.wav", "level13.wav" };
                      m_strMusic = t[Random(3)]; break; }
            }
        }
    }
    std::string name = m_strMusic;
    PlayMusic(name);
}

// ===========================================================================
// PlayMusic
//  A level01-04 request while a level track is current keeps the current one
//  (the in-game tick asks for a random level01-04 on its first frame). Anything
//  else becomes the current track (+0x220, +0x5F = 1) and starts when music is on.
// ===========================================================================
void CSoundSystem::PlayMusic(const std::string& file)
{
    if (!m_bEnabled) return;
    if (m_bMusicPlaying) {
        static const char* const kLevel[13] = {
            "level01.wav", "level02.wav", "level03.wav", "level04.wav", "level05.wav",
            "level06.wav", "level07.wav", "level08.wav", "level09.wav", "level10.wav",
            "level11.wav", "level12.wav", "level13.wav" };
        bool first = false, cur = false;
        for (int i = 0; i < 4; ++i)  if (file == kLevel[i]) first = true;
        for (int i = 0; i < 13; ++i) if (m_strMusic == kLevel[i]) cur = true;
        if (first && cur) return;
    }
    m_strMusic = file;
    m_bMusicPlaying = true;
    if (!m_bMusicOn) return;
    if (OpenMusicStream(m_music, m_strMusic)) {
        m_music.SetVolume(m_volMusic);
        m_music.Run();
    }
}

void CSoundSystem::StopMusic()
{
    m_bMusicPlaying = false;
    m_music.Stop();
}

// restarts the speech stream with data\sounds\music\<file> (no
// voice-on / active checks in the original)
void CSoundSystem::PlayVoice(const std::string& file)
{
    if (!m_bEnabled) return;
    m_speech.Stop();
    m_speech.Close();
    if (OpenMusicStream(m_speech, file)) {
        m_speech.SetVolume(m_volVoice);
        m_speech.Run();
    }
}

// speech by full path, replaces what is playing
void CSoundSystem::PlayVoiceFile(const std::string& path)
{
    if (!m_bEnabled || !m_bActive || !m_bVoiceOn) return;
    if (m_speech.Open(path)) {
        m_speech.SetVolume(m_volVoice);
        m_speech.Run();
    }
}

// speech by full path, only when the speech stream is idle
// (in-game events, "game saved")
void CSoundSystem::PlaySpeech(const std::string& path)
{
    if (!m_bEnabled || !m_bActive || !m_bVoiceOn) return;
    if (m_speech.IsPlaying()) return;
    if (m_speech.Open(path)) {
        m_speech.SetVolume(m_volVoice);
        m_speech.Run();                                // from the start
    }
}

bool CSoundSystem::Init()
{
    m_bEnabled = false;                                // +0x5F = 0 too in the original
    m_bMusicPlaying = false;
    ZeroMemory(m_slot, sizeof m_slot);
    ZeroMemory(m_chan, sizeof m_chan);
    ZeroMemory(m_explChan, sizeof m_explChan);

    // original: DirectSoundCreate + priority level + a 22050 Hz 16-bit stereo primary
    // buffer. SDL resamples every voice from its own rate into the device format.
    if (!SoundDevice()) return false;
    m_bEnabled = true;

    static const struct { const char* file; int slot; } kWavs[] = {
        { "sounds/sfx/groundunits/antiair/01.wav",       0 },
        { "sounds/sfx/groundunits/artilery/01.wav",      1 },
        { "sounds/sfx/groundunits/artilery/02.wav",      2 },
        { "sounds/sfx/groundunits/artilery/03.wav",      3 },
        { "sounds/sfx/groundunits/canon/01.wav",         4 },
        { "sounds/sfx/groundunits/canon/02.wav",         5 },
        { "sounds/sfx/groundunits/canon/03.wav",         6 },
        { "sounds/sfx/groundunits/special/01.wav",       7 },
        { "sounds/sfx/groundunits/special/02.wav",       8 },
        { "sounds/sfx/groundunits/special/03.wav",       9 },
        { "sounds/sfx/groundunits/flamer/01.wav",       10 },
        { "sounds/Turrets/Cannon/01.wav",                11 },
        { "sounds/Turrets/Antiair/01.wav",               12 },
        { "sounds/Turrets/Plasma/01.wav",                13 },
        { "sounds/Turrets/Rotary/01.wav",                14 },
        { "sounds/Turrets/Defragmentator/01.wav",        15 },
        { "sounds/sfx/groundunits/walker/01.wav",       16 },
        { "sounds/sfx/groundunits/walker/03.wav",       17 },
        { "sounds/sfx/groundunits/walker/05.wav",       18 },
        { "sounds/sfx/groundunits/walker/nuke.wav",     19 },
        { "sounds/sfx/groundunits/antiair/strelba.wav", 20 },
        { "sounds/sfx/groundunits/artilery/strelba.wav",21 },
        { "sounds/sfx/groundunits/canon/strelba.wav",   22 },
        { "sounds/sfx/explodes/airunit.wav",             23 },
        { "sounds/sfx/explodes/building.wav",            24 },
        { "sounds/sfx/explodes/building2.wav",           25 },
        { "sounds/sfx/explodes/sentry.wav",              26 },
        { "sounds/sfx/explodes/unit.wav",                27 },
        { "sounds/sfx/explodes/unit-turet.wav",          28 },
        { "sounds/sfx/cinky/mainmenu-ok.wav",            29 },
        { "sounds/sfx/cinky/mainmenu-move.wav",          30 },
        { "sounds/sfx/cinky/mainmenu-fly.wav",           31 },
        { "sounds/sfx/cinky/save-type.wav",              32 },
        { "sounds/sfx/cinky/options-arrow.wav",          33 },
        { "sounds/sfx/cinky/options-onoff.wav",          34 },
        { "sounds/sfx/cinky/ingame-come.wav",            35 },
        { "sounds/sfx/cinky/ingame-move.wav",            36 },
        { "sounds/sfx/cinky/ingame-select.wav",          37 },
        { "sounds/sfx/cinky/ingame-ano.wav",             38 },
        { "sounds/sfx/cinky/ingame-nie.wav",             39 },
        { "sounds/sfx/cinky/loadsave-pic.wav",           40 },
        { "sounds/sfx/cinky/briefing-location.wav",      41 },
        { "sounds/sfx/cinky/briefing-type.wav",          42 },
        { "sounds/sfx/cinky/briefing-type02.wav",        43 },
        { "sounds/sfx/cinky/briefing-rect01.wav",        44 },
        { "sounds/sfx/cinky/briefing-rect02.wav",        45 },
        { "sounds/sfx/cinky/briefing-blik.wav",          46 },
        { "sounds/sfx/cinky/statistic-top.wav",          47 },
        { "sounds/sfx/cinky/statistic-up.wav",           48 },
        { "sounds/sfx/cinky2/airicon-come.wav",          49 },
        { "sounds/sfx/cinky2/icon-move.wav",             50 },
        { "sounds/sfx/cinky2/infobox-income.wav",        51 },
        { "sounds/sfx/cinky2/infobox-outcome.wav",       52 },
        { "sounds/sfx/cinky2/tt-click.wav",              54 },
        { "sounds/sfx/cinky2/tt-dest.wav",               55 },
        { "sounds/sfx/cinky2/tt-fire.wav",               56 },
        { "sounds/sfx/cinky2/tt-capture.wav",            53 },
        { "sounds/sfx/cinky2/tt-repair.wav",             57 },
        { "sounds/sfx/cinky2/tt-Upgrade.wav",            58 },
        { "sounds/sfx/cinky2/unit-attack.wav",           59 },
        { "sounds/sfx/cinky2/unit-select.wav",           60 },
        { "sounds/sfx/cinky2/unit-dest.wav",             61 },
        { "sounds/Airforces/Carryall/land.wav",          62 },
        { "sounds/Airforces/Bomber/ambient.wav",         63 },
        { "sounds/Airforces/Bomber/whistle.wav",         64 },
        { "sounds/Airforces/Bomber/boom.wav",            65 },
        { "sounds/Airforces/Fighter/fly.wav",            66 },
        { "sounds/Airforces/Fighter/boom.wav",           67 },
        { "sounds/sfx/cinky2/airforce-dest.wav",         68 },
        { "sounds/Airforces/Tripler/fire.wav",           69 },
        { "sounds/Airforces/Meteor/land.wav",            70 },
        { "sounds/Turrets/place.wav",                    72 },
    };
    int loaded = 0;
    for (const auto& w : kWavs) {
        LoadWav(w.file, w.slot);
        if (m_slot[w.slot]) ++loaded;
    }
    SowLog("Sound: %d of %d WAVs loaded", loaded, (int)(sizeof kWavs / sizeof kWavs[0]));
    return true;
}
