// NetworkLobby.cpp - see NetworkLobby.h. Replaces the original DirectPlay network screen.
// Layout is designed for 1080p and scaled with the screen height.
#include "NetworkLobby.h"
#include "Net.h"
#include "NetGame.h"
#include "SowGlobals.h"
#include "OpenSOWApp.h"
#include "GameFrame.h"
#include "CoreInit.h"
#include "JpegLoader.h"
#include "OpenData.h"
#include "TextUi.h"
#include "Sound.h"
#include "LevelEditor.h"
#include "Ini.h"
#include "Briefing.h"
#include "SowLevel.h"

static const char kBackground[] = "Pictures/NetworkBackground.jpg";
static const char kIniSection[] = "Multiplayer";

static const COLORREF kWhite = RGB(255, 255, 255);
static const COLORREF kDim   = RGB(150, 160, 150);
static const COLORREF kHot   = RGB(160, 255, 160);
static const COLORREF kTeamColor[2] = { RGB(90, 150, 255), RGB(90, 220, 90) };
static const char* const kTeamName[2] = { "BLUE TEAM", "GREEN TEAM" };

enum Page { PAGE_CONNECT, PAGE_LOBBY };
enum FieldId { F_NAME, F_IP, F_PORT, F_CHAT, F_COUNT };

struct Field { std::string text; size_t maxLen; bool digits; };

static SowSurface*   s_bg;
static Gfx::Texture* s_bgTex;
static Page          s_page;
static Field         s_fields[F_COUNT] = {
    { "", NetProto::MAX_NAME, false }, { "", 64, false }, { "", 5, true }, { "", NetProto::MAX_CHAT, false },
};
static int           s_focus = F_IP;
static std::string   s_status;              // connect page message
static std::string   s_server;              // "ip:port" shown in the lobby

// lobby level: local file of the current level revision + its preview
static std::string   s_localPath;
static uint32_t      s_localRev;
static bool          s_haveLocal;
static bool          s_pickPending;         // host picked a file, waiting for the new revision
static uint32_t      s_seenRev;
static bool          s_seenValid;
static int           s_syncPhase;           // 1 = upload sent, 2 = server got it, waiting for synced
static std::string   s_note;                // local level message (save / start errors)
static std::vector<DWORD> s_prevPx;
static int           s_prevW, s_prevH;
static Gfx::Texture* s_prevTex;

static int S(int v) { return v * g_screenH / 1080; }

// ---- settings (playerSettings.cfg) ----
static std::string IniGet(const char* key, const char* def)
{
    return IniGetString(SowIniPath(), kIniSection, key, def);
}

static void LoadSettings()
{
    const char* user = SDL_getenv("USERNAME");          // Windows
    if (!user || !*user) user = SDL_getenv("USER");     // Linux / macOS
    s_fields[F_NAME].text = IniGet("Name", user && *user ? user : "Player");
    s_fields[F_IP].text = IniGet("Address", "127.0.0.1");
    s_fields[F_PORT].text = IniGet("Port", std::to_string(NetProto::DEFAULT_PORT).c_str());
}

static void SaveSettings()
{
    const std::string ini = SowIniPath();
    IniSetString(ini, kIniSection, "Name", s_fields[F_NAME].text.c_str());
    IniSetString(ini, kIniSection, "Address", s_fields[F_IP].text.c_str());
    IniSetString(ini, kIniSection, "Port", s_fields[F_PORT].text.c_str());
}

// ---- widgets ----
static bool Button(const RECT& r, const char* text, bool enabled = true, int fontH = 24)
{
    const bool hover = enabled && TextUi_Hit(r, g_mouse.x, g_mouse.y);
    TextUi_Box(r, hover ? RGB(40, 70, 40) : RGB(12, 24, 12),
               !enabled ? RGB(60, 60, 60) : hover ? kHot : RGB(90, 140, 90));
    Gfx::Text(text, r, S(fontH), !enabled ? RGB(100, 100, 100) : hover ? kWhite : RGB(200, 220, 200), DT_CENTER);
    if (hover && g_mouse.clicked) {
        g_Sound.Play(SFX_MAINMENU_OK);
        return true;
    }
    return false;
}

static void Panel(const RECT& r) { Gfx::Fill(r, Gfx::Rgba(0, 0, 0, 170)); }

// Text box; click focuses it. Shows the end of the text when it is too long.
static void TextField(int f, const RECT& r)
{
    if (g_mouse.clicked && TextUi_Hit(r, g_mouse.x, g_mouse.y)) s_focus = f;
    const bool focus = s_focus == f;
    TextUi_Box(r, RGB(0, 0, 0), focus ? kHot : RGB(90, 90, 90));

    const int fontH = S(24);
    RECT tr = r;
    tr.left += S(8); tr.right -= S(8);
    std::string t = s_fields[f].text;
    SowFont* font = TextUi_Font(fontH);
    while (!t.empty() && Gfx::TextSize((t + "_").c_str(), font).cx > tr.right - tr.left) t.erase(0, 1);
    if (focus && (SDL_GetTicks() / 500) % 2) t += "_";
    Gfx::Text(t.c_str(), tr, fontH, kWhite, DT_LEFT);
}

static void Label(int x, int y, int w, int h, const char* text, COLORREF c, int fontH, UINT align = DT_LEFT)
{
    Gfx::Text(text, TextUi_Rect(x, y, w, h), S(fontH), c, align);
}

// ---- connect page ----
static void StartConnect()
{
    SaveSettings();
    const std::string ip = s_fields[F_IP].text;
    const int port = atoi(s_fields[F_PORT].text.c_str());
    std::string err;
    if (Net::Connect(ip, port, s_fields[F_NAME].text, err)) {
        s_status = "Connecting to " + ip + "...";
        s_server = ip + ":" + std::to_string(port);
    } else
        s_status = err;
}

static void ConnectPage()
{
    const int w = S(560), h = S(520);
    const int x = g_screenW / 2 - w / 2, y = g_screenH / 2 - h / 2;
    const int pad = S(40), fw = w - 2 * pad, fh = S(40);
    const bool busy = Net::GetState() == Net::CONNECTING;

    Panel(TextUi_Rect(x, y, w, h));
    Label(x, y + S(20), w, S(50), "MULTIPLAYER", kHot, 40, DT_CENTER);

    static const struct { int field; const char* label; } kRows[] = {
        { F_NAME, "Player name" }, { F_IP, "Server address" }, { F_PORT, "Port" },
    };
    int ry = y + S(90);
    for (const auto& row : kRows) {
        Label(x + pad, ry, fw, S(28), row.label, kDim, 22);
        TextField(row.field, TextUi_Rect(x + pad, ry + S(30), fw, fh));
        ry += S(90);
    }

    const int bw = (fw - S(20)) / 2, by = ry + S(10);
    if (Button(TextUi_Rect(x + pad, by, bw, S(48)), busy ? "CONNECTING..." : "CONNECT", !busy)) StartConnect();
    if (Button(TextUi_Rect(x + pad + bw + S(20), by, bw, S(48)), busy ? "CANCEL" : "BACK")) {
        if (busy) { Net::Disconnect(); s_status = "Cancelled"; }
        else SetGameState(28);
    }
    Label(x + pad, by + S(60), fw, S(30), s_status.c_str(), RGB(255, 220, 0), 20, DT_CENTER | DT_END_ELLIPSIS);
}

// ---- level preview / sync ----
static void ClearPreview()
{
    s_prevPx.clear();
    s_prevW = s_prevH = 0;
    Gfx::FreeTexture(s_prevTex);
}

// Terrain picture ("srfImage" block) of a .sowlvl, scaled down to fit 640 px
static void LoadPreview(const std::vector<uint8_t>& file)
{
    ClearPreview();
    BinJson j;
    if (file.empty() || !j.Deserialize(file.data(), file.size())) return;
    const BinJson* srf = FindLevelBlock(j, "srfImage");
    if (!srf || !srf->IsBinary() || srf->AsBinary().empty()) return;
    std::vector<DWORD> px;
    int w = 0, h = 0;
    const std::vector<uint8_t>& jpg = srf->AsBinary();
    if (!DecodeJpegBgra(jpg.data(), (int)jpg.size(), px, w, h) || w <= 0 || h <= 0) return;
    const int step = max(1, (max(w, h) + 639) / 640);
    s_prevW = max(1, w / step);
    s_prevH = max(1, h / step);
    s_prevPx.resize((size_t)s_prevW * s_prevH);
    for (int y = 0; y < s_prevH; ++y)
        for (int x = 0; x < s_prevW; ++x)
            s_prevPx[(size_t)y * s_prevW + x] = px[(size_t)(y * step) * w + x * step];
}

// Downloads go to OpenSOWData/Multiplayer/<level name>
static std::string DownloadPath(const std::string& level)
{
    std::string name;
    for (char c : level)
        name += (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' || c == ' ') ? c : '_';
    while (!name.empty() && name[0] == '.') name.erase(0, 1);
    if (name.empty()) name = "level";
    if (name.size() < 7 || _stricmp(name.c_str() + name.size() - 7, ".sowlvl") != 0) name += ".sowlvl";
    return OpenDataDir() + "Multiplayer/" + name;
}

static void ResetLevelState()
{
    s_haveLocal = s_pickPending = s_seenValid = false;
    s_syncPhase = 0;
    s_note.clear();
    ClearPreview();
}

// Per frame: level changes, finished downloads, sync progress, game start
static void UpdateLevel()
{
    const uint32_t rev = Net::LevelRev();
    if (!s_seenValid || rev != s_seenRev) {        // host changed the level
        s_seenRev = rev;
        s_seenValid = true;
        s_syncPhase = 0;
        s_note.clear();
        if (s_pickPending && Net::IAmHost()) {     // our own pick: file + preview already here
            s_localRev = rev;
            s_haveLocal = true;
        } else {
            s_haveLocal = false;
            ClearPreview();
        }
        s_pickPending = false;
    }

    std::vector<uint8_t> file;
    uint32_t dlRev = 0;
    if (Net::PopDownloadedLevel(file, dlRev)) {
        const std::string path = DownloadPath(Net::Level());
        SowMakeDirs(OpenDataDir() + "Multiplayer");
        if (WriteFileBytes(path, file.data(), file.size())) {
            s_localPath = path;
            s_localRev = dlRev;
            s_haveLocal = true;
            LoadPreview(file);
            Net::ConfirmLevel(dlRev);
        } else
            s_note = "Cannot save " + path;
    }

    if (s_syncPhase == 1 && !Net::LevelSynced()) s_syncPhase = 2;
    if (s_syncPhase == 2 && Net::LevelSynced()) s_syncPhase = 0;

    uint32_t startRev = 0;
    if (Net::PopStart(startRev)) {
        if (s_haveLocal && startRev == s_localRev && FileExists(s_localPath)) {
            g_customLevelPath = s_localPath;
            g_curLand = 0;                          // land 0 + path = custom level
            NetGame_Begin();
            g_Sound.StopMusic();
            SetGameState(11);
            ResetFrameEvent();
        } else
            s_note = "Cannot start: the level is not downloaded";
    }
}

static void PickLevel()
{
    static const char kFilter[] = "OpenSOW level (*.sowlvl)\0*.sowlvl\0All files\0*.*\0";
    std::string path;
    if (!LevelEditor_PickFile(false, kFilter, "sowlvl", path)) return;
    std::vector<BYTE> file;
    if (!ReadFileBytes(path, file)) { s_note = "Cannot read " + path; return; }
    s_localPath = path;
    s_pickPending = true;
    LoadPreview(file);
    const size_t sl = path.find_last_of("\\/");
    Net::SetLevel(sl == std::string::npos ? path : path.substr(sl + 1));
}

static void SyncLevel()
{
    std::vector<BYTE> file;
    if (!ReadFileBytes(s_localPath, file)) { s_note = "Cannot read " + s_localPath; return; }
    if (file.size() > NetProto::MAX_LEVEL) { s_note = "Level file is too big to sync"; return; }
    s_note.clear();
    Net::UploadLevel(file);
    s_syncPhase = 1;
}

static void PreviewBox(int x, int y, int w, int h)
{
    Panel(TextUi_Rect(x, y, w, h));
    const int titleH = S(40), infoH = S(40), pad = S(10);
    Label(x + S(12), y, w - S(24), titleH, "LEVEL PREVIEW", kHot, 24, DT_LEFT);

    const RECT area = TextUi_Rect(x + pad, y + titleH, w - 2 * pad, h - titleH - infoH);
    Gfx::Fill(area, Gfx::Rgba(0, 0, 0, 200));
    if (!s_prevPx.empty() && !Gfx::IsValid(s_prevTex)) {
        Gfx::FreeTexture(s_prevTex);
        s_prevTex = Gfx::CreateTextureBGRA(s_prevPx.data(), s_prevW, s_prevH);
    }
    if (s_haveLocal && Gfx::IsValid(s_prevTex)) {   // fit, keep the aspect ratio
        const int aw = area.right - area.left, ah = area.bottom - area.top;
        int dw = aw, dh = aw * s_prevH / s_prevW;
        if (dh > ah) { dh = ah; dw = ah * s_prevW / s_prevH; }
        const int dx = area.left + (aw - dw) / 2, dy = area.top + (ah - dh) / 2;
        Gfx::DrawImage(s_prevTex, TextUi_Rect(dx, dy, dw, dh), false);
    } else
        Gfx::Text(s_haveLocal ? "no preview" : "?", area, s_haveLocal ? S(24) : S(120), kDim, DT_CENTER);

    // status line
    const bool host = Net::IAmHost();
    const float dl = Net::DownloadProgress();
    std::string info;
    COLORREF c = RGB(255, 220, 0);
    if (!s_note.empty()) info = s_note;
    else if (Net::Level().empty()) info = host ? "Select a level" : "Waiting for the host to select a level";
    else if (dl >= 0.f) info = "Downloading " + std::to_string((int)(dl * 100.f)) + "%";
    else if (s_syncPhase) info = "Syncing...";
    else if (!Net::LevelSynced()) info = host ? "Level changed - press SYNC" : "Level changed - waiting for host sync";
    else if (!s_haveLocal) info = host ? "Level not on this computer" : "Downloading...";
    else { info = Net::Level(); c = kWhite; }
    Label(x + S(12), y + h - infoH, w - S(24), infoH, info.c_str(), c, 22, DT_CENTER | DT_END_ELLIPSIS);
}

// ---- lobby page ----
static void TeamList(int team, int x, int y, int w)
{
    const int headH = S(44), rowH = S(40);
    const bool host = Net::IAmHost();
    const int count = (int)std::count_if(Net::Members().begin(), Net::Members().end(),
                                         [&](const NetProto::Member& m) { return m.team == team; });

    Panel(TextUi_Rect(x, y, w, headH + NetProto::MAX_PER_TEAM * rowH + S(8)));
    Label(x + S(12), y, w, headH, kTeamName[team], kTeamColor[team], 28);
    const int bw = S(130);
    if (Button(TextUi_Rect(x + w - bw - S(6), y + S(6), bw, headH - S(12)), "+ ADD BOT",
               host && count < NetProto::MAX_PER_TEAM, 20))
        Net::AddBot(team);

    int ry = y + headH;
    for (const NetProto::Member& m : Net::Members()) {
        if (m.team != team) continue;
        const RECT row = TextUi_Rect(x + S(6), ry, w - S(12), rowH - S(4));
        const bool me = m.id == Net::MyId();
        Gfx::Fill(row, me ? Gfx::Rgba(60, 90, 60, 160) : Gfx::Rgba(30, 30, 30, 160));

        std::string name = m.name;
        if (m.bot) name = "[AI] " + name;
        if (m.host) name += "  (host)";
        if (me) name += "  (you)";
        const int k = rowH - S(10), tagW = S(110);
        Label(row.left + S(10), row.top, w - S(100) - tagW, rowH - S(4), name.c_str(),
              m.bot ? kDim : kWhite, 24, DT_LEFT | DT_END_ELLIPSIS);

        if (!m.bot) {                       // level status
            const char* tag = m.status == NetProto::LV_READY ? "READY"
                            : m.status == NetProto::LV_HAVE ? (m.host ? "SYNCED" : "HAS MAP") : "NO MAP";
            const COLORREF tc = m.status == NetProto::LV_READY ? kHot
                              : m.status == NetProto::LV_HAVE ? kWhite : kDim;
            Label(row.right - k - S(12) - tagW, row.top, tagW, rowH - S(4), tag, tc, 20, DT_RIGHT);
        }

        if (host && !me) {                  // kick / remove bot
            if (Button(TextUi_Rect(row.right - k - S(3), row.top + S(3), k, k), "X", true, 22))
                Net::Kick(m.id);
        }
        ry += rowH;
    }
}

// Splits a chat line into lines that fit the width
static void WrapLine(const std::string& text, SowFont* font, int width, std::vector<std::string>& out)
{
    std::string line;
    size_t i = 0;
    while (i < text.size()) {
        size_t sp = text.find(' ', i);
        if (sp == std::string::npos) sp = text.size();
        std::string word = text.substr(i, sp - i);
        std::string tryLine = line.empty() ? word : line + " " + word;
        if (!line.empty() && Gfx::TextSize(tryLine.c_str(), font).cx > width) {
            out.push_back(line);
            line = word;
        } else
            line = tryLine;
        i = sp + 1;
    }
    out.push_back(line);
}

static void ChatBox(int x, int y, int w, int h)
{
    const int inputH = S(40), lineH = S(28), fontH = S(22);
    Panel(TextUi_Rect(x, y, w, h));

    // newest lines at the bottom
    struct Vis { std::string text; bool system; };
    std::vector<Vis> lines;
    SowFont* font = TextUi_Font(fontH);
    const int maxLines = (h - inputH - S(20)) / lineH;
    const auto& chat = Net::Chat();
    for (int i = (int)chat.size() - 1; i >= 0 && (int)lines.size() < maxLines; --i) {
        std::vector<std::string> wrapped;
        WrapLine(chat[i].text, font, w - S(24), wrapped);
        for (int k = (int)wrapped.size() - 1; k >= 0; --k)
            lines.insert(lines.begin(), Vis{ wrapped[k], chat[i].system });
    }
    while ((int)lines.size() > maxLines) lines.erase(lines.begin());

    int ly = y + h - inputH - S(10) - (int)lines.size() * lineH;
    for (const Vis& l : lines) {
        Gfx::Text(l.text.c_str(), TextUi_Rect(x + S(12), ly, w - S(24), lineH), fontH,
                  l.system ? RGB(255, 220, 0) : kWhite, DT_LEFT);
        ly += lineH;
    }
    TextField(F_CHAT, TextUi_Rect(x + S(6), y + h - inputH - S(6), w - S(12), inputH));
}

static void LobbyPage()
{
    const int w = S(1300), h = S(900);
    const int x = g_screenW / 2 - w / 2, y = g_screenH / 2 - h / 2;
    const int gap = S(20), colW = (w - gap) / 2;
    const bool host = Net::IAmHost();

    Label(x, y, w, S(50), ("LOBBY  -  " + s_server).c_str(), kHot, 36, DT_LEFT);

    const int listY = y + S(60);
    TeamList(NetProto::TEAM_BLUE, x, listY, colW);
    TeamList(NetProto::TEAM_GREEN, x + colW + gap, listY, colW);

    // level + own team
    const int barY = listY + S(44) + NetProto::MAX_PER_TEAM * S(40) + S(8) + gap;
    const int barH = S(48);
    Panel(TextUi_Rect(x, barY, w, barH));
    const std::string level = "Level: " + (Net::Level().empty() ? std::string("(not selected)") : Net::Level());
    Label(x + S(12), barY, w - S(710), barH, level.c_str(), kWhite, 24, DT_LEFT | DT_END_ELLIPSIS);
    const bool canSync = host && s_haveLocal && s_localRev == Net::LevelRev() && !s_syncPhase && !Net::Level().empty();
    const char* syncText = s_syncPhase ? "SYNCING..." : Net::LevelSynced() ? "RE-SYNC" : "SYNC";
    if (Button(TextUi_Rect(x + w - S(690), barY + S(4), S(220), barH - S(8)), syncText, canSync, 20)) SyncLevel();
    if (Button(TextUi_Rect(x + w - S(460), barY + S(4), S(220), barH - S(8)), "SELECT LEVEL", host, 20)) PickLevel();
    if (Button(TextUi_Rect(x + w - S(230), barY + S(4), S(224), barH - S(8)), "SWITCH TEAM", true, 20)) Net::SwitchTeam();

    // chat + level preview
    const int chatY = barY + barH + gap, btnH = S(56), previewW = S(520);
    const int chatH = y + h - btnH - gap - chatY;
    ChatBox(x, chatY, w - previewW - gap, chatH);
    PreviewBox(x + w - previewW, chatY, previewW, chatH);

    // bottom buttons
    const int bw = S(260);
    if (Button(TextUi_Rect(x, y + h - btnH, bw, btnH), "LEAVE")) {
        Net::Disconnect();
        s_status = "Left the lobby";
    }
    const RECT goBtn = TextUi_Rect(x + w - bw, y + h - btnH, bw, btnH);
    if (host) {
        if (Button(goBtn, "START", Net::CanStart())) Net::StartGame();
    } else {
        const bool ready = Net::MyStatus() == NetProto::LV_READY;
        if (Button(goBtn, ready ? "NOT READY" : "READY", Net::MyStatus() != NetProto::LV_NONE)) Net::SetReady(!ready);
    }
}

// ---- state ----
static void Release()
{
    if (!Net::InGame()) Net::Disconnect();      // stays connected for the game
    ResetLevelState();
    if (s_bg) { s_bg->Release(); s_bg = NULL; }
    Gfx::FreeTexture(s_bgTex);
}

void NetworkLobby_StateHandler()
{
    if (g_49FBAC) {
        g_49FBAC = false;
        if (!theApp.GetGameFrame()->UpdateRenderSize()) return;
        const std::string bg = ResolveDataPath(kBackground);
        int w = 0, h = 0;
        if (!s_bg && FileExists(bg)) s_bg = LoadJpegToSurface(bg, &w, &h);
        LoadSettings();
        s_status.clear();
        s_focus = F_IP;
        SetFrameEvent();
    }

    const Page page = Net::GetState() == Net::LOBBY ? PAGE_LOBBY : PAGE_CONNECT;
    if (page != s_page) {
        s_page = page;
        if (page == PAGE_LOBBY) { s_focus = F_CHAT; s_fields[F_CHAT].text.clear(); }
        else { s_focus = F_IP; if (!Net::LastError().empty()) s_status = Net::LastError(); }
    }
    if (page == PAGE_CONNECT && Net::GetState() == Net::OFFLINE && !Net::LastError().empty())
        s_status = Net::LastError();

    if (page == PAGE_LOBBY) UpdateLevel();
    else if (s_seenValid) ResetLevelState();

    TextUi_Background(s_bgTex, s_bg, true, page == PAGE_LOBBY ? 0.5f : 1.f);
    if (page == PAGE_LOBBY) LobbyPage();
    else ConnectPage();

    if (GetGameState() != 21) Release();
}

void NetworkLobby_Char(UINT ch)
{
    const bool lobby = s_page == PAGE_LOBBY;
    switch (ch) {
    case 27:                                // ESC: back to the main menu (connect page only)
        if (!lobby) SetGameState(28);
        return;
    case 9:                                 // Tab: next field
        if (!lobby) s_focus = s_focus == F_NAME ? F_IP : s_focus == F_IP ? F_PORT : F_NAME;
        return;
    case 13:                                // Enter
        if (lobby) {
            Net::SendChat(s_fields[F_CHAT].text);
            s_fields[F_CHAT].text.clear();
        } else if (Net::GetState() == Net::OFFLINE)
            StartConnect();
        return;
    }
    if (s_focus < 0 || s_focus >= F_COUNT || (lobby != (s_focus == F_CHAT))) return;
    Field& f = s_fields[s_focus];
    if (ch == 8) {                          // Backspace
        if (!f.text.empty()) f.text.pop_back();
        return;
    }
    if (ch < 32 || ch > 255 || f.text.size() >= f.maxLen) return;
    if (f.digits && !isdigit((int)ch)) return;
    f.text += (char)ch;
}
