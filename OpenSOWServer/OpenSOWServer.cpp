// OpenSOWServer - dedicated server (console): the lobby, then it runs the game and sends
// the game state to the players. Usage: OpenSOWServer.exe [port]
// Needs the OpenSOWData folder (built by the game). The first connected player is the host;
// when the host leaves, the next player in join order takes over.
// Console commands: type help (kCommands, kCheats).
#include <enet/enet.h>
#include "../Game/NetProtocol.h"
#include "../Game/ServerGame.h"
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>
#include <algorithm>
#include <cstring>
#include <cctype>
#include <mutex>
#include <thread>
#ifndef _WIN32
#include <cerrno>
#include <unistd.h>
#endif

#ifdef _WIN32
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")
#endif

using namespace NetProto;

struct Slot : Member {
    ENetPeer* peer = nullptr;               // null for bots
    bool      wantState = false;            // asked for a full game state
    uint32_t  stateTick = 0;                // next one not before this tick
    int32_t   cursorX = -1, cursorY = -1;   // world pixels, -1 = not known yet
};

static ENetHost*         s_enet;
static std::vector<Slot> s_slots;           // join order
static std::string       s_level;
static uint32_t          s_levelRev;        // bumped on every level change
static std::vector<uint8_t> s_levelData;    // synced level file (empty = not synced)
static std::vector<uint8_t> s_upload;       // host upload in progress
static uint32_t          s_uploaded;
static uint32_t          s_nextId = 1;
static int               s_nextBot = 1;
static bool              s_inGame;          // started; ends when everybody left
static uint32_t          s_tick;            // game ticks since the start

static void UpdateServerAi();
static volatile bool     s_quit;

static void Log(const char* fmt, const std::string& a = "", const std::string& b = "")
{
    char t[16];
    time_t now = time(nullptr);
    struct tm lt;
#ifdef _WIN32
    localtime_s(&lt, &now);
#else
    localtime_r(&now, &lt);
#endif
    strftime(t, sizeof t, "%H:%M:%S", &lt);
    printf("[%s] ", t);
    printf(fmt, a.c_str(), b.c_str());
    printf("\n");
}

// ---- lookups ----
static Slot* FindById(uint32_t id)
{
    for (Slot& s : s_slots) if (s.id == id) return &s;
    return nullptr;
}

static Slot* FindByPeer(ENetPeer* p)
{
    for (Slot& s : s_slots) if (s.peer == p) return &s;
    return nullptr;
}

static Slot* Host()
{
    for (Slot& s : s_slots) if (!s.bot) return &s;
    return nullptr;
}

static int TeamCount(int team)
{
    return (int)std::count_if(s_slots.begin(), s_slots.end(), [&](const Slot& s) { return s.team == team; });
}

static bool Synced() { return !s_levelData.empty(); }

// Host has the synced level and every other player is ready
static bool CanStart()
{
    const Slot* host = Host();
    if (!Synced() || !host || host->status == LV_NONE) return false;
    for (const Slot& s : s_slots)
        if (!s.bot && &s != host && s.status != LV_READY) return false;
    return true;
}

static bool NameTaken(const std::string& n)
{
    for (const Slot& s : s_slots) if (s.name == n) return true;
    return false;
}

// ---- sending ----
static void Send(ENetPeer* p, const Writer& w, int channel = CH_RELIABLE)
{
    const enet_uint32 flags = channel == CH_RELIABLE ? ENET_PACKET_FLAG_RELIABLE : 0;
    enet_peer_send(p, (enet_uint8)channel, enet_packet_create(w.buf.data(), w.buf.size(), flags));
}

static void Broadcast(const Writer& w, int channel = CH_RELIABLE, const Slot* except = nullptr)
{
    for (const Slot& s : s_slots)
        if (s.peer && &s != except) Send(s.peer, w, channel);
}

static void BroadcastLobby()
{
    const Slot* host = Host();
    Writer w(S_LOBBY);
    w.Str(s_level).U32(s_levelRev).U8(Synced()).U8((uint8_t)s_slots.size());
    for (const Slot& s : s_slots)
        w.U32(s.id).U8(s.team).U8(s.bot).U8(&s == host).U8(s.status).Str(s.name);
    Broadcast(w);
}

static void SystemChat(const std::string& text)
{
    Log("* %s", text);
    Broadcast(Writer(S_CHAT).U8(1).Str(text).U8(0xFF));
}

// Sends the synced level file in chunks
static void SendLevel(ENetPeer* p)
{
    if (!Synced()) return;
    const uint32_t size = (uint32_t)s_levelData.size();
    Send(p, Writer(S_LEVEL_BEGIN).U32(s_levelRev).U32(size));
    for (uint32_t off = 0; off < size; off += LEVEL_CHUNK) {
        const uint32_t n = (std::min)(LEVEL_CHUNK, size - off);
        Send(p, Writer(S_LEVEL_CHUNK).U32(s_levelRev).U32(off).Raw(&s_levelData[off], n));
    }
}

// New level (or a new upload of it): everybody has to download and confirm again
static void ResetLevelState()
{
    s_levelData.clear();
    s_upload.clear();
    s_uploaded = 0;
    for (Slot& s : s_slots) s.status = s.bot ? LV_READY : LV_NONE;
}

static void Reject(ENetPeer* p, const std::string& reason)
{
    Send(p, Writer(S_REJECT).Str(reason));
    enet_peer_disconnect_later(p, 0);
}

// Removes a slot; announces a new host when it changes
static void RemoveSlot(uint32_t id, const char* how)
{
    const Slot* oldHost = Host();
    const uint32_t oldHostId = oldHost ? oldHost->id : 0;
    auto it = std::find_if(s_slots.begin(), s_slots.end(), [&](const Slot& s) { return s.id == id; });
    if (it == s_slots.end()) return;
    const std::string name = it->name;
    s_slots.erase(it);

    if (!Host()) {                          // nobody left: reset the lobby
        s_slots.clear();
        s_level.clear();
        ResetLevelState();
        s_nextBot = 1;
        s_inGame = false;
        Log("Lobby empty, reset");
        return;
    }
    SystemChat(name + how);
    if (s_inGame) UpdateServerAi();
    const Slot* h = Host();
    if (h->id != oldHostId) {
        SystemChat(h->name + " is now the host");
        s_upload.clear();                   // unfinished upload of the old host
        s_uploaded = 0;
    }
    BroadcastLobby();
}

static void Kick(Slot& s, const char* reason)
{
    if (s.peer) {
        ENetPeer* p = s.peer;
        s.peer = nullptr;                   // its disconnect event is ignored
        Reject(p, reason);
    }
    RemoveSlot(s.id, " was kicked");
}

// ---- the game ----
static unsigned long long NowUs()
{
    using namespace std::chrono;
    return (unsigned long long)duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

// A team without a human player is played by the computer
static void UpdateServerAi()
{
    for (int team = TEAM_BLUE; team <= TEAM_GREEN; ++team) {
        const bool human = std::any_of(s_slots.begin(), s_slots.end(),
            [&](const Slot& s) { return !s.bot && s.team == team; });
        ServerGame_SetAi(team, !human);
    }
}

// Loads the synced level into the server's game
static bool StartLevel()
{
    UpdateServerAi();
    if (!ServerGame_Start(s_levelData)) return false;
    s_tick = 0;
    for (Slot& s : s_slots) { s.wantState = false; s.stateTick = 0; s.cursorX = s.cursorY = -1; }
    return true;
}

// Changes to everybody, then the full state to those who asked (both show the same tick)
static void SendUpdates()
{
    Writer w(S_UPDATE);
    if (ServerGame_WriteUpdate(w, s_tick % HASH_TICKS == 0)) Broadcast(w);

    std::vector<uint8_t> snap;
    for (Slot& s : s_slots) {
        if (!s.peer || !s.wantState || s_tick < s.stateTick) continue;
        if (snap.empty()) snap = ServerGame_Snapshot();
        Send(s.peer, Writer(S_SNAPSHOT).U32(s_tick).Raw(snap.data(), snap.size()));
        s.wantState = false;
        s.stateTick = s_tick + RESYNC_TICKS;
        Log("Full state to %s (%s KB)", s.name, std::to_string(snap.size() / 1024));
    }
}

// One 1/60 s game tick
static void RunTick()
{
    ServerGame_Tick();
    if (++s_tick % UPDATE_TICKS == 0) SendUpdates();
}

// ---- messages ----
static void OnHello(ENetPeer* p, Reader& r)
{
    const uint16_t ver = r.U16();
    std::string name = Clean(r.Str(), MAX_NAME);
    if (FindByPeer(p)) return;
    if (ver != VERSION) { Reject(p, "Version mismatch (server " + std::to_string(VERSION) + ")"); return; }
    if (s_inGame) { Reject(p, "Game in progress"); return; }

    const int team = TeamCount(TEAM_BLUE) <= TeamCount(TEAM_GREEN) ? TEAM_BLUE : TEAM_GREEN;
    if (TeamCount(team) >= MAX_PER_TEAM) { Reject(p, "Lobby is full"); return; }

    if (name.empty()) name = "Player";
    const std::string base = name;
    for (int n = 2; NameTaken(name); ++n) name = base + " (" + std::to_string(n) + ")";

    Slot s;
    s.id = s_nextId++;
    s.team = (uint8_t)team;
    s.name = name;
    s.peer = p;
    s_slots.push_back(s);

    Send(p, Writer(S_WELCOME).U32(s.id));
    SystemChat(name + (Host()->id == s.id ? " joined (host)" : " joined"));
    BroadcastLobby();
    SendLevel(p);                           // late joiner gets the synced level at once
}

static void OnMessage(ENetPeer* p, const ENetPacket* pkt)
{
    Reader r(pkt->data, pkt->dataLength);
    const uint8_t msg = r.U8();
    if (msg == C_HELLO) { OnHello(p, r); return; }

    Slot* me = FindByPeer(p);
    if (!me) return;                        // no HELLO yet
    const bool isHost = Host() == me;

    // lobby setup is frozen while a game runs
    if (s_inGame && (msg == C_ADD_BOT || msg == C_SET_LEVEL || msg == C_SWITCH_TEAM ||
                     msg == C_LEVEL_BEGIN || msg == C_LEVEL_CHUNK || msg == C_READY)) return;

    switch (msg) {
    case C_CHAT: {
        const std::string text = Clean(r.Str(), MAX_CHAT);
        if (!r.ok || text.empty()) break;
        Log("<%s> %s", me->name, text);
        Broadcast(Writer(S_CHAT).U8(0).Str(me->name + ": " + text).U8(me->team));
        break;
    }
    case C_ADD_BOT: {
        const uint8_t team = r.U8();
        if (!isHost || !r.ok || team > TEAM_GREEN || TeamCount(team) >= MAX_PER_TEAM) break;
        Slot b;
        b.id = s_nextId++;
        b.team = team;
        b.bot = true;
        b.status = LV_READY;
        b.name = "AI " + std::to_string(s_nextBot++);
        s_slots.push_back(b);
        SystemChat(b.name + (team == TEAM_BLUE ? " added to blue" : " added to green"));
        BroadcastLobby();
        break;
    }
    case C_KICK: {
        const uint32_t id = r.U32();
        Slot* t = FindById(id);
        if (!isHost || !r.ok || !t || t == me) break;
        Kick(*t, "Kicked by the host");
        break;
    }
    case C_SET_LEVEL: {
        const std::string level = Clean(r.Str(), 128);
        if (!isHost || !r.ok) break;
        s_level = level;
        ++s_levelRev;
        ResetLevelState();
        SystemChat(level.empty() ? std::string("Host cleared the level")
                                 : "Host changed the level to " + level + ", waiting for sync");
        BroadcastLobby();
        break;
    }
    case C_LEVEL_BEGIN: {
        const uint32_t size = r.U32();
        if (!isHost || !r.ok || s_level.empty()) break;
        if (size == 0 || size > MAX_LEVEL) { SystemChat("Level file is too big to sync"); break; }
        ResetLevelState();
        s_upload.resize(size);
        BroadcastLobby();
        break;
    }
    case C_LEVEL_CHUNK: {
        const uint32_t off = r.U32();
        size_t n = 0;
        const uint8_t* data = r.Rest(n);
        if (!isHost || !r.ok || s_upload.empty() || off != s_uploaded || n > s_upload.size() - off) break;
        memcpy(&s_upload[off], data, n);
        s_uploaded += (uint32_t)n;
        if (s_uploaded < s_upload.size()) break;
        s_levelData.swap(s_upload);         // upload complete: relay to everyone else
        s_upload.clear();
        s_uploaded = 0;
        me->status = LV_HAVE;
        SystemChat("Level synced (" + std::to_string(s_levelData.size() / 1024) + " KB), downloading...");
        for (const Slot& s : s_slots)
            if (s.peer && &s != me) SendLevel(s.peer);
        BroadcastLobby();
        break;
    }
    case C_LEVEL_HAVE: {
        const uint32_t rev = r.U32();
        if (!r.ok || rev != s_levelRev || !Synced() || me->status != LV_NONE) break;
        me->status = LV_HAVE;
        BroadcastLobby();
        break;
    }
    case C_READY: {
        const bool ready = r.U8() != 0;
        if (!r.ok || isHost || me->status == LV_NONE) break;
        const uint8_t st = ready ? LV_READY : LV_HAVE;
        if (st == me->status) break;
        me->status = st;
        SystemChat(me->name + (ready ? " is ready" : " is not ready"));
        BroadcastLobby();
        break;
    }
    case C_START: {
        if (!isHost || s_inGame || !CanStart()) break;
        if (!StartLevel()) { SystemChat("The server could not load the level"); break; }
        s_inGame = true;
        SystemChat("Game starting!");
        Broadcast(Writer(S_START).U32(s_levelRev));
        break;
    }
    case C_ORDERS: {
        // stamped with the sender's team (all players of a team share one army)
        const uint8_t n = r.U8();
        if (!s_inGame || !r.ok || n == 0 || r.left != n * ORDER_SIZE) break;
        Reader orders = r;                  // run them in the server's game first
        for (int i = 0; i < n; ++i) ServerGame_Execute(me->team, ReadOrder(orders));
        size_t len = 0;
        const uint8_t* data = r.Rest(len);
        Broadcast(Writer(S_ORDERS).U8(me->team).U8(n).Raw(data, len));
        break;
    }
    case C_CURSOR: {
        const int32_t x = r.I32(), y = r.I32();
        if (!s_inGame || !r.ok) break;
        me->cursorX = x;
        me->cursorY = y;
        Broadcast(Writer(S_CURSOR).U32(me->id).I32(x).I32(y), CH_CURSOR, me);
        break;
    }
    case C_RESYNC:
        if (s_inGame) me->wantState = true;
        break;
    case C_SWITCH_TEAM: {
        const int other = me->team == TEAM_BLUE ? TEAM_GREEN : TEAM_BLUE;
        if (TeamCount(other) >= MAX_PER_TEAM) break;
        me->team = (uint8_t)other;
        SystemChat(me->name + (other == TEAM_BLUE ? " moved to blue" : " moved to green"));
        BroadcastLobby();
        break;
    }
    }
}

// ---- console commands ----
static std::mutex               s_inputLock;
static std::vector<std::string> s_input;    // typed lines, run by the main loop
static int                      s_cheatTeam = TEAM_BLUE;

// Reads the console without stdio: a blocked fgets could hang the exit
static int ReadConsoleBytes(char* buf, int size)
{
#ifdef _WIN32
    DWORD n = 0;
    return ReadFile(GetStdHandle(STD_INPUT_HANDLE), buf, (DWORD)size, &n, nullptr) ? (int)n : 0;
#else
    ssize_t n;
    do n = read(STDIN_FILENO, buf, (size_t)size); while (n < 0 && errno == EINTR);
    return (int)n;
#endif
}

static void ConsoleThread()
{
    char buf[256];
    std::string line;
    for (int n; (n = ReadConsoleBytes(buf, sizeof buf)) > 0; )
        for (int i = 0; i < n; ++i) {
            if (buf[i] != '\n') { line += buf[i]; continue; }
            std::lock_guard<std::mutex> lock(s_inputLock);
            s_input.push_back(line);
            line.clear();
        }
}

static const char* TeamName(int team) { return team == TEAM_BLUE ? "blue" : "green"; }

static void CmdHelp(const std::string&);

static void CmdStop(const std::string&) { s_quit = true; }

static void CmdBroadcast(const std::string& text)
{
    if (text.empty()) printf("Usage: bc <message>\n");
    else SystemChat(Clean(text, MAX_CHAT));
}

static void CmdPause(const std::string&)
{
    if (!s_inGame) { printf("No game is running\n"); return; }
    const bool on = !ServerGame_Paused();
    const Order o = ServerGame_PauseOrder(on);
    ServerGame_Execute(TEAM_BLUE, o);
    Writer w(S_ORDERS);
    w.U8(TEAM_BLUE).U8(1);
    WriteOrder(w, o);
    Broadcast(w);
    Log(on ? "Game paused" : "Game resumed");
}

// First name that starts with the text (any case)
static Slot* FindByPrefix(const std::string& text, bool bot)
{
    for (Slot& s : s_slots)
        if (s.bot == bot && s.name.size() >= text.size() &&
            std::equal(text.begin(), text.end(), s.name.begin(), [](unsigned char a, unsigned char b) {
                return tolower(a) == tolower(b); })) return &s;
    return nullptr;
}

static void CmdKick(const std::string& name)
{
    if (name.empty()) { printf("Usage: kick <name>\n"); return; }
    Slot* t = nullptr;
    for (Slot& s : s_slots) if (s.name == name) t = &s;
    if (!t) t = FindByPrefix(name, false);
    if (!t) t = FindByPrefix(name, true);
    if (!t) { printf("No player matches \"%s\"\n", name.c_str()); return; }
    printf("Kicking %s\n", t->name.c_str());
    Kick(*t, "Kicked by the server");
}

static void CmdPlayers(const std::string&)
{
    for (int team = TEAM_BLUE; team <= TEAM_GREEN; ++team) {
        printf("Team %s (%d):\n", TeamName(team), TeamCount(team));
        for (const Slot& s : s_slots)
            if (s.team == team)
                printf("  %s%s\n", s.name.c_str(), s.bot ? " [bot]" : &s == Host() ? " [host]" : "");
    }
}

static void CmdTeam(const std::string& arg)
{
    if (arg == "b" || arg == "blue") s_cheatTeam = TEAM_BLUE;
    else if (arg == "g" || arg == "green") s_cheatTeam = TEAM_GREEN;
    else if (!arg.empty()) { printf("Usage: tc <b|g>\n"); return; }
    printf("Cheats go to team %s\n", TeamName(s_cheatTeam));
}

struct Command { const char* name; const char* args; const char* help; void (*run)(const std::string&); };
static const Command kCommands[] = {
    { "help",    "",          "Lists all commands", CmdHelp },
    { "stop",    "",          "Kicks everybody and stops the server", CmdStop },
    { "bc",      "<message>", "Shows a message in everybody's chat", CmdBroadcast },
    { "pause",   "",          "Pauses / resumes the game", CmdPause },
    { "kick",    "<name>",    "Kicks a player (the first letters are enough)", CmdKick },
    { "players", "",          "Lists players and bots of each team", CmdPlayers },
    { "tc",      "<b|g>",     "Team that gets the cheats: blue or green", CmdTeam },
};

// Run by RunCheat (InGameUI.cpp)
struct CheatInfo { const char* name; const char* args; const char* help; };
static const CheatInfo kCheats[] = {
    { "gm",  "<n>",  "Credits" },
    { "gr",  "<n>",  "Research" },
    { "gf",  "<n>",  "Fighters" },
    { "gb",  "<n>",  "Bombers" },
    { "gms", "<n>",  "Meteor showers" },
    { "gc",  "<n>",  "Carryalls" },
    { "gt",  "<n>",  "Triplers" },
    { "gom", "<n>",  "Minutes added to the mission timer" },
    { "s",   "<id>", "Unit at the cursor of the team's first player" },
    { "b",   "<id>", "Building at the cursor of the team's first player" },
};

static void CmdHelp(const std::string&)
{
    printf("Commands:\n");
    for (const Command& c : kCommands) printf("  %-8s%-11s%s\n", c.name, c.args, c.help);
    printf("Cheats (now for team %s):\n", TeamName(s_cheatTeam));
    for (const CheatInfo& c : kCheats) printf("  %-8s%-11s%s\n", c.name, c.args, c.help);
}

// Player whose cursor places units / buildings: own team first, then anybody
static const Slot* CursorOwner(int team)
{
    const Slot* any = nullptr;
    for (const Slot& s : s_slots) {
        if (s.cursorX < 0) continue;
        if (s.team == team) return &s;
        if (!any) any = &s;
    }
    return any;
}

static void ServerCheat(const std::string& name, const std::string& line)
{
    if (!s_inGame) { printf("No game is running\n"); return; }
    const Slot* c = CursorOwner(s_cheatTeam);
    if (!c && (name == "s" || name == "b")) { printf("No player cursor known yet\n"); return; }
    if (!ServerGame_Cheat(s_cheatTeam, line, c ? c->cursorX : 0, c ? c->cursorY : 0)) {
        printf("Cheat failed (bad value, or no free place at the cursor)\n");
        return;
    }
    if (name == "gom")                      // the timer is only part of the full state
        for (Slot& s : s_slots) s.wantState = s.peer != nullptr;
    Log("Cheat for team %s: %s", TeamName(s_cheatTeam), line);
}

static void RunCommand(const std::string& typed)
{
    std::string line = Clean(typed, 512);
    line.erase(0, line.find_first_not_of(" /"));        // "/gm 5" works too
    line.erase(line.find_last_not_of(' ') + 1);
    if (line.empty()) return;
    const size_t end = line.find(' ');
    const std::string name = line.substr(0, end);
    std::string arg = end == std::string::npos ? "" : line.substr(end);
    arg.erase(0, arg.find_first_not_of(' '));

    for (const Command& c : kCommands) if (name == c.name) { c.run(arg); return; }
    for (const CheatInfo& c : kCheats) if (name == c.name) { ServerCheat(name, line); return; }
    printf("Unknown command \"%s\", type help\n", name.c_str());
}

static void RunConsole()
{
    std::vector<std::string> lines;
    {
        std::lock_guard<std::mutex> lock(s_inputLock);
        lines.swap(s_input);
    }
    for (const std::string& l : lines) RunCommand(l);
}

// Kicks everybody and waits up to a second until they know
static void KickAll(const char* reason)
{
    int left = 0;
    for (Slot& s : s_slots) if (s.peer) { Reject(s.peer, reason); ++left; }
    const unsigned long long until = NowUs() + 1000000;
    while (left > 0 && NowUs() < until) {
        ENetEvent ev;
        if (enet_host_service(s_enet, &ev, 50) <= 0) continue;
        if (ev.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(ev.packet);
        if (ev.type == ENET_EVENT_TYPE_DISCONNECT && FindByPeer(ev.peer)) --left;
    }
}

static void OnSignal(int) { s_quit = true; }

int main(int argc, char** argv)
{
    const int port = argc > 1 ? atoi(argv[1]) : DEFAULT_PORT;
    if (port <= 0 || port > 65535) { printf("Bad port: %s\n", argv[1]); return 1; }

    setvbuf(stdout, nullptr, _IONBF, 0);    // log shows up at once, also when redirected
    if (!ServerGame_Init(argc, argv)) { printf("Cannot start: see serverLog.txt\n"); return 1; }

    if (enet_initialize() != 0) { printf("ENet init failed\n"); return 1; }
    atexit(enet_deinitialize);

    ENetAddress addr = {};
    addr.host = ENET_HOST_ANY;
    addr.port = (enet_uint16)port;
    s_enet = enet_host_create(&addr, MAX_CLIENTS, CHANNELS, 0, 0);
    if (!s_enet) { printf("Cannot listen on UDP port %d (in use?)\n", port); return 1; }

    signal(SIGINT, OnSignal);
    printf("OpenSOW server (protocol %d) listening on UDP port %d. Type help for commands.\n", VERSION, port);
    std::thread(ConsoleThread).detach();

    const unsigned long long kTickUs = 1000000ull / TICK_RATE;
    unsigned long long nextTick = NowUs();
    while (!s_quit) {
        // network until the next game tick is due (50 ms naps in the lobby)
        const unsigned long long now = NowUs();
        const enet_uint32 wait = !s_inGame ? 50 : nextTick > now ? (enet_uint32)((nextTick - now) / 1000) : 0;
        ENetEvent ev;
        if (enet_host_service(s_enet, &ev, wait) > 0) do {
            switch (ev.type) {
            case ENET_EVENT_TYPE_CONNECT: {
                char ip[64] = "?";
                enet_address_get_host_ip(&ev.peer->address, ip, sizeof ip);
                Log("Connect from %s:%s", ip, std::to_string(ev.peer->address.port));
                break;
            }
            case ENET_EVENT_TYPE_RECEIVE:
                OnMessage(ev.peer, ev.packet);
                enet_packet_destroy(ev.packet);
                break;
            case ENET_EVENT_TYPE_DISCONNECT:
                if (Slot* s = FindByPeer(ev.peer)) RemoveSlot(s->id, " left");
                break;
            default: break;
            }
        } while (enet_host_check_events(s_enet, &ev) > 0);

        RunConsole();
        if (!s_inGame) { nextTick = NowUs(); continue; }
        int steps = 0;                      // catch up at most 15 ticks, then resync
        while (s_inGame && NowUs() >= nextTick && steps++ < 15) {
            RunTick();
            nextTick += kTickUs;
        }
        if (NowUs() >= nextTick + kTickUs) nextTick = NowUs();
    }

    KickAll("Server stopped");
    enet_host_destroy(s_enet);
    ServerGame_Shutdown();
    printf("Server stopped\n");
    return 0;
}
