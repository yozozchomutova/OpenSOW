// SaveLoad.cpp – the load / save screen and the savegame files
// Reference: Decompiled/27_SaveLoad.cpp, addresses: SOW_Addresses.h namespace saveload.
//
// Reconstructed: the screen (Init, Update, Draw
// the crawling lights, typing a name), the .info header + thumbnail
// ), the checksum, the Huffman packer
// unpacker and SaveGame / LoadGame. The game state
// itself (CGameFrame::Serialize) is in SaveGame.cpp.
// NOT original: the stream goes through memory instead of the temp file savegame\tNN.
#include "SaveLoad.h"
#include "PlayerInput.h"
#include "Font.h"
#include "SaveGame.h"
#include "SaveArchive.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "LevelMap.h"
#include "JpegLoader.h"
#include "Sprites.h"
#include "SpriteFont.h"
#include "Sound.h"
#include "Projectile.h"
#include "TextUi.h"
#include <vector>

CSaveLoadMenu g_saveMenu;

static SowSurface* g_loadSrf = NULL;          // data\pictures\load.srf
static Gfx::Texture* s_bgTex;                          // GPU copies: background, thumbnail
static Gfx::Texture* s_thumbTex;
static std::vector<WORD> s_thumbShown;                 // pixels s_thumbTex was made from
static SowFrame g_loadsaveB[50];                       // sprites2\menu\loadsave_b
static BYTE*    g_loadsaveBData = NULL;
static int      s_rowX[4];                             // x of the 4 light columns
static int      s_row0Y;                               // y of row 0 (rows 32 px apart)
static bool     s_collectChars = false;
static std::vector<UINT> s_chars;

static const char kQuickSave[] = "Rychl\xE9 ulo\x9E" "en\xED hry";   // "Quick save"

static int RandN(int n) { return n > 0 ? rand() % n : 0; }

// ESC / Enter edges: the original reads the profile key table (1 = pressed this frame)
static BYTE s_prevKeys[256];                           // NOT original
static bool KeyHit(int dik) { return (g_keys[dik] & 0x80) && !(s_prevKeys[dik] & 0x80); }

// ===========================================================================
//  Files
// ===========================================================================
static std::string SlotName(int slot)
{
    std::string s;
    if (slot < 0 || slot > 99) slot = 0;
    s = StrFormat("%02d", slot);
    return s;
}
// NOT original: OpenSOWData\SaveGame\ (the original used savegame\ in the game folder)
static std::string InfoPath(int slot) { return SowSaveGameDir() + "savegame_" + SlotName(slot) + ".info"; }
static std::string DataPath(int slot) { return SowSaveGameDir() + "savegame_" + SlotName(slot) + ".data"; }

static DWORD FileByteSum(const std::string& path)      // (0 when it can't be opened)
{
    FILE* f = SowFopen(path, "rb");
    if (!f) return 0;
    DWORD sum = 0;
    BYTE buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        for (size_t i = 0; i < n; ++i) sum += buf[i];
    fclose(f);
    return sum;
}

// load side: WORD 2, WORD 0x1E5, DWORD checksum, CString name, time, date,
// weekday, DWORD pixel format, WORD thumb[160*120]. `thumb` NULL: stop after the date.
struct SlotInfo { WORD ver; DWORD checksum; std::string name, time, date, wday; DWORD fmt; };
static bool ReadInfoFile(int slot, SlotInfo* si, WORD* thumb)
{
    SowArchive ar(false);
    if (!ar.LoadFile(InfoPath(slot))) return false;
    try {
        WORD tag;
        ar >> si->ver >> tag >> si->checksum >> si->name >> si->time >> si->date;
        if (thumb) {
            ar >> si->wday >> si->fmt;
            ar.Read(thumb, CSaveLoadMenu::THUMB_W * CSaveLoadMenu::THUMB_H * 2);
        }
    } catch (const std::exception&) {
        return false;
    }
    return true;
}

bool ReadSlotInfo(int slot, std::string* name, std::string* time, std::string* date)
{
    *name = "Pr\xE1zdn\xE1 pozice...";                // "empty slot..."
    *time = "bez \xE8" "asu";                          // "no time"
    *date = "bez data";                                // "no date"
    SlotInfo si;
    if (!ReadInfoFile(slot, &si, NULL)) return false;
    *name = si.name;  *time = si.time;  *date = si.date;
    if (si.checksum != FileByteSum(DataPath(slot))) {
        *name = "savegame is damaged!!!";
        return false;
    }
    return true;
}

// Huffman unpack (to memory here; the original writes savegame\tNN).
// DWORD size, WORD root, for i = root..0: BYTE symbol, WORD left, WORD right,
// then DWORDs of code bits, MSB first, 1 = right; a leaf has left == right == 0xFFFF.
static bool UnpackData(const std::string& path, std::vector<BYTE>& out)
{
    FILE* f = SowFopen(path, "rb");
    if (!f) { FatalError("Can't open a compressed input file."); return false; }
    std::vector<BYTE> in;
    BYTE buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) in.insert(in.end(), buf, buf + n);
    fclose(f);

    size_t p = 0;
    auto rd = [&](void* d, size_t k) { if (p + k > in.size()) return false; memcpy(d, &in[p], k); p += k; return true; };
    DWORD size; WORD root;
    if (!rd(&size, 4) || !rd(&root, 2) || root >= 0x200) return false;
    struct Node { BYTE sym; WORD l, r; } nodes[0x200];
    for (int i = root; i >= 0; --i)
        if (!rd(&nodes[i].sym, 1) || !rd(&nodes[i].l, 2) || !rd(&nodes[i].r, 2)) return false;
    out.clear();
    out.reserve(size);
    WORD cur = root;
    while (out.size() < size) {
        DWORD w;
        if (!rd(&w, 4)) return false;
        for (int bit = 31; bit >= 0 && out.size() < size; --bit) {
            cur = ((w >> bit) & 1) ? nodes[cur].r : nodes[cur].l;
            if (cur > root) return false;
            if (nodes[cur].l == 0xFFFF && nodes[cur].r == 0xFFFF) {
                out.push_back(nodes[cur].sym);
                cur = root;
            }
        }
    }
    return true;
}

// Huffman pack (from memory here; the original packs savegame\tNN).
// Leaves one per byte value present, in value order; the tree joins the
// two smallest frequencies, left = the smallest; codes leaf -> root
// at most 32 bits; header, data.
static bool PackData(const std::vector<BYTE>& in, const std::string& path)
{
    struct Node { BYTE sym; DWORD freq; WORD l, r, parent; };
    std::vector<Node> nodes;
    DWORD count[256] = {};
    for (BYTE c : in) ++count[c];
    for (int c = 0; c < 256; ++c)
        if (count[c]) nodes.push_back(Node{ (BYTE)c, count[c], 0xFFFF, 0xFFFF, 0xFFFF });
    if (nodes.empty()) nodes.push_back(Node{ 0, 1, 0xFFFF, 0xFFFF, 0xFFFF });
    if (nodes.size() == 1) nodes.push_back(Node{ (BYTE)(nodes[0].sym + 1), 1, 0xFFFF, 0xFFFF, 0xFFFF });   // NOT original: a root needs two children
    std::vector<bool> live(nodes.size(), true);
    for (;;) {
        int a = -1, b = -1;
        for (int i = 0; i < (int)nodes.size(); ++i) {
            if (!live[i]) continue;
            if (a < 0 || nodes[i].freq < nodes[a].freq) { b = a; a = i; }
            else if (b < 0 || nodes[i].freq < nodes[b].freq) b = i;
        }
        if (b < 0) break;
        Node n = { 0, nodes[a].freq + nodes[b].freq, (WORD)a, (WORD)b, 0xFFFF };
        nodes[a].parent = nodes[b].parent = (WORD)nodes.size();
        live[a] = live[b] = false;
        nodes.push_back(n);
        live.push_back(true);
    }
    const WORD root = (WORD)(nodes.size() - 1);
    DWORD code[256] = {}, clen[256] = {};
    const int leaves = (int)(nodes.size() + 1) / 2;
    for (int i = 0; i < leaves; ++i) {
        DWORD bits = 0, len = 0;
        for (WORD k = (WORD)i; k != root; k = nodes[k].parent) {
            if (len >= 32) { FatalError("Error while compressing/uncompressing file occured"); return false; }
            if (nodes[nodes[k].parent].r == k) bits |= 1u << len;
            ++len;
        }
        code[nodes[i].sym] = bits;  clen[nodes[i].sym] = len;
    }
    std::vector<BYTE> out;
    auto put = [&](const void* d, size_t k) { out.insert(out.end(), (const BYTE*)d, (const BYTE*)d + k); };
    const DWORD size = (DWORD)in.size();
    put(&size, 4);  put(&root, 2);
    for (int i = root; i >= 0; --i) { put(&nodes[i].sym, 1);  put(&nodes[i].l, 2);  put(&nodes[i].r, 2); }
    DWORD word = 0;  int used = 0;
    for (BYTE c : in)
        for (int k = (int)clen[c] - 1; k >= 0; --k) {   // the bit nearest the root first
            word = (word << 1) | ((code[c] >> k) & 1);
            if (++used == 32) { put(&word, 4); word = 0; used = 0; }
        }
    if (used) { word <<= 32 - used; put(&word, 4); }
    FILE* f = SowFopen(path, "wb");
    if (!f) { FatalError("Can't open output compressed file."); return false; }
    const bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}

static DWORD FreeDiskKB() { return SowFreeDiskKB(SowCurrentDir()); }   // (current drive)

// strftime of the current local time
static std::string NowText(const char* fmt)
{
    const time_t t = time(NULL);
    struct tm lt;
#ifdef _WIN32
    localtime_s(&lt, &t);
#else
    localtime_r(&t, &lt);
#endif
    char buf[256] = "";
    strftime(buf, sizeof buf, fmt, &lt);
    return buf;
}

static bool s_justLoaded = false;                      // NOT original: keep the loaded scroll position

bool SaveGameSlot(const std::string& name, int slot)
{
    const std::string nn = SlotName(slot);
    if (FreeDiskKB() < 2000)
        return FatalError("Error: you need more that 2MB free space on your harddisk!");
    SowSaveGameDir();                                  // NOT original: creates OpenSOWData\SaveGame
    // the game state goes to memory instead of savegame\tNN
    std::vector<BYTE> stream;
    try {
        SowArchive ar(true);
        SerializeGameState(ar);
        stream.swap(ar.data);
    } catch (const std::exception& e) {
        FatalError(std::string("Can't save the game.\nCause: ") + e.what());
        return false;
    }
    bool ok = PackData(stream, DataPath(slot));
    if (ok) {
        const DWORD checksum = FileByteSum(DataPath(slot));
        SowArchive ar(true);
        ar << (WORD)2 << (WORD)0x1E5 << checksum << name
           << NowText("%X") << NowText("%b %d, %Y") << NowText("%a %H:%M")
           << (DWORD)g_pixelFormat;
        ar.Write(g_saveMenu.m_thumb, sizeof g_saveMenu.m_thumb);
        if (!ar.SaveFile(InfoPath(slot))) {
            FatalError("UnableToOpenFile 'savegame_" + nn + ".info'");
            ok = false;
        }
    }
    if (!ok) {
        SowRemoveFile(InfoPath(slot));
        SowRemoveFile(DataPath(slot));
        return false;
    }
    g_Sound.PlaySpeech("data/sounds/speech/01-game-saved.wav");
    SowLog("SaveGameSlot(%d, \"%s\"): %u bytes", slot, name.c_str(), (unsigned)stream.size());
    return true;
}

bool LoadGameSlot(int slot)
{
    theApp.GetGameFrame()->EndMenuCanvas();          // map setup needs the real screen size
    if (FreeDiskKB() < 2000)
        return FatalError("Error: you need more that 2MB free space on your harddisk!");
    SlotInfo si;
    if (!ReadInfoFile(slot, &si, NULL)) {
        if (slot < 50) FatalError("UnableToOpenFile 'savegame_" + SlotName(slot) + ".info'");
        return true;                                   // sic
    }
    if (si.checksum != FileByteSum(DataPath(slot)))
        return FatalError("The savegame is corrupted");
    std::vector<BYTE> data;
    if (!UnpackData(DataPath(slot), data)) return true;   // sic (reports its errors)
    try {
        SowArchive ar(data.data(), data.size());
        SerializeGameState(ar);                        // ResetGame
    } catch (const std::exception& e) {
        FatalError(std::string("Cannot load the game.\nCause: ") + e.what());
        g_Sound.SetActive(true);
        return false;
    }
    PlayerInput_ResetChains();
    s_justLoaded = true;
    SowLog("LoadGameSlot(%d): %u bytes, land %d", slot, (unsigned)data.size(), g_lastLevel);
    return true;
}

bool CSaveLoadMenu::Init(bool load)
{
    m_load = load;
    FreeLights();
    if (!g_loadSrf) {
        int w, h;
        g_loadSrf = LoadSrfToSurface("data/pictures/load.srf", &w, &h);
        if (!g_loadSrf) { RequestQuit(); return false; }
    }
    if (!LoadTsp("sprites2/menu/loadsave_b", g_loadsaveB, 50, &g_loadsaveBData)) return false;

    m_hover = m_prevHover = m_active = -1;
    for (int i = 0; i < SLOTS; ++i) {
        m_used[i] = ReadSlotInfo(i, &m_name[i], &m_time[i], &m_date[i]);
        m_label[i] = StrFormat("%d", i);
    }
    const int cx = g_screenW / 2, cy = g_screenH / 2;
    m_back.Init(cx, cy);
    m_back.SetRectFromFrame(g_loadsaveB[0]);
    m_back.m_outside = 1;  m_back.m_pressTimer = 0;
    m_back.SetFrames(g_loadsaveB[0], NULL, NULL);
    m_action.Init(cx, cy);
    m_action.m_outside = 1;  m_action.m_pressTimer = 0;
    if (load) { m_action.SetRectFromFrame(g_loadsaveB[1]); m_action.SetFrames(g_loadsaveB[1], NULL, NULL); }
    else      { m_action.SetRectFromFrame(g_loadsaveB[3]); m_action.SetFrames(g_loadsaveB[3], g_loadsaveB[4], NULL); }

    s_collectChars = true;
    s_rowX[0] = cx - 0x12C;  s_rowX[1] = cx - 0x10E;  s_rowX[2] = cx - 0x2D;  s_rowX[3] = cx + 0x68;
    s_row0Y = cy - 0xA0;
    s_chars.clear();
    memcpy(s_prevKeys, g_keys, sizeof s_prevKeys);     // NOT original: the key that opened the screen
    return true;
}

void CSaveLoadMenu::FreeLights()
{
    for (CProjectile* p : m_lights) delete p;
    m_lights.clear();
}

// the next grid node for a light: up, right, down, left (no stepping back)
static void NextNode(int prevX, int prevY, int curX, int curY, int* outX, int* outY)
{
    int col = -1, prevCol = -1, row = -1, prevRow = -1;
    for (int i = 0; i < 4; ++i) {
        if (s_rowX[i] == curX) col = i;
        if (s_rowX[i] == prevX) prevCol = i;
    }
    for (int i = 0; i <= 10; ++i) {
        if (s_row0Y + 32 * i == curY) row = i;
        if (s_row0Y + 32 * i == prevY) prevRow = i;
    }
    *outX = curX;  *outY = curY;
    if (col < 0 || row < 0 || prevCol < 0 || prevRow < 0) return;

    int n = (col == 0 || col == 3) ? 2 : 3;
    if (row == 0 || row == 10) --n;
    if (prevX == curX && prevY == curY) ++n;
    int r = n ? RandN(n) : 0;

    struct { bool ok; int x, y; } c[4] = {
        { row > 0,  s_rowX[col],     s_row0Y + 32 * (row - 1) },   // up
        { col < 3,  s_rowX[col + (col < 3)], s_row0Y + 32 * row },  // right
        { row < 11, s_rowX[col],     s_row0Y + 32 * (row + 1) },   // down (sic: 11)
        { col > 0,  s_rowX[col - (col > 0)], s_row0Y + 32 * row },  // left
    };
    for (int i = 0; i < 4; ++i) {
        if (!c[i].ok || (c[i].x == prevX && c[i].y == prevY)) continue;
        if (r-- == 0) { *outX = c[i].x; *outY = c[i].y; return; }
    }
}

void CSaveLoadMenu::Update()
{
    const int mx = g_mouse.x, my = g_mouse.y;          // profile +0x38 / +0x3C
    const int state = GetGameState();

    m_hover = -1;
    for (int i = 0; i < SLOTS; ++i)
        if (mx > s_rowX[0] && my > s_row0Y + 32 * i + 4 && mx < s_rowX[3] && my < s_row0Y + 32 * i + 28) {
            m_hover = i;
            break;
        }
    if (m_prevHover != m_hover) {
        m_prevHover = m_hover;
        if (m_hover != -1) g_Sound.Play(SFX_MAINMENU_MOVE);   // 0x1E
    }
    m_back.Update();  m_action.Update();

    if ((m_back.HitTest(mx, my) && g_mouse.clicked) || KeyHit(DIK_ESCAPE)) {
        g_Sound.Play(SFX_INGAME_NIE);                  // 0x27
        if (state == 17 || state == 18) SetGameState(28);
        if (state == 12 || state == 13) SetGameState(7);
    }
    const bool hit = m_action.HitTest(mx, my);
    if (KeyHit(DIK_RETURN) || KeyHit(DIK_NUMPADENTER) || (g_mouse.clicked && hit)) {
        if (m_load) {
            if (m_active != -1 && m_used[m_active]) {
                g_Sound.Play(SFX_INGAME_ANO);          // 0x26
                SetGameState(LoadGameSlot(m_active) ? 7 : 28);
            }
        } else if (m_active != -1) {
            g_Sound.Play(SFX_INGAME_ANO);
            SaveGameSlot(m_name[m_active], m_active);
            SetGameState(7);
        }
    }
    if (g_mouse.clicked && m_hover != -1 && m_hover != m_active) {
        if (m_load)
            LoadPreview(m_hover);
        else {
            if (m_active != -1)                        // drop what was typed into the old row
                ReadSlotInfo(m_active, &m_name[m_active], &m_time[m_active], &m_date[m_active]);
            if (!m_used[m_hover])
                m_name[m_hover] = m_hover == 0 ? kQuickSave : "";
        }
        m_active = m_hover;
    }
    if (!m_load && m_active > 0) {                     // slot 0's name is fixed
        for (UINT c : s_chars) {
            std::string& name = m_name[m_active];
            if (c == 8 && (int)name.size() > 0) name.pop_back();
            if (c >= 0x20) {
                if (Font_TextSize(g_hFontCourier16, name.c_str()).cx < 200) name += (char)c;
            }
        }
        s_chars.clear();
    }

    // the lights: projectiles of kind 0x21 crawling along the grid
    if (m_lights.size() < 10 && RandN(10) == 5) {
        const int x = s_rowX[RandN(4)], y = s_row0Y + 32 * RandN(11);
        int nx, ny;
        NextNode(x, y, x, y, &nx, &ny);
        CProjectile* p = new CProjectile;
        p->Init(0x21, 0, x, y, nx, ny, 0);
        p->m_sparkN = RandN(2) + 2;                    // +0x268C nodes left
        p->BuildPath();
        m_lights.push_back(p);
    }
    for (int i = (int)m_lights.size() - 1; i >= 0; --i) {
        CProjectile* p = m_lights[i];
        if (p->Update()) continue;
        const int left = p->m_sparkN - 1;
        if (left < 0) { delete p; m_lights.erase(m_lights.begin() + i); continue; }
        int nx, ny;
        NextNode(p->m_sx, p->m_sy, p->m_tx, p->m_ty, &nx, &ny);
        // sic: no BuildPath - the light waits at the node until its count runs out
        p->Init(0x21, 0x50, p->m_tx, p->m_ty, nx, ny, 0);
        p->m_sparkN = left;
    }

    Draw();
    memcpy(s_prevKeys, g_keys, sizeof s_prevKeys);

    const int ns = GetGameState();
    if (ns != 12 && ns != 13 && ns != 17 && ns != 18) {   // left the screen
        if (g_loadSrf) { g_loadSrf->Release(); g_loadSrf = NULL; }
        Gfx::FreeTexture(s_bgTex);
        Gfx::FreeTexture(s_thumbTex);
        FreeTsp(g_loadsaveB, 50, &g_loadsaveBData);
        FreeLights();
        g_Map.m_dirty = 1;
        s_collectChars = false;
    }
}

void CSaveLoadMenu::Draw()
{
    const int cx = g_screenW / 2, cy = g_screenH / 2;
    TextUi_Background(s_bgTex, g_loadSrf, true);       // whole screen, aspect kept (cropped)
    g_Map.m_dirty = 0;

    if (m_active != -1)                                // row highlight, half additive
        DrawSpriteHalfAdd(cx - 0x12B, cy - 0x9C + 32 * m_active, g_loadsaveB[5], Gfx::Screen, 0);
    if (!m_load)
        DrawSprite(cx, cy, false, g_loadsaveB[2], Gfx::Screen, 0);   // the save page

    // names, a shadow under the active / hovered one, typing caret
    const bool caret = !m_load && m_active > 0 && g_tickPhase % 30 < 15;
    for (int i = 0; i < SLOTS; ++i) {
        const std::string name = caret && i == m_active ? m_name[i] + "|" : m_name[i];
        const int y = cy - 0x9A + 32 * i;
        if (m_active == i || m_hover == i)
            Gfx::TextAt(cx - 0x105, y + 1, name.c_str(), g_hFontCourier16, Gfx::Rgba(0, 0, 0));
        Gfx::TextAt(cx - 0x106, y, name.c_str(), g_hFontCourier16, m_hover == i ? Gfx::White : Gfx::Rgba(0, 255, 0));
    }
    for (int i = 0; i < SLOTS; ++i) {                  // slot label and date, additive sprite font
        const int y = cy - 0x8F + 32 * i;
        const int font = m_hover == i ? FONT_02_LIGHT : FONT_02_DARK;
        const int sp = m_hover == i ? -4 : -2;
        DrawSpriteText(cx - 0x123, y, m_label[i].c_str(), sp, Gfx::Screen, 0, font, 0, 0, 0, 1);
        DrawSpriteText(cx - 0x24,  y, m_date[i].c_str(),  sp, Gfx::Screen, 0, font, 0, 0, 0, 1);
    }

    m_action.m_disabled = (m_active == -1);
    if (m_back.IsActive()) m_back.Draw(Gfx::Screen, 0);
    if (!m_load || m_action.IsActive()) m_action.Draw(Gfx::Screen, 0);

    if (!m_load || (m_active != -1 && m_used[m_active])) {   // thumbnail, rebuilt when it changes
        if (!Gfx::IsValid(s_thumbTex) || s_thumbShown.size() != THUMB_W * THUMB_H ||
            memcmp(s_thumbShown.data(), m_thumb, sizeof m_thumb)) {
            s_thumbShown.assign(m_thumb, m_thumb + THUMB_W * THUMB_H);
            Gfx::FreeTexture(s_thumbTex);
            s_thumbTex = Gfx::CreateTexture565(m_thumb, THUMB_W, THUMB_H, THUMB_W * 2);
        }
        const int x0 = cx + 0x82, y0 = cy + 0x12;
        Gfx::Draw(s_thumbTex, TextUi_Rect(x0, y0, THUMB_W, THUMB_H), nullptr, Gfx::White, Gfx::BLEND_OPAQUE);
    }
    for (CProjectile* p : m_lights) p->Draw(Gfx::Screen, 0);
}

// ===========================================================================
// CaptureThumbnail: every 4th pixel of every 4th row
// ===========================================================================
void CSaveLoadMenu::CaptureThumbnail()
{
    // the last GPU frame, else the back buffer
    std::vector<WORD> scene;
    int w = 0, h = 0, pitch = 0;
    const WORD* bits = NULL;
    SurfaceDesc sd = {};
    if (Gfx::Ready() && Gfx::ReadScene(scene, w, h)) {
        bits = scene.data();
        pitch = w;
    } else if (g_pBackBuffer && g_pBackBuffer->Lock(&sd)) {
        bits = (const WORD*)sd.lpSurface;
        pitch = sd.lPitch / 2;
        w = g_screenW; h = g_screenH;
    } else
        return;
    for (int r = 0; r < THUMB_H; ++r)
        for (int c = 0; c < THUMB_W; ++c)
            m_thumb[r * THUMB_W + c] = (4 * r < h && 4 * c < w) ? bits[4 * r * pitch + 4 * c] : 0;
    if (scene.empty()) g_pBackBuffer->Unlock();
}

// ===========================================================================
// LoadPreview(slot): the thumbnail of a slot, in this screen's pixel format
// ===========================================================================
bool CSaveLoadMenu::LoadPreview(int slot)
{
    static WORD file[THUMB_W * THUMB_H];
    SlotInfo si;
    if (!ReadInfoFile(slot, &si, file)) return false;
    for (int i = 0; i < THUMB_W * THUMB_H; ++i) {
        WORD p = file[i];
        if ((int)si.fmt != g_pixelFormat) {
            if (g_pixelFormat == 2) p = (WORD)(((p & 0xFFE0) << 1) | (p & 0x1F));   // 555 -> 565
            else                    p = (WORD)(((p >> 1) & 0x7FE0) | (p & 0x1F));   // 565 -> 555
        }
        file[i] = p;
    }
    if (si.ver == 1) {                                 // column-major in version 1 files
        for (int r = 0; r < THUMB_H; ++r)
            for (int c = 0; c < THUMB_W; ++c)
                m_thumb[r * THUMB_W + c] = file[c * THUMB_H + r];
    } else
        memcpy(m_thumb, file, sizeof m_thumb);
    g_Sound.Play(SFX_LOADSAVE_PIC);                    // 0x28
    return true;
}

// ===========================================================================
// (states 12 / 17, load) and (states 13 / 18, save)
// ===========================================================================
void SaveLoad_StateHandler(bool load)
{
    if (g_49FBAC) {
        g_49FBAC = false;
        if (!g_saveMenu.Init(load)) { SetGameState(28); return; }
    }
    const int sx = g_scrollX, sy = g_scrollY;
    g_scrollX = g_scrollY = 0;
    s_justLoaded = false;
    g_saveMenu.Update();
    if (!s_justLoaded) { g_scrollX = sx;  g_scrollY = sy; }   // a load set its own view
}

void SaveLoadChar(UINT ch)                             // WM_CHAR while
{
    if (s_collectChars) s_chars.push_back(ch & 0xFF);
}
