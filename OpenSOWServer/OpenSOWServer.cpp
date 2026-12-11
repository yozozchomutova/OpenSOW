// OpenSOWServer - dedicated server (console): the lobby, then it runs the game and sends
// the game state to the players. Usage: OpenSOWServer.exe [port]
// Needs the OpenSOWData folder (built by the game). The first connected player is the host;
// when the host leaves, the next player in join order takes over.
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

#ifdef _WIN32
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")
#endif

using namespace NetProto;

struct Slot : Member {
    ENetPeer* peer = nullptr;               // null for bots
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
    return true;
}

static void SendSnapshot()
{
    const std::vector<uint8_t> snap = ServerGame_Snapshot();
    Broadcast(Writer(S_SNAPSHOT).U32(s_tick).Raw(snap.data(), snap.size()));
    if (s_tick == SNAPSHOT_TICKS || s_tick % (SNAPSHOT_TICKS * 12) == 0)    // first, then once a minute
        printf("Snapshot at tick %u: %u KB\n", s_tick, (unsigned)(snap.size() / 1024));
}

// One 1/60 s game tick
static void RunTick()
{
    ServerGame_Tick();
    if (++s_tick % SNAPSHOT_TICKS == 0) SendSnapshot();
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
        if (t->peer) {
            ENetPeer* tp = t->peer;
            t->peer = nullptr;              // its disconnect event is ignored
            Reject(tp, "Kicked by the host");
        }
        RemoveSlot(id, " was kicked");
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
        Broadcast(Writer(S_CURSOR).U32(me->id).I32(x).I32(y), CH_CURSOR, me);
        break;
    }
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
    printf("OpenSOW server (protocol %d) listening on UDP port %d. Ctrl+C to quit.\n", VERSION, port);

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

        if (!s_inGame) { nextTick = NowUs(); continue; }
        int steps = 0;                      // catch up at most 15 ticks, then resync
        while (s_inGame && NowUs() >= nextTick && steps++ < 15) {
            RunTick();
            nextTick += kTickUs;
        }
        if (NowUs() >= nextTick + kTickUs) nextTick = NowUs();
    }

    for (Slot& s : s_slots)
        if (s.peer) enet_peer_disconnect(s.peer, 0);
    enet_host_flush(s_enet);
    enet_host_destroy(s_enet);
    ServerGame_Shutdown();
    printf("Server stopped\n");
    return 0;
}
