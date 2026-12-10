// OpenSOWServer - dedicated lobby server (console). Usage: OpenSOWServer.exe [port]
// The first connected player is the host; when the host leaves, the next player in join order takes over.
#include <enet/enet.h>
#include "../Game/NetProtocol.h"
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <vector>
#include <algorithm>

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
static uint32_t          s_nextId = 1;
static int               s_nextBot = 1;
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

static bool NameTaken(const std::string& n)
{
    for (const Slot& s : s_slots) if (s.name == n) return true;
    return false;
}

// ---- sending ----
static void Send(ENetPeer* p, const Writer& w)
{
    enet_peer_send(p, 0, enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE));
}

static void Broadcast(const Writer& w)
{
    for (const Slot& s : s_slots)
        if (s.peer) Send(s.peer, w);
}

static void BroadcastLobby()
{
    const Slot* host = Host();
    Writer w(S_LOBBY);
    w.Str(s_level).U8((uint8_t)s_slots.size());
    for (const Slot& s : s_slots)
        w.U32(s.id).U8(s.team).U8(s.bot).U8(&s == host).Str(s.name);
    Broadcast(w);
}

static void SystemChat(const std::string& text)
{
    Log("* %s", text);
    Broadcast(Writer(S_CHAT).U8(1).Str(text));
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
        s_nextBot = 1;
        Log("Lobby empty, reset");
        return;
    }
    SystemChat(name + how);
    const Slot* h = Host();
    if (h->id != oldHostId) SystemChat(h->name + " is now the host");
    BroadcastLobby();
}

// ---- messages ----
static void OnHello(ENetPeer* p, Reader& r)
{
    const uint16_t ver = r.U16();
    std::string name = Clean(r.Str(), MAX_NAME);
    if (FindByPeer(p)) return;
    if (ver != VERSION) { Reject(p, "Version mismatch (server " + std::to_string(VERSION) + ")"); return; }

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
}

static void OnMessage(ENetPeer* p, const ENetPacket* pkt)
{
    Reader r(pkt->data, pkt->dataLength);
    const uint8_t msg = r.U8();
    if (msg == C_HELLO) { OnHello(p, r); return; }

    Slot* me = FindByPeer(p);
    if (!me) return;                        // no HELLO yet
    const bool isHost = Host() == me;

    switch (msg) {
    case C_CHAT: {
        const std::string text = Clean(r.Str(), MAX_CHAT);
        if (!r.ok || text.empty()) break;
        Log("<%s> %s", me->name, text);
        Broadcast(Writer(S_CHAT).U8(0).Str(me->name + ": " + text));
        break;
    }
    case C_ADD_BOT: {
        const uint8_t team = r.U8();
        if (!isHost || !r.ok || team > TEAM_GREEN || TeamCount(team) >= MAX_PER_TEAM) break;
        Slot b;
        b.id = s_nextId++;
        b.team = team;
        b.bot = true;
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
        SystemChat("Level: " + (level.empty() ? std::string("(none)") : level));
        BroadcastLobby();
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

    if (enet_initialize() != 0) { printf("ENet init failed\n"); return 1; }
    atexit(enet_deinitialize);

    ENetAddress addr = {};
    addr.host = ENET_HOST_ANY;
    addr.port = (enet_uint16)port;
    s_enet = enet_host_create(&addr, MAX_CLIENTS, CHANNELS, 0, 0);
    if (!s_enet) { printf("Cannot listen on UDP port %d (in use?)\n", port); return 1; }

    signal(SIGINT, OnSignal);
    setvbuf(stdout, nullptr, _IONBF, 0);    // log shows up at once, also when redirected
    printf("OpenSOW server (protocol %d) listening on UDP port %d. Ctrl+C to quit.\n", VERSION, port);

    while (!s_quit) {
        ENetEvent ev;
        if (enet_host_service(s_enet, &ev, 50) <= 0) continue;
        do {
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
    }

    for (Slot& s : s_slots)
        if (s.peer) enet_peer_disconnect(s.peer, 0);
    enet_host_flush(s_enet);
    enet_host_destroy(s_enet);
    printf("Server stopped\n");
    return 0;
}
