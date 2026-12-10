// NetProtocol.h - lobby messages shared by the game (client) and OpenSOWServer.
// Transport: ENet over UDP. Every packet = 1 byte message id + fields (little endian).
// Strings: u16 length + bytes (UTF-8 / ANSI, no terminator).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace NetProto {

const uint16_t VERSION       = 1;       // bump when messages change
const uint16_t DEFAULT_PORT  = 26100;
const int      CHANNELS      = 1;       // all lobby traffic is reliable on channel 0
const int      MAX_CLIENTS   = 16;      // ENet peers on the server
const int      MAX_PER_TEAM  = 4;       // players + bots on one side
const int      MAX_NAME      = 24;
const int      MAX_CHAT      = 200;

enum Team : uint8_t { TEAM_BLUE = 0, TEAM_GREEN = 1 };

enum Msg : uint8_t {
    // client -> server
    C_HELLO = 1,        // u16 version, str name
    C_CHAT,             // str text
    C_ADD_BOT,          // u8 team                 (host only)
    C_KICK,             // u32 memberId            (host only)
    C_SET_LEVEL,        // str level file name     (host only)
    C_SWITCH_TEAM,      // -                       (own slot)

    // server -> client
    S_WELCOME = 64,     // u32 yourMemberId
    S_LOBBY,            // str level, u8 count, count x { u32 id, u8 team, u8 bot, u8 host, str name }
    S_CHAT,             // u8 system, str text
    S_REJECT,           // str reason (sent before the server drops the peer)
};

struct Member {
    uint32_t    id = 0;
    uint8_t     team = TEAM_BLUE;
    bool        bot = false;
    bool        host = false;
    std::string name;
};

// Packet builder
struct Writer {
    std::vector<uint8_t> buf;
    explicit Writer(uint8_t msg) { buf.push_back(msg); }
    Writer& U8(uint8_t v)   { buf.push_back(v); return *this; }
    Writer& U16(uint16_t v) { U8((uint8_t)v); return U8((uint8_t)(v >> 8)); }
    Writer& U32(uint32_t v) { U16((uint16_t)v); return U16((uint16_t)(v >> 16)); }
    Writer& Str(const std::string& s)
    {
        const size_t n = s.size() < 0xFFFF ? s.size() : 0xFFFF;
        U16((uint16_t)n);
        buf.insert(buf.end(), s.begin(), s.begin() + n);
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
};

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
