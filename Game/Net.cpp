// Net.cpp - see Net.h. enet.h must come before <windows.h> (winsock2), so no SowCommon.h here.
#include <enet/enet.h>
#include "Net.h"
#include <algorithm>
#include <cstring>

#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")
#endif

using namespace NetProto;

namespace Net {

static const size_t kMaxChat = 100;             // kept chat lines
static const size_t kMaxQueue = 2000;           // received orders + updates nobody reads (win / lose screen)

static bool                  s_enetReady;
static ENetHost*             s_enet;
static ENetPeer*             s_peer;
static State                 s_state = OFFLINE;
static std::string           s_name;
static std::string           s_error;
static uint32_t              s_myId;
static std::vector<Member>   s_members;
static std::string           s_level;
static uint32_t              s_levelRev;
static bool                  s_levelSynced;
static uint32_t              s_dlRev;           // download in progress
static std::vector<uint8_t>  s_dl;
static uint32_t              s_dlGot;
static bool                  s_dlDone;
static bool                  s_started;
static uint32_t              s_startRev;
static std::vector<ChatLine> s_chat;
static bool                  s_inGame;
static std::vector<OrderBatch> s_orders;        // received, not executed yet
static std::vector<Cursor>   s_cursors;
static std::vector<ChatLine> s_gameChat;        // in-game lines not shown yet
static std::vector<uint8_t>  s_snapshot;        // newest game state, not loaded yet
static uint32_t              s_snapshotTick;
static bool                  s_haveSnapshot;

static void Send(const Writer& w, int channel = CH_RELIABLE)
{
    if (!s_peer || s_state == OFFLINE) return;
    const enet_uint32 flags = channel == CH_RELIABLE ? ENET_PACKET_FLAG_RELIABLE : 0;
    enet_peer_send(s_peer, (enet_uint8)channel, enet_packet_create(w.buf.data(), w.buf.size(), flags));
}

static void AddChat(const std::string& text, bool system)
{
    s_chat.push_back({ text, system });
    if (s_chat.size() > kMaxChat) s_chat.erase(s_chat.begin());
}

static void Close()
{
    if (s_enet) enet_host_destroy(s_enet);
    s_enet = nullptr;
    s_peer = nullptr;
    s_state = OFFLINE;
    s_myId = 0;
    s_members.clear();
    s_level.clear();
    s_levelRev = 0;
    s_levelSynced = false;
    s_dl.clear();
    s_dlGot = 0;
    s_dlDone = false;
    s_started = false;
    s_inGame = false;
    s_orders.clear();
    s_cursors.clear();
    s_gameChat.clear();
    s_snapshot.clear();
    s_haveSnapshot = false;
}

bool Connect(const std::string& host, int port, const std::string& name, std::string& error)
{
    Disconnect();
    s_error.clear();
    s_chat.clear();
    if (!s_enetReady) {
        if (enet_initialize() != 0) { error = "ENet init failed"; return false; }
        s_enetReady = true;
        atexit(enet_deinitialize);
    }
    if (port <= 0 || port > 65535) { error = "Bad port"; return false; }

    ENetAddress addr = {};
    if (enet_address_set_host(&addr, host.c_str()) != 0) { error = "Unknown address: " + host; return false; }
    addr.port = (enet_uint16)port;

    s_enet = enet_host_create(nullptr, 1, CHANNELS, 0, 0);
    if (!s_enet) { error = "Cannot open a UDP socket"; return false; }
    s_peer = enet_host_connect(s_enet, &addr, CHANNELS, 0);
    if (!s_peer) { Close(); error = "Cannot start the connection"; return false; }

    s_name = Clean(name, MAX_NAME);
    s_state = CONNECTING;
    return true;
}

void Disconnect()
{
    if (!s_enet) return;
    if (s_peer) {
        enet_peer_disconnect(s_peer, 0);
        // short wait so the server sees the leave at once (otherwise it times out)
        ENetEvent ev;
        while (enet_host_service(s_enet, &ev, 300) > 0) {
            if (ev.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(ev.packet);
            else if (ev.type == ENET_EVENT_TYPE_DISCONNECT) break;
        }
        enet_peer_reset(s_peer);
    }
    Close();
    s_error.clear();
}

// Dropping the queue is safe: the desync check then asks for a snapshot
static void Queue(OrderBatch&& b)
{
    if (s_orders.size() >= kMaxQueue) s_orders.clear();
    s_orders.push_back(std::move(b));
}

static void OnPacket(const ENetPacket* pkt)
{
    Reader r(pkt->data, pkt->dataLength);
    switch (r.U8()) {
    case S_WELCOME:
        s_myId = r.U32();
        s_state = LOBBY;
        break;
    case S_LOBBY: {
        std::string level = r.Str();
        const uint32_t rev = r.U32();
        const bool synced = r.U8() != 0;
        const int n = r.U8();
        std::vector<Member> list;
        for (int i = 0; i < n && r.ok; ++i) {
            Member m;
            m.id = r.U32();
            m.team = r.U8();
            m.bot = r.U8() != 0;
            m.host = r.U8() != 0;
            m.status = r.U8();
            m.name = r.Str();
            list.push_back(m);
        }
        if (!r.ok) break;
        s_level = level;
        s_members = list;
        s_levelSynced = synced;
        if (rev != s_levelRev || !synced) {     // level changed or re-uploaded: drop old download
            s_dl.clear();
            s_dlGot = 0;
            s_dlDone = false;
        }
        s_levelRev = rev;
        // cursors of players who left
        s_cursors.erase(std::remove_if(s_cursors.begin(), s_cursors.end(),
            [](const Cursor& c) { return !FindMember(c.memberId); }), s_cursors.end());
        break;
    }
    case S_ORDERS: {
        OrderBatch b;
        b.player = r.U8();
        const int n = r.U8();
        for (int i = 0; i < n && r.ok; ++i) b.orders.push_back(ReadOrder(r));
        if (r.ok && s_inGame) Queue(std::move(b));
        break;
    }
    case S_UPDATE: {
        OrderBatch b;
        size_t n = 0;
        const uint8_t* data = r.Rest(n);
        b.update.assign(data, data + n);
        if (n && s_inGame) Queue(std::move(b));
        break;
    }
    case S_SNAPSHOT: {
        // the server applied every order sent before it: those are in the snapshot
        const uint32_t tick = r.U32();
        size_t n = 0;
        const uint8_t* data = r.Rest(n);
        if (!r.ok || !s_inGame || n == 0) break;
        s_snapshot.assign(data, data + n);
        s_snapshotTick = tick;
        s_haveSnapshot = true;
        s_orders.clear();
        break;
    }
    case S_CURSOR: {
        Cursor c;
        c.memberId = r.U32();
        c.x = r.I32();
        c.y = r.I32();
        if (!r.ok || !s_inGame || !FindMember(c.memberId)) break;
        auto it = std::find_if(s_cursors.begin(), s_cursors.end(),
            [&](const Cursor& k) { return k.memberId == c.memberId; });
        if (it != s_cursors.end()) *it = c;
        else s_cursors.push_back(c);
        break;
    }
    case S_LEVEL_BEGIN: {
        const uint32_t rev = r.U32(), size = r.U32();
        if (!r.ok || size == 0 || size > MAX_LEVEL) break;
        s_dlRev = rev;
        s_dl.assign(size, 0);
        s_dlGot = 0;
        s_dlDone = false;
        break;
    }
    case S_LEVEL_CHUNK: {
        const uint32_t rev = r.U32(), off = r.U32();
        size_t n = 0;
        const uint8_t* data = r.Rest(n);
        if (!r.ok || rev != s_dlRev || s_dl.empty() || off != s_dlGot || n > s_dl.size() - off) break;
        memcpy(&s_dl[off], data, n);
        s_dlGot += (uint32_t)n;
        if (s_dlGot == s_dl.size()) s_dlDone = true;
        break;
    }
    case S_START:
        s_startRev = r.U32();
        s_started = r.ok;
        break;
    case S_CHAT: {
        const bool system = r.U8() != 0;
        const std::string text = r.Str();
        const uint8_t team = r.U8();
        if (!r.ok) break;
        AddChat(text, system);
        if (s_inGame) s_gameChat.push_back({ text, system, system ? -1 : (int)team });
        break;
    }
    case S_REJECT:
        s_error = r.Str();
        break;
    }
}

void Poll()
{
    if (!s_enet) return;
    ENetEvent ev;
    while (s_enet && enet_host_service(s_enet, &ev, 0) > 0) {
        switch (ev.type) {
        case ENET_EVENT_TYPE_CONNECT:
            Send(Writer(C_HELLO).U16(VERSION).Str(s_name));
            break;
        case ENET_EVENT_TYPE_RECEIVE:
            OnPacket(ev.packet);
            enet_packet_destroy(ev.packet);
            break;
        case ENET_EVENT_TYPE_DISCONNECT:
            if (s_error.empty())
                s_error = s_state == LOBBY ? "Lost connection to the server" : "Could not connect to the server";
            s_peer = nullptr;
            Close();
            break;
        default: break;
        }
    }
}

State GetState()                      { return s_state; }
const std::string& LastError()        { return s_error; }
uint32_t MyId()                       { return s_myId; }
const std::vector<Member>& Members()  { return s_members; }
const std::string& Level()            { return s_level; }
uint32_t LevelRev()                   { return s_levelRev; }
bool LevelSynced()                    { return s_levelSynced; }
const std::vector<ChatLine>& Chat()   { return s_chat; }

bool IAmHost()
{
    for (const Member& m : s_members)
        if (m.id == s_myId) return m.host;
    return false;
}

uint8_t MyStatus()
{
    for (const Member& m : s_members)
        if (m.id == s_myId) return m.status;
    return LV_NONE;
}

bool CanStart()
{
    if (!s_levelSynced || !IAmHost() || MyStatus() == LV_NONE) return false;
    for (const Member& m : s_members)
        if (!m.bot && !m.host && m.status != LV_READY) return false;
    return true;
}

void SendChat(const std::string& text)
{
    const std::string t = Clean(text, MAX_CHAT);
    if (!t.empty()) Send(Writer(C_CHAT).Str(t));
}

void AddBot(int team)                     { Send(Writer(C_ADD_BOT).U8((uint8_t)team)); }
void Kick(uint32_t memberId)              { Send(Writer(C_KICK).U32(memberId)); }
void SetLevel(const std::string& level)   { Send(Writer(C_SET_LEVEL).Str(level)); }
void SwitchTeam()                         { Send(Writer(C_SWITCH_TEAM)); }
void SetReady(bool ready)                 { Send(Writer(C_READY).U8(ready ? 1 : 0)); }
void StartGame()                          { Send(Writer(C_START)); }
void ConfirmLevel(uint32_t rev)           { Send(Writer(C_LEVEL_HAVE).U32(rev)); }

void UploadLevel(const std::vector<uint8_t>& file)
{
    if (file.empty() || file.size() > MAX_LEVEL) return;
    const uint32_t size = (uint32_t)file.size();
    Send(Writer(C_LEVEL_BEGIN).U32(size));
    for (uint32_t off = 0; off < size; off += LEVEL_CHUNK) {
        const uint32_t n = size - off < LEVEL_CHUNK ? size - off : LEVEL_CHUNK;
        Send(Writer(C_LEVEL_CHUNK).U32(off).Raw(&file[off], n));
    }
}

float DownloadProgress()
{
    if (s_dl.empty() || s_dlDone || s_dlRev != s_levelRev) return -1.f;
    return (float)s_dlGot / (float)s_dl.size();
}

bool PopDownloadedLevel(std::vector<uint8_t>& file, uint32_t& rev)
{
    if (!s_dlDone || s_dlRev != s_levelRev) return false;
    file.swap(s_dl);
    rev = s_dlRev;
    s_dl.clear();
    s_dlGot = 0;
    s_dlDone = false;
    return true;
}

bool PopStart(uint32_t& rev)
{
    if (!s_started) return false;
    s_started = false;
    rev = s_startRev;
    return true;
}

// ---- in game ----
void SetInGame(bool on)
{
    s_inGame = on && s_state == LOBBY;
    s_orders.clear();
    s_cursors.clear();
    s_gameChat.clear();
    s_snapshot.clear();
    s_haveSnapshot = false;
}

void RequestSnapshot() { Send(Writer(C_RESYNC)); }

bool PopSnapshot(std::vector<uint8_t>& data, uint32_t& tick)
{
    if (!s_haveSnapshot) return false;
    data.swap(s_snapshot);
    s_snapshot.clear();
    tick = s_snapshotTick;
    s_haveSnapshot = false;
    return true;
}

bool PopGameChat(ChatLine& line)
{
    if (s_gameChat.empty()) return false;
    line = s_gameChat.front();
    s_gameChat.erase(s_gameChat.begin());
    return true;
}

bool InGame() { return s_inGame && s_state == LOBBY; }

const Member* FindMember(uint32_t id)
{
    for (const Member& m : s_members)
        if (m.id == id) return &m;
    return nullptr;
}

int MyTeam()
{
    const Member* m = FindMember(s_myId);
    return m ? m->team : TEAM_BLUE;
}

bool TeamHasHuman(int team)
{
    for (const Member& m : s_members)
        if (!m.bot && m.team == team) return true;
    return false;
}

void SendOrders(const std::vector<Order>& orders)
{
    for (size_t i = 0; i < orders.size(); i += MAX_ORDERS) {
        const size_t n = (std::min)(orders.size() - i, (size_t)MAX_ORDERS);
        Writer w(C_ORDERS);
        w.U8((uint8_t)n);
        for (size_t k = 0; k < n; ++k) WriteOrder(w, orders[i + k]);
        Send(w);
    }
}

bool PopOrders(OrderBatch& batch)
{
    if (s_orders.empty()) return false;
    batch = std::move(s_orders.front());
    s_orders.erase(s_orders.begin());
    return true;
}

void SendCursor(int x, int y)            { Send(Writer(C_CURSOR).I32(x).I32(y), CH_CURSOR); }
const std::vector<Cursor>& Cursors()     { return s_cursors; }

} // namespace Net
