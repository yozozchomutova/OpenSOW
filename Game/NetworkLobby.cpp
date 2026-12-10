// NetworkLobby.cpp - see NetworkLobby.h. Replaces the original DirectPlay network screen.
// Layout is designed for 1080p and scaled with the screen height.
#include "NetworkLobby.h"
#include "Net.h"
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

static const char kBackground[] = "Pictures\\Stock\\NetworkBackground.jpg";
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

static int S(int v) { return v * g_screenH / 1080; }

// ---- settings (OpenSOWData\Config\SOWApp.ini) ----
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
    HFONT font = TextUi_Font(fontH);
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
        Label(row.left + S(10), row.top, w - S(80), rowH - S(4), name.c_str(),
              m.bot ? kDim : kWhite, 24, DT_LEFT | DT_END_ELLIPSIS);

        if (host && !me) {                  // kick / remove bot
            const int k = rowH - S(10);
            if (Button(TextUi_Rect(row.right - k - S(3), row.top + S(3), k, k), "X", true, 22))
                Net::Kick(m.id);
        }
        ry += rowH;
    }
}

// Splits a chat line into lines that fit the width
static void WrapLine(const std::string& text, HFONT font, int width, std::vector<std::string>& out)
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
    HFONT font = TextUi_Font(fontH);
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

static void PickLevel()
{
    static const char kFilter[] = "OpenSOW level (*.sowlvl)\0*.sowlvl\0All files\0*.*\0";
    std::string path;
    if (!LevelEditor_PickFile(false, kFilter, "sowlvl", path)) return;
    const size_t sl = path.find_last_of("\\/");
    Net::SetLevel(sl == std::string::npos ? path : path.substr(sl + 1));   // name only, no sync yet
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
    Label(x + S(12), barY, w - S(480), barH, level.c_str(), kWhite, 24, DT_LEFT | DT_END_ELLIPSIS);
    if (Button(TextUi_Rect(x + w - S(460), barY + S(4), S(220), barH - S(8)), "SELECT LEVEL", host, 20)) PickLevel();
    if (Button(TextUi_Rect(x + w - S(230), barY + S(4), S(224), barH - S(8)), "SWITCH TEAM", true, 20)) Net::SwitchTeam();

    // chat
    const int chatY = barY + barH + gap, btnH = S(56);
    ChatBox(x, chatY, w, y + h - btnH - gap - chatY);

    // bottom buttons
    const int bw = S(260);
    if (Button(TextUi_Rect(x, y + h - btnH, bw, btnH), "LEAVE")) {
        Net::Disconnect();
        s_status = "Left the lobby";
    }
    Button(TextUi_Rect(x + w - bw, y + h - btnH, bw, btnH), "START", host);   // not implemented yet
}

// ---- state ----
static void Release()
{
    Net::Disconnect();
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

    Net::Poll();
    const Page page = Net::GetState() == Net::LOBBY ? PAGE_LOBBY : PAGE_CONNECT;
    if (page != s_page) {
        s_page = page;
        if (page == PAGE_LOBBY) { s_focus = F_CHAT; s_fields[F_CHAT].text.clear(); }
        else { s_focus = F_IP; if (!Net::LastError().empty()) s_status = Net::LastError(); }
    }
    if (page == PAGE_CONNECT && Net::GetState() == Net::OFFLINE && !Net::LastError().empty())
        s_status = Net::LastError();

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
