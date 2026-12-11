// SgvPlayer.h – the .sgv video player (global object in Game.exe).
//
// .sgv files are plain MPEG-1 or AVI files with another extension:
//   mI/mO.sgv, Mxx.sgv  MPEG-1 system streams (intro, outro, per-mission videos)
//   mB.sgv  128x112 MS Video 1 (CRAM, 8-bit), 100 frames at 12.5 fps – small looping
//           animation in the top-left corner of the briefing screen
//   mA.sgv  640x480 Indeo Video 5 (IV50) – campaign intro
// The original played them with DirectShow multimedia streaming (amstream) straight
// into a DirectDraw surface. Now:
//   MPEG-1 -> pl_mpeg (video to RGB565, MP2 audio -> SDL audio stream)
//   AVI    -> own RIFF reader + MS Video 1 decoder
// Indeo 5 has no decoder: mA.sgv fails to open, Update() returns
// false at once and the game goes on without it (as the original did there).
#pragma once
#include "SowCommon.h"
#include <vector>

typedef struct plm_t plm_t;

class CSgvPlayer
{
public:
    CSgvPlayer();
    ~CSgvPlayer();
    // Open(file, x, y): DrawGpu shows `file` at (x, y)
    bool Open(const std::string& file, int x, int y);
    // Advances to the current time; false at end of stream or on error
    bool Update();
    // Close: stops and releases everything
    void Close();
    // The current frame at the Open position; fullScreen scales it into (0,20)-(640,460)
    void DrawGpu(bool fullScreen = false) const;

private:
    bool OpenMpeg(const std::string& file);
    bool OpenAvi(const std::vector<BYTE>& data);
    bool StepMpeg(long long nowHns);
    bool StepAvi(long long nowHns);
    bool ReadVideoFrame();
    void PumpAudio(long long nowHns);
    void ResizeFrame(int w, int h);

    std::string     m_file;
    int         m_x = 0, m_y = 0;
    bool        m_open = false;
    bool        m_ended = false;
    bool        m_started = false;          // clock running (first frame shown)
    unsigned long long m_startUs = 0;
    SowSurface* m_frame = nullptr;          // current frame, RGB565
    bool        m_haveFrame = false;

    // ---- pl_mpeg (MPEG-1) ----
    plm_t*               m_plm = nullptr;
    int                  m_vw = 0, m_vh = 0;           // decoded frame size
    int                  m_dw = 0, m_dh = 0;           // display size (aperture)
    long long            m_nextVideoHns = 0;          // timestamp of the frame after the current one
    bool                 m_videoEos = false;
    bool                 m_pendingFrame = false;      // a decoded frame waits for its time
    long long            m_pendingHns = 0;
    std::vector<BYTE>    m_pendingPixels;             // RGB565, m_dw x m_dh
    SDL_AudioStream*     m_audio = nullptr;           // bound to the device when the clock starts
    bool                 m_audioEos = true;
    UINT32               m_audioBytesPerSec = 0;

    // ---- AVI / MS Video 1 ----
    std::vector<BYTE>    m_avi;
    std::vector<size_t>  m_aviFrames;                 // offset of each video chunk's data (size at -4)
    std::vector<BYTE>    m_index8;                    // 8-bit frame being built (delta frames)
    WORD                 m_pal[256] = {};
    int                  m_aviFrame = -1;
    long long            m_aviFrameHns = 0;           // duration of one frame
};

extern CSgvPlayer g_Video;
