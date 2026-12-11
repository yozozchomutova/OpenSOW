// SgvPlayer.cpp – the .sgv player (Open, Update, Close).
// Originally DirectShow amstream into a DirectDraw surface; now pl_mpeg
// (MPEG-1) and an own MS Video 1 decoder (AVI), see SgvPlayer.h.
#include "SgvPlayer.h"
#include "Renderer.h"
#include "OpenData.h"
#include "SowGlobals.h"
#include "Sound.h"
#include "Timer.h"
#include "pl_mpeg/pl_mpeg.h"
#include <string.h>

CSgvPlayer g_Video;

static inline WORD Rgb565(BYTE r, BYTE g, BYTE b)
{
    return (WORD)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

CSgvPlayer::CSgvPlayer() {}
CSgvPlayer::~CSgvPlayer() { Close(); }

void CSgvPlayer::ResizeFrame(int w, int h)
{
    if (m_frame && m_frame->Width() == w && m_frame->Height() == h) return;
    if (m_frame) m_frame->Release();
    m_frame = SowSurface::Create(w, h, "video frame");
    m_haveFrame = false;
}

bool CSgvPlayer::Open(const std::string& fileIn, int x, int y)
{
    Close();
    std::string file = ResolveDataPath(fileIn);       // NOT original: OpenSOWData *.mpg
    m_file = file;
    m_x = x; m_y = y;

    // sniff the container: AVI ("RIFF....AVI ") or MPEG (anything else)
    FILE* f = SowFopen(file, "rb");
    if (!f) { SowLog("SGV: can't open %s", file.c_str()); return true; }
    BYTE head[12] = {};
    size_t got = fread(head, 1, sizeof head, f);
    bool avi = got == 12 && !memcmp(head, "RIFF", 4) && !memcmp(head + 8, "AVI ", 4);
    std::vector<BYTE> data;
    if (avi) {
        fseek(f, 0, SEEK_END);
        long size = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (size > 0) { data.resize(size); data.resize(fread(data.data(), 1, size, f)); }
    }
    fclose(f);

    m_open = avi ? OpenAvi(data) : OpenMpeg(file);
    if (!m_open) {                                     // the original goes on without the video
        SowLog("SGV: %s can't be played - skipped", file.c_str());
        Close();
    }
    return true;                                       // the original never fails here
}

// ===========================================================================
//  MPEG-1 (video + MP2 audio) via pl_mpeg
// ===========================================================================
bool CSgvPlayer::OpenMpeg(const std::string& file)
{
    m_plm = plm_create_with_filename(SowNativePath(file).c_str());
    if (!m_plm || !plm_has_headers(m_plm) || plm_get_num_video_streams(m_plm) < 1) {
        SowLog("SGV: %s is not an MPEG-1 program stream", file.c_str());
        return false;
    }
    plm_set_loop(m_plm, 0);
    m_vw = m_dw = plm_get_width(m_plm);
    m_vh = m_dh = plm_get_height(m_plm);
    if (m_dw <= 0 || m_dh <= 0) return false;
    ResizeFrame(m_dw, m_dh);
    if (!m_frame) return false;

    // ---- audio: float stereo into an SDL audio stream (optional) ----
    m_audioEos = true;
    const int rate = plm_get_samplerate(m_plm);
    if (SoundDevice() && plm_get_num_audio_streams(m_plm) > 0 && rate > 0) {
        plm_set_audio_enabled(m_plm, 1);
        const SDL_AudioSpec spec = { SDL_AUDIO_F32, 2, rate };
        m_audio = SDL_CreateAudioStream(&spec, &spec);
    } else {
        plm_set_audio_enabled(m_plm, 0);
    }
    if (m_audio) {
        m_audioBytesPerSec = (UINT32)rate * 2 * sizeof(float);
        m_audioEos = false;
    }

    m_videoEos = false;
    m_pendingFrame = false;
    m_nextVideoHns = 0;
    SowLog("SGV: %s %dx%d (MPEG-1)%s", file.c_str(), m_dw, m_dh, m_audio ? " + audio" : "");
    return true;
}

// Decodes the next video frame into m_pendingPixels. False at end of stream.
bool CSgvPlayer::ReadVideoFrame()
{
    plm_frame_t* fr = plm_decode_video(m_plm);
    if (!fr) return false;
    std::vector<BYTE> rgb((size_t)m_vw * m_vh * 3);
    plm_frame_to_rgb(fr, rgb.data(), m_vw * 3);
    m_pendingPixels.resize((size_t)m_dw * m_dh * 2);
    WORD* d = (WORD*)m_pendingPixels.data();
    for (int y = 0; y < m_dh; ++y) {
        const BYTE* s = rgb.data() + (size_t)y * m_vw * 3;
        for (int x = 0; x < m_dw; ++x, s += 3)
            *d++ = Rgb565(s[0], s[1], s[2]);
    }
    m_pendingHns = (long long)(fr->time * 1e7);
    m_pendingFrame = true;
    return true;
}

void CSgvPlayer::PumpAudio(long long nowHns)
{
    if (!m_audio) return;
    // keep about half a second queued
    while (!m_audioEos && (UINT32)SDL_GetAudioStreamQueued(m_audio) < m_audioBytesPerSec / 2) {
        plm_samples_t* smp = plm_decode_audio(m_plm);
        if (!smp) {
            m_audioEos = true;
            SDL_FlushAudioStream(m_audio);
            break;
        }
        SDL_PutAudioStreamData(m_audio, smp->interleaved, (int)(smp->count * 2 * sizeof(float)));
    }
    (void)nowHns;
}

bool CSgvPlayer::StepMpeg(long long nowHns)
{
    // show the newest frame whose time has come
    for (;;) {
        if (!m_pendingFrame) {
            if (m_videoEos) break;
            if (!ReadVideoFrame()) { m_videoEos = true; break; }
        }
        if (m_haveFrame && m_pendingHns > nowHns) break;   // not yet
        SurfaceDesc sd;
        if (m_frame->Lock(&sd)) {
            const WORD* s = (const WORD*)m_pendingPixels.data();
            for (int y = 0; y < m_dh; ++y)
                memcpy((BYTE*)sd.lpSurface + (size_t)y * sd.lPitch, s + (size_t)y * m_dw, (size_t)m_dw * 2);
            m_frame->Unlock();
        }
        m_haveFrame = true;
        m_pendingFrame = false;
    }
    PumpAudio(nowHns);
    if (m_videoEos && !m_pendingFrame) {
        // let the sound track finish too
        if (m_audio && !m_audioEos) return true;
        if (m_audio && SDL_GetAudioStreamQueued(m_audio) + SDL_GetAudioStreamAvailable(m_audio) > 0) return true;
        return false;
    }
    return true;
}

// ===========================================================================
//  AVI: own RIFF walker + MS Video 1 (CRAM) 8-bit decoder
// ===========================================================================
static DWORD Rd32(const BYTE* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((DWORD)p[3] << 24); }

bool CSgvPlayer::OpenAvi(const std::vector<BYTE>& data)
{
    m_avi = data;
    const BYTE* b = m_avi.data();
    const size_t n = m_avi.size();
    DWORD scale = 0, rate = 0;
    int w = 0, h = 0, bpp = 0;
    DWORD handler = 0, compression = 0;
    bool palOk = false;

    // walk the chunk tree; LISTs (hdrl, strl, movi, rec) are descended into
    size_t movi = 0, moviEnd = 0;
    std::vector<std::pair<size_t, size_t>> stack{ { 12, n } };
    bool inVids = false;
    while (!stack.empty()) {
        size_t& pos = stack.back().first;
        const size_t end = stack.back().second;
        if (pos + 8 > end) { stack.pop_back(); continue; }
        const BYTE* c = b + pos;
        DWORD sz = Rd32(c + 4);
        size_t dataPos = pos + 8, next = dataPos + sz + (sz & 1);
        if (dataPos + sz > end) { stack.pop_back(); continue; }
        pos = next;
        if (!memcmp(c, "LIST", 4) && sz >= 4) {
            if (!memcmp(c + 8, "movi", 4)) { movi = dataPos + 4; moviEnd = dataPos + sz; continue; }
            stack.push_back({ dataPos + 4, dataPos + sz });
        } else if (!memcmp(c, "strh", 4) && sz >= 32) {
            inVids = !memcmp(c + 8, "vids", 4);
            if (inVids) { handler = Rd32(c + 12); scale = Rd32(c + 28); rate = Rd32(c + 32); }
        } else if (!memcmp(c, "strf", 4) && inVids && sz >= 40) {
            const BYTE* bi = c + 8;
            w = (int)Rd32(bi + 4);
            h = (int)Rd32(bi + 8);
            bpp = bi[14] | (bi[15] << 8);
            compression = Rd32(bi + 16);
            DWORD used = Rd32(bi + 32);
            if (!used) used = 256;
            if (bpp == 8 && sz >= 40 + used * 4) {
                for (DWORD i = 0; i < used && i < 256; ++i) {
                    const BYTE* q = bi + Rd32(bi) + i * 4;     // after biSize bytes: B G R X
                    m_pal[i] = Rgb565(q[2], q[1], q[0]);
                }
                palOk = true;
            }
            inVids = false;
        }
    }
    const bool cram = compression == MAKEFOURCC('C', 'R', 'A', 'M') || compression == MAKEFOURCC('M', 'S', 'V', 'C') ||
                      compression == MAKEFOURCC('c', 'r', 'a', 'm') || compression == MAKEFOURCC('m', 's', 'v', 'c') ||
                      handler == MAKEFOURCC('M', 'S', 'V', 'C') || handler == MAKEFOURCC('C', 'R', 'A', 'M');
    if (!cram || bpp != 8 || !palOk || w <= 0 || h <= 0 || (w & 3) || (h & 3) || !movi || !rate) {
        char cc[5] = {};
        memcpy(cc, &compression, 4);
        SowLog("SGV: AVI codec '%s' %dx%d %dbpp not supported", cc, w, h, bpp);
        return false;
    }

    // video chunks ("00dc" / "00db") in order; "rec " lists are descended into
    stack.assign(1, { movi, moviEnd });
    while (!stack.empty()) {
        size_t& pos = stack.back().first;
        const size_t end = stack.back().second;
        if (pos + 8 > end) { stack.pop_back(); continue; }
        const BYTE* c = b + pos;
        DWORD sz = Rd32(c + 4);
        size_t dataPos = pos + 8;
        if (dataPos + sz > end) { stack.pop_back(); continue; }
        pos = dataPos + sz + (sz & 1);
        if (!memcmp(c, "LIST", 4)) { stack.push_back({ dataPos + 4, dataPos + sz }); continue; }
        if (c[0] == '0' && c[1] == '0' && c[2] == 'd' && (c[3] == 'c' || c[3] == 'b'))
            m_aviFrames.push_back(dataPos);
    }
    if (m_aviFrames.empty()) return false;

    m_vw = m_dw = w; m_vh = m_dh = h;
    m_index8.assign((size_t)w * h, 0);
    m_aviFrame = -1;
    m_aviFrameHns = (long long)scale * 10000000ll / rate;
    ResizeFrame(w, h);
    if (!m_frame) return false;
    SowLog("SGV: %s %dx%d, %d frames (AVI, MS Video 1)", m_file.c_str(), w, h, (int)m_aviFrames.size());
    return true;
}

// MS Video 1, 8-bit: 4x4 blocks, bottom-up block rows; 1-, 2- and 8-colour blocks and skips.
static void DecodeCram8(const BYTE* src, size_t len, BYTE* img, int w, int h)
{
    const int bw = w / 4, bh = h / 4;
    int total = bw * bh, skip = 0;
    size_t p = 0;
    for (int by = bh - 1; by >= 0; --by) {
        for (int bx = 0; bx < bw; ++bx) {
            BYTE* blk = img + (size_t)(by * 4 + 3) * w + bx * 4;     // bottom row of the block
            if (skip) { --skip; --total; continue; }
            if (p + 2 > len) return;
            BYTE a = src[p++], b = src[p++];
            if (a == 0 && b == 0 && total == 0) return;
            if ((b & 0xFC) == 0x84) {                    // skip run
                skip = ((b - 0x84) << 8) + a - 1;
            } else if (b < 0x80) {                       // 2 colours
                if (p + 2 > len) return;
                BYTE col[2] = { src[p], src[p + 1] }; p += 2;
                unsigned flags = (b << 8) | a;
                for (int y = 0; y < 4; ++y)
                    for (int x = 0; x < 4; ++x, flags >>= 1)
                        blk[x - (ptrdiff_t)y * w] = col[(flags & 1) ^ 1];
            } else if (b >= 0x90) {                      // 8 colours (2 per quadrant)
                if (p + 8 > len) return;
                const BYTE* col = src + p; p += 8;
                unsigned flags = (b << 8) | a;
                for (int y = 0; y < 4; ++y)
                    for (int x = 0; x < 4; ++x, flags >>= 1)
                        blk[x - (ptrdiff_t)y * w] = col[((y & 2) << 1) + (x & 2) + ((flags & 1) ^ 1)];
            } else {                                     // 1 colour
                for (int y = 0; y < 4; ++y)
                    memset(blk - (ptrdiff_t)y * w, a, 4);
            }
            --total;
        }
    }
}

bool CSgvPlayer::StepAvi(long long nowHns)
{
    int want = m_aviFrameHns > 0 ? (int)(nowHns / m_aviFrameHns) : m_aviFrame + 1;
    if (want >= (int)m_aviFrames.size()) return false;
    if (want <= m_aviFrame) return true;
    while (m_aviFrame < want) {                         // delta frames: decode every one
        ++m_aviFrame;
        size_t off = m_aviFrames[m_aviFrame];
        DWORD sz = Rd32(m_avi.data() + off - 4);
        if (sz) DecodeCram8(m_avi.data() + off, sz, m_index8.data(), m_vw, m_vh);
    }
    SurfaceDesc sd;
    if (m_frame->Lock(&sd)) {
        for (int y = 0; y < m_vh; ++y) {
            WORD* d = (WORD*)((BYTE*)sd.lpSurface + (size_t)y * sd.lPitch);
            const BYTE* s = m_index8.data() + (size_t)y * m_vw;
            for (int x = 0; x < m_vw; ++x) d[x] = m_pal[s[x]];
        }
        m_frame->Unlock();
    }
    m_haveFrame = true;
    return true;
}

bool CSgvPlayer::Update()
{
    if (!m_open || m_ended || !m_frame) return false;
    if (!m_started) {
        m_started = true;
        m_startUs = SowTimeUs();
        if (m_audio) SDL_BindAudioStream(SoundDevice(), m_audio);
    }
    const long long nowHns = (long long)(SowTimeUs() - m_startUs) * 10;
    bool more = m_plm ? StepMpeg(nowHns) : StepAvi(nowHns);
    if (!more) { m_ended = true; return false; }
    return true;
}

void CSgvPlayer::Close()
{
    if (m_audio) { SDL_DestroyAudioStream(m_audio); m_audio = nullptr; }
    if (m_plm) { plm_destroy(m_plm); m_plm = nullptr; }
    if (m_frame) { m_frame->Release(); m_frame = nullptr; }
    m_avi.clear(); m_avi.shrink_to_fit();
    m_aviFrames.clear();
    m_index8.clear();
    m_pendingPixels.clear();
    m_open = m_ended = m_started = m_haveFrame = m_pendingFrame = false;
    m_videoEos = false; m_audioEos = true;
    m_aviFrame = -1;
}

void CSgvPlayer::DrawGpu(bool fullScreen) const
{
    if (!m_open || !m_haveFrame || !m_frame) return;
    const RECT dst = fullScreen ? RECT{ 0, 20, 640, 460 }
                                : RECT{ m_x, m_y, m_x + m_frame->Width(), m_y + m_frame->Height() };
    Gfx::DrawSurface(m_frame, &dst);
}
