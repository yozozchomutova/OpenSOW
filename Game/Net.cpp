// Net.cpp - see Net.h. enet.h must come before <windows.h> (winsock2), so no SowCommon.h here.
#include <enet/enet.h>
#include "Net.h"

#ifdef _MSC_VER
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winmm.lib")
#endif

using namespace NetProto;

namespace Net {

static const size_t kMaxChat = 100;             // kept chat lines

static bool                  s_enetReady;
static ENetHost*             s_enet;
static ENetPeer*             s_peer;
static State                 s_state = OFFLINE;
static std::string           s_name;
static std::string           s_error;
static uint32_t              s_myId;
static std::vector<Member>   s_members;
static std::string           s_level;
static std::vector<ChatLine> s_chat;

static void Send(const Writer& w)
{
    if (!s_peer || s_state == OFFLINE) return;
    enet_peer_send(s_peer, 0, enet_packet_create(w.buf.data(), w.buf.size(), ENET_PACKET_FLAG_RELIABLE));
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
        const int n = r.U8();
        std::vector<Member> list;
        for (int i = 0; i < n && r.ok; ++i) {
            Member m;
            m.id = r.U32();
            m.team = r.U8();
            m.bot = r.U8() != 0;
            m.host = r.U8() != 0;
            m.name = r.Str();
            list.push_back(m);
        }
        if (!r.ok) break;
        s_level = level;
        s_members = list;
        break;
    }
    case S_CHAT: {
        const bool system = r.U8() != 0;
        const std::string text = r.Str();
        if (r.ok) AddChat(text, system);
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
const std::vector<ChatLine>& Chat()   { return s_chat; }

bool IAmHost()
{
    for (const Member& m : s_members)
        if (m.id == s_myId) return m.host;
    return false;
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

} // namespace Net
