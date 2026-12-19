// Sound.h – CSoundSystem (global g_Sound in Game.exe)
// Reference decompilation: Decompiled/24_Sound.cpp
#pragma once
#include "SowCommon.h"
#include <vector>

// Volumes/pans stay in DirectSound units (hundredths of a dB) as in the original;
// CVoice converts them to SDL audio stream gains.
#define DSBVOLUME_MIN (-10000)

// Folder of a music track under Sounds\Music\: Briefing, Ingame or Menu
const char* SowMusicFolder(const std::string& file);

// One loaded WAV kept in memory (0x64-byte CWave object in the original:
// Load, Duplicate).
class CVoice;
class CWave
{
public:
    bool Load(const std::string& path);                  // any WAV SDL reads -> float stereo
    CVoice* Duplicate();                                 // a new voice playing this sample
    std::vector<float> m_pcm;                            // interleaved stereo
    int                m_rate = 0;                       // samples per second
    size_t Frames() const { return m_pcm.size() / 2; }
};

// One CWave playing on its own SDL audio stream (replaces a duplicated DirectSound buffer).
class CVoice
{
public:
    explicit CVoice(const CWave* w) : m_wave(w) {}
    ~CVoice();
    bool Create();
    bool Play(bool loop);
    void Stop();
    bool IsPlaying() const;
    void SetVolume(LONG dsVol);                          // hundredths of a dB, -10000..0
    void SetPan(LONG dsPan);                             // hundredths of a dB, -10000..10000
    DWORD GetFrequency() const { return (DWORD)m_wave->m_rate; }
    void SetFrequency(DWORD f);
    void Release() { delete this; }
private:
    static void SDLCALL Feed(void* self, SDL_AudioStream* stream, int needed, int total);
    const CWave*     m_wave;
    SDL_AudioStream* m_stream = NULL;
    size_t           m_pos = 0;                          // next frame to feed
    bool             m_feeding = false;                  // more data to come
    bool             m_loop = false;
    float            m_gainL = 1.0f, m_gainR = 1.0f;     // pan
};

// Music / speech stream (0x24 bytes at +0x04 and +0x28). The original is a DirectShow
// graph (ctor, Open, Close, Run
// Stop, IsPlaying = position < stop time, SetVolume
// on IBasicAudio). NOT original: the whole WAV goes into one static DirectSound buffer.
class CSoundStream
{
public:
    CSoundStream() : m_pWave(NULL), m_pVoice(NULL) {}
    ~CSoundStream() { Close(); }
    bool Open(const std::string& path);
    void Close();                                        // (stops first)
    bool Run();
    bool Stop();
    bool IsPlaying() const;
    bool SetVolume(int v);
private:
    CWave*  m_pWave;
    CVoice* m_pVoice;
};

class CSoundSystem
{
public:
    enum { MAX_SLOTS = 76,                          // +0x224 .. 0x4C pointers
           NUM_CHANNELS = 8,                        // +0x64,  0x20 each (Play)
           NUM_EXPL_CHANNELS = 5 };                 // +0x164, 0x20 each (PlayExplosion)

    // 0x20-byte playing-buffer record
    struct SChannel {
        CVoice* buf;                                // +0x00 duplicated buffer (now an SDL audio stream)
        int unk04, unk08;
        int x, y;                                   // +0x0C / +0x10 map point
        int pan;                                    // +0x14
        int vol;                                    // +0x18
        int unk1C;
    };

    CSoundSystem();
    ~CSoundSystem();
    bool Init();
    void Release();
    void LoadWav(const std::string& file, int slot);    // (prefixes "data\")

    // (slot, x, y, randFreq, loop): x/y = map point or -1 for a
    // non-positional sound; randFreq = +-10 % frequency
    bool Play(int slot, int x = -1, int y = -1, bool randFreq = false, bool loop = false);
    // same on the explosion channels, slot -1 = random of 0x17/0x18/0x1A/0x1B
    // randFreq = +-30 %
    bool PlayExplosion(int slot, int x = -1, int y = -1, bool randFreq = false, bool loop = false);

    void Update();                                  // music rotation
    void PlayMusic(const std::string& file);        // (data\sounds\music\<file>, CD fallback)
    void StopMusic();
    void PlaySpeech(const std::string& path);       // (full path, only when the speech stream is idle)
    void PlayVoice(const std::string& file);        // (data\sounds\music\<file>, restarts the speech stream)
    void PlayVoiceFile(const std::string& path);    // (full path, restarts the speech stream)
    void LoadDefaults();
    void SetMusicVolume(int v);
    void SetVoiceVolume(int v);
    void SetSfxVolume(int v);
    void SetMusicEnabled(bool on);
    void SetActive(bool on) { m_bActive = on; }
    void SetFocused(bool on);                       // NOT original: mute while the window is in the background
    void PlayFile(const std::string& path);         // NOT original: one-shot WAV (launcher clicks)

    int  SfxVolume(int x, int y) const;             // (0xFFFF = out of earshot)
    static int SfxPan(int x);
    static int DistanceDrop(int x, int y);          // (0xFFFF = out of earshot)
    static float DistanceGain(int x, int y);        // 0..1, also scales the camera shake

    CSoundStream  m_music;                          // +0x04
    CSoundStream  m_speech;                         // +0x28
    bool          m_bEnabled;                       // +0x4C  sound ready
    bool          m_bActive;                        // +0x4D  1 at start; 0 while a level loads / videos
    int           m_volMusic;                       // +0x50  ZVUK / HUDBA volume
    int           m_volVoice;                       // +0x54  ZVUK / HLAS volume
    int           m_volSfx;                         // +0x58  ZVUK / EFEKTY volume
    bool          m_bMusicOn;                       // +0x5C  ZVUK / HUDBA on
    bool          m_bVoiceOn;                       // +0x5D  ZVUK / HLAS on
    bool          m_bSfxOn;                         // +0x5E  ZVUK / EFEKTY on
    bool          m_bMusicPlaying;                  // +0x5F  PlayMusic called, StopMusic not
    unsigned      m_musicRepeat;                    // +0x60  Update replay counter
    SChannel      m_chan[NUM_CHANNELS];             // +0x64
    SChannel      m_explChan[NUM_EXPL_CHANNELS];    // +0x164
    std::vector<std::pair<CWave*, CVoice*>> m_oneShots;   // PlayFile voices
    std::string       m_strMusic;                   // +0x220 current track name
    CWave*        m_slot[MAX_SLOTS];                // +0x224

private:
    bool PlayOn(SChannel* chans, int n, int slot, int x, int y, bool randFreq, int freqPct, bool loop);
    bool OpenMusicStream(CSoundStream& s, const std::string& file);
    void ReapOneShots(bool all);
};

// The SDL playback device (opened on first use; 0 when audio is unavailable).
SDL_AudioDeviceID SoundDevice();

extern CSoundSystem g_Sound;

// 0..100 -> -(100 - v) * 30 hundredths of a dB (linear)
inline LONG VolumeToDS(int v)
{
    if (v <= 0) return DSBVOLUME_MIN;
    LONG a = -(100 - v) * 30;
    return a < DSBVOLUME_MIN ? DSBVOLUME_MIN : a;
}

// Slot numbers used by the original (index into CSoundSystem::m_slot)
enum SowSfx
{
    SFX_ANTIAIR_01 = 0, SFX_ARTILERY_01, SFX_ARTILERY_02, SFX_ARTILERY_03,
    SFX_CANON_01, SFX_CANON_02, SFX_CANON_03,
    SFX_SPECIAL_01, SFX_SPECIAL_02, SFX_SPECIAL_03, SFX_FLAMER_01,
    SFX_TURET_01, SFX_TURET_02, SFX_TURET_03, SFX_TURET_04, SFX_TURET_05,
    SFX_WALKER_01, SFX_WALKER_03, SFX_WALKER_05, SFX_WALKER_NUKE,
    SFX_ANTIAIR_STRELBA, SFX_ARTILERY_STRELBA, SFX_CANON_STRELBA,
    SFX_EXPL_AIRUNIT, SFX_EXPL_BUILDING, SFX_EXPL_BUILDING2, SFX_EXPL_SENTRY,
    SFX_EXPL_UNIT, SFX_EXPL_UNIT_TURET,
    SFX_MAINMENU_OK, SFX_MAINMENU_MOVE, SFX_MAINMENU_FLY, SFX_SAVE_TYPE,
    SFX_OPTIONS_ARROW, SFX_OPTIONS_ONOFF, SFX_INGAME_COME, SFX_INGAME_MOVE,
    SFX_INGAME_SELECT, SFX_INGAME_ANO, SFX_INGAME_NIE, SFX_LOADSAVE_PIC,
    SFX_BRIEFING_LOCATION, SFX_BRIEFING_TYPE, SFX_BRIEFING_TYPE02,
    SFX_BRIEFING_RECT01, SFX_BRIEFING_RECT02, SFX_BRIEFING_BLIK,
    SFX_STATISTIC_TOP, SFX_STATISTIC_UP,
    SFX_AIRICON_COME, SFX_ICON_MOVE, SFX_INFOBOX_INCOME, SFX_INFOBOX_OUTCOME,
    SFX_TT_CAPTURE = 53, SFX_TT_CLICK = 54, SFX_TT_DEST = 55, SFX_TT_FIRE = 56,
    SFX_TT_REPAIR = 57, SFX_TT_UPGRADE, SFX_UNIT_ATTACK, SFX_UNIT_SELECT, SFX_UNIT_DEST,
    SFX_CARRYALL_LAND, SFX_HERCULES, SFX_HERCULES_HVIZD, SFX_HERCULES_BOOM,
    SFX_STIHAC, SFX_STIHAC_BOOM, SFX_AIRFORCE_DEST, SFX_TRIPLER_FIRE, SFX_METEOR,
    SFX_UNUSED_71 = 71,
    SFX_TURRET_PLACE = 72
};
