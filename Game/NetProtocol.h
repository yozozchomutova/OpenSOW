// NetProtocol.h - lobby and in-game messages shared by the game (client) and OpenSOWServer.
// Transport: ENet over UDP. Every packet = 1 byte message id + fields (little endian).
// Strings: u16 length + bytes (UTF-8 / ANSI, no terminator).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace NetProto {

const uint16_t VERSION       = 8;       // bump when messages change
const uint16_t DEFAULT_PORT  = 26100;
const int      CHANNELS      = 2;
const int      CH_RELIABLE   = 0;       // lobby + orders, reliable and ordered
const int      CH_CURSOR     = 1;       // cursor positions, unreliable
const int      MAX_ORDERS    = 255;     // unit orders in one packet
const int      TICK_RATE     = 60;      // game ticks per second (server)
const int      UPDATE_TICKS  = 6;       // changes are sent 10 times a second
const int      HASH_TICKS    = 120;     // desync check every 2 s
const int      RESYNC_TICKS  = 120;     // a client gets a full state at most every 2 s
const int      MAX_CLIENTS   = 16;      // ENet peers on the server
const int      MAX_PER_TEAM  = 4;       // players + bots on one side
const int      MAX_NAME      = 24;
const int      MAX_CHAT      = 200;
const uint32_t MAX_LEVEL     = 32 * 1024 * 1024;  // biggest .sowlvl the server relays
const uint32_t LEVEL_CHUNK   = 16 * 1024;         // level transfer packet size

enum Team : uint8_t { TEAM_BLUE = 0, TEAM_GREEN = 1 };

// Member level state; changing the level resets it to LV_NONE
enum LevelStatus : uint8_t { LV_NONE = 0, LV_HAVE = 1, LV_READY = 2 };

enum Msg : uint8_t {
    // client -> server
    C_HELLO = 1,        // u16 version, str name
    C_CHAT,             // str text
    C_ADD_BOT,          // u8 team                 (host only)
    C_KICK,             // u32 memberId            (host only)
    C_SET_LEVEL,        // str level file name     (host only)
    C_SWITCH_TEAM,      // -                       (own slot)
    C_LEVEL_BEGIN,      // u32 size                (host: upload of the level file)
    C_LEVEL_CHUNK,      // u32 offset, bytes       (host)
    C_LEVEL_HAVE,       // u32 levelRev            (download finished)
    C_READY,            // u8 ready                (needs the level)
    C_START,            // -                       (host, everyone ready)
    C_ORDERS,           // u8 count, count x Order (in game)
    C_CURSOR,           // i32 x, i32 y            (in game, world pixels, CH_CURSOR)
    C_RESYNC,           // -                       (in game: send me the full game state)

    // server -> client
    S_WELCOME = 64,     // u32 yourMemberId
    S_LOBBY,            // str level, u32 levelRev, u8 synced, u8 count,
                        //   count x { u32 id, u8 team, u8 bot, u8 host, u8 status, str name }
    S_CHAT,             // u8 system, str text, u8 team (0xFF = none)
    S_REJECT,           // str reason (sent before the server drops the peer)
    S_LEVEL_BEGIN,      // u32 levelRev, u32 size
    S_LEVEL_CHUNK,      // u32 levelRev, u32 offset, bytes
    S_START,            // u32 levelRev
    S_ORDERS,           // u8 player (sender's team), u8 count, count x Order
    S_CURSOR,           // u32 memberId, i32 x, i32 y (CH_CURSOR)
    S_SNAPSHOT,         // u32 server tick, rest = packed game state (NetGame_MakeSnapshot), on C_RESYNC
    S_UPDATE,           // what changed in the game (NetSync_WriteUpdate)
};

// One unit order (CMobileUnit::Command); the player comes from the server
enum OrderFlags : uint8_t { ORD_QUEUE = 1, ORD_FORCE = 2 };

struct Order {
    uint32_t unit = 0;          // unit id (m_id)
    uint8_t  type = 0;          // CMobileUnit::CMD_*, or a player action (NetGame.cpp)
    uint8_t  flags = 0;         // OrderFlags
    int32_t  x = 0, y = 0;      // move target (pixels)
    uint8_t  tKind = 0;         // target: 0 none, 1 unit, 2 building
    uint8_t  tPlayer = 0;
    uint16_t tSlot = 0;
};
const size_t ORDER_SIZE = 18;   // bytes of one Order on the wire

struct Member {
    uint32_t    id = 0;
    uint8_t     team = TEAM_BLUE;
    bool        bot = false;
    bool        host = false;
    uint8_t     status = LV_NONE;
    std::string name;
};

// Packet builder
struct Writer {
    std::vector<uint8_t> buf;
    explicit Writer(uint8_t msg) { buf.push_back(msg); }
    Writer& U8(uint8_t v)   { buf.push_back(v); return *this; }
    Writer& U16(uint16_t v) { U8((uint8_t)v); return U8((uint8_t)(v >> 8)); }
    Writer& U32(uint32_t v) { U16((uint16_t)v); return U16((uint16_t)(v >> 16)); }
    Writer& I32(int32_t v)  { return U32((uint32_t)v); }
    Writer& Str(const std::string& s)
    {
        const size_t n = s.size() < 0xFFFF ? s.size() : 0xFFFF;
        U16((uint16_t)n);
        buf.insert(buf.end(), s.begin(), s.begin() + n);
        return *this;
    }
    Writer& Raw(const void* data, size_t n)    // no length: rest of the packet
    {
        buf.insert(buf.end(), (const uint8_t*)data, (const uint8_t*)data + n);
        return *this;
    }
};

// Packet reader; ok turns false on a short packet (fields then read as 0 / "")
struct Reader {
    const uint8_t* p;
    size_t left;
    bool ok = true;
    Reader(const void* data, size_t size) : p((const uint8_t*)data), left(size) {}
    uint8_t U8()
    {
        if (!left) { ok = false; return 0; }
        --left; return *p++;
    }
    uint16_t U16() { uint16_t lo = U8(); return (uint16_t)(lo | (U8() << 8)); }
    uint32_t U32() { uint32_t lo = U16(); return lo | ((uint32_t)U16() << 16); }
    std::string Str()
    {
        size_t n = U16();
        if (n > left) { ok = false; n = left; }
        std::string s((const char*)p, n);
        p += n; left -= n;
        return s;
    }
    int32_t I32() { return (int32_t)U32(); }
    const uint8_t* Rest(size_t& n) { n = left; const uint8_t* r = p; p += left; left = 0; return r; }
};

inline void WriteOrder(Writer& w, const Order& o)
{
    w.U32(o.unit).U8(o.type).U8(o.flags).I32(o.x).I32(o.y)
     .U8(o.tKind).U8(o.tPlayer).U16(o.tSlot);
}

inline Order ReadOrder(Reader& r)
{
    Order o;
    o.unit = r.U32();  o.type = r.U8();  o.flags = r.U8();
    o.x = r.I32();     o.y = r.I32();
    o.tKind = r.U8();  o.tPlayer = r.U8();  o.tSlot = r.U16();
    return o;
}

// Drops control characters and trims to maxLen
inline std::string Clean(std::string s, size_t maxLen)
{
    std::string out;
    for (char c : s)
        if ((unsigned char)c >= 32 && c != 127) out += c;
    if (out.size() > maxLen) out.resize(maxLen);
    return out;
}

} // namespace NetProto
