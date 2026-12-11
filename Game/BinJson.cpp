// BinJson.cpp - binary JSON serialization.
#include "BinJson.h"
#include "Platform.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
const int kMaxDepth = 64;

void PutBytes(std::vector<uint8_t>& out, const void* p, size_t n)
{
    const uint8_t* b = static_cast<const uint8_t*>(p);
    out.insert(out.end(), b, b + n);
}

void PutU32(std::vector<uint8_t>& out, uint32_t v) { PutBytes(out, &v, 4); }

bool GetBytes(const uint8_t*& p, const uint8_t* end, void* dst, size_t n)
{
    if ((size_t)(end - p) < n) return false;
    memcpy(dst, p, n);
    p += n;
    return true;
}

bool GetU32(const uint8_t*& p, const uint8_t* end, uint32_t& v) { return GetBytes(p, end, &v, 4); }

void EscapeText(std::string& out, const std::string& s)
{
    out += '"';
    for (size_t i = 0; i < s.size(); i++)
    {
        char c = s[i];
        switch (c)
        {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if ((unsigned char)c < 0x20) { char buf[8]; snprintf(buf, sizeof buf, "\\u%04x", c); out += buf; }
            else out += c;
        }
    }
    out += '"';
}
}

BinJson BinJson::MakeBinary(const void* data, size_t size)
{
    BinJson j;
    j.m_type = Binary;
    if (data && size)
        j.m_bin.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
    return j;
}

bool BinJson::AsBool(bool def) const
{
    if (m_type == True) return true;
    if (m_type == False) return false;
    return def;
}

int64_t BinJson::AsInt(int64_t def) const
{
    if (m_type == Int) return m_int;
    if (m_type == Float) return (int64_t)m_float;
    return def;
}

double BinJson::AsFloat(double def) const
{
    if (m_type == Float) return m_float;
    if (m_type == Int) return (double)m_int;
    return def;
}

const std::string& BinJson::AsString() const
{
    static const std::string empty;
    return m_type == String ? m_str : empty;
}

size_t BinJson::Size() const
{
    if (m_type == Array) return m_arr.size();
    if (m_type == Object) return m_obj.size();
    if (m_type == Binary) return m_bin.size();
    if (m_type == String) return m_str.size();
    return 0;
}

BinJson& BinJson::Push(const BinJson& v)
{
    if (m_type == Null) m_type = Array;
    m_arr.push_back(v);
    return m_arr.back();
}

BinJson* BinJson::Find(const std::string& key)
{
    for (size_t i = 0; i < m_obj.size(); i++)
        if (m_obj[i].first == key) return &m_obj[i].second;
    return nullptr;
}

const BinJson* BinJson::Find(const std::string& key) const
{
    for (size_t i = 0; i < m_obj.size(); i++)
        if (m_obj[i].first == key) return &m_obj[i].second;
    return nullptr;
}

BinJson& BinJson::Set(const std::string& key, const BinJson& v)
{
    if (m_type == Null) m_type = Object;
    BinJson* existing = Find(key);
    if (existing) { *existing = v; return *existing; }
    m_obj.push_back(Member(key, v));
    return m_obj.back().second;
}

bool BinJson::Remove(const std::string& key)
{
    for (size_t i = 0; i < m_obj.size(); i++)
    {
        if (m_obj[i].first == key) { m_obj.erase(m_obj.begin() + i); return true; }
    }
    return false;
}

BinJson& BinJson::operator[](const std::string& key)
{
    BinJson* v = Find(key);
    return v ? *v : Set(key, BinJson());
}

const BinJson& BinJson::operator[](const std::string& key) const
{
    static const BinJson nullValue;
    const BinJson* v = Find(key);
    return v ? *v : nullValue;
}

int64_t BinJson::GetInt(const std::string& key, int64_t def) const
{
    const BinJson* v = Find(key);
    return v ? v->AsInt(def) : def;
}

double BinJson::GetFloat(const std::string& key, double def) const
{
    const BinJson* v = Find(key);
    return v ? v->AsFloat(def) : def;
}

bool BinJson::GetBool(const std::string& key, bool def) const
{
    const BinJson* v = Find(key);
    return v ? v->AsBool(def) : def;
}

std::string BinJson::GetString(const std::string& key, const std::string& def) const
{
    const BinJson* v = Find(key);
    return (v && v->IsString()) ? v->m_str : def;
}

void BinJson::Serialize(std::vector<uint8_t>& out) const
{
    PutU32(out, kMagic);
    PutU32(out, kVersion);
    WriteValue(out);
}

void BinJson::WriteValue(std::vector<uint8_t>& out) const
{
    out.push_back((uint8_t)m_type);
    switch (m_type)
    {
    case Int:    PutBytes(out, &m_int, 8); break;
    case Float:  PutBytes(out, &m_float, 8); break;
    case String: PutU32(out, (uint32_t)m_str.size()); PutBytes(out, m_str.data(), m_str.size()); break;
    case Binary: PutU32(out, (uint32_t)m_bin.size()); if (!m_bin.empty()) PutBytes(out, m_bin.data(), m_bin.size()); break;
    case Array:
        PutU32(out, (uint32_t)m_arr.size());
        for (size_t i = 0; i < m_arr.size(); i++) m_arr[i].WriteValue(out);
        break;
    case Object:
        PutU32(out, (uint32_t)m_obj.size());
        for (size_t i = 0; i < m_obj.size(); i++)
        {
            PutU32(out, (uint32_t)m_obj[i].first.size());
            PutBytes(out, m_obj[i].first.data(), m_obj[i].first.size());
            m_obj[i].second.WriteValue(out);
        }
        break;
    default: break;
    }
}

bool BinJson::Deserialize(const uint8_t* data, size_t size)
{
    *this = BinJson();
    const uint8_t* p = data;
    const uint8_t* end = data + size;
    uint32_t magic = 0, version = 0;
    if (!GetU32(p, end, magic) || magic != kMagic) return false;
    if (!GetU32(p, end, version) || version > kVersion) return false;
    if (!ReadValue(p, end, 0)) { *this = BinJson(); return false; }
    return true;
}

bool BinJson::ReadValue(const uint8_t*& p, const uint8_t* end, int depth)
{
    if (depth > kMaxDepth || p >= end) return false;
    *this = BinJson();
    uint8_t tag = *p++;
    uint32_t n = 0;
    switch (tag)
    {
    case Null: case False: case True:
        m_type = (Type)tag;
        return true;
    case Int:
        m_type = Int;
        return GetBytes(p, end, &m_int, 8);
    case Float:
        m_type = Float;
        return GetBytes(p, end, &m_float, 8);
    case String:
        m_type = String;
        if (!GetU32(p, end, n) || (size_t)(end - p) < n) return false;
        m_str.assign((const char*)p, n);
        p += n;
        return true;
    case Binary:
        m_type = Binary;
        if (!GetU32(p, end, n) || (size_t)(end - p) < n) return false;
        m_bin.assign(p, p + n);
        p += n;
        return true;
    case Array:
        m_type = Array;
        if (!GetU32(p, end, n) || (size_t)(end - p) < n) return false; // each value is at least 1 byte
        m_arr.resize(n);
        for (uint32_t i = 0; i < n; i++)
            if (!m_arr[i].ReadValue(p, end, depth + 1)) return false;
        return true;
    case Object:
        m_type = Object;
        if (!GetU32(p, end, n) || (size_t)(end - p) / 5 < n) return false; // key len + tag minimum
        m_obj.resize(n);
        for (uint32_t i = 0; i < n; i++)
        {
            uint32_t klen = 0;
            if (!GetU32(p, end, klen) || (size_t)(end - p) < klen) return false;
            m_obj[i].first.assign((const char*)p, klen);
            p += klen;
            if (!m_obj[i].second.ReadValue(p, end, depth + 1)) return false;
        }
        return true;
    default:
        return false;
    }
}

bool BinJson::SaveFile(const char* path) const
{
    std::vector<uint8_t> buf;
    Serialize(buf);
    FILE* f = nullptr;
    if (!(f = SowFopen(path, "wb"))) return false;
    bool ok = fwrite(buf.data(), 1, buf.size(), f) == buf.size();
    fclose(f);
    return ok;
}

bool BinJson::LoadFile(const char* path)
{
    FILE* f = nullptr;
    if (!(f = SowFopen(path, "rb"))) return false;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) { fclose(f); return false; }
    std::vector<uint8_t> buf((size_t)size);
    bool ok = fread(buf.data(), 1, buf.size(), f) == buf.size();
    fclose(f);
    return ok && Deserialize(buf.data(), buf.size());
}

// ---- text JSON parser ----
namespace
{
struct TextParser
{
    const char* p;
    const char* end;

    void Skip() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) ++p; }
    bool Eat(char c) { Skip(); if (p < end && *p == c) { ++p; return true; } return false; }

    static void PutUtf8(std::string& s, unsigned cp)
    {
        if (cp < 0x80) s += (char)cp;
        else if (cp < 0x800) { s += (char)(0xC0 | (cp >> 6)); s += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { s += (char)(0xE0 | (cp >> 12)); s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F)); }
        else { s += (char)(0xF0 | (cp >> 18)); s += (char)(0x80 | ((cp >> 12) & 0x3F)); s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F)); }
    }

    bool Hex4(unsigned& v)
    {
        if (end - p < 4) return false;
        v = 0;
        for (int i = 0; i < 4; ++i, ++p) {
            const char c = *p;
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else return false;
        }
        return true;
    }

    bool String(std::string& s)
    {
        if (!Eat('"')) return false;
        s.clear();
        while (p < end && *p != '"') {
            char c = *p++;
            if (c != '\\') { s += c; continue; }
            if (p >= end) return false;
            switch (c = *p++) {
            case '"': case '\\': case '/': s += c; break;
            case 'b': s += '\b'; break;
            case 'f': s += '\f'; break;
            case 'n': s += '\n'; break;
            case 'r': s += '\r'; break;
            case 't': s += '\t'; break;
            case 'u': {
                unsigned cp;
                if (!Hex4(cp)) return false;
                if (cp >= 0xD800 && cp < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                    p += 2;
                    unsigned lo;
                    if (!Hex4(lo)) return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                PutUtf8(s, cp);
                break;
            }
            default: return false;
            }
        }
        return Eat('"');
    }

    bool Word(const char* w)
    {
        const size_t n = strlen(w);
        if ((size_t)(end - p) < n || strncmp(p, w, n) != 0) return false;
        p += n;
        return true;
    }

    bool Value(BinJson& v, int depth)
    {
        if (depth > kMaxDepth) return false;
        Skip();
        if (p >= end) return false;
        if (*p == '"') { std::string s; if (!String(s)) return false; v = BinJson(s); return true; }
        if (*p == '{') {
            ++p;
            v = BinJson::MakeObject();
            if (Eat('}')) return true;
            do {
                std::string key;
                if (!String(key) || !Eat(':')) return false;
                BinJson item;
                if (!Value(item, depth + 1)) return false;
                v.Set(key, item);
            } while (Eat(','));
            return Eat('}');
        }
        if (*p == '[') {
            ++p;
            v = BinJson::MakeArray();
            if (Eat(']')) return true;
            do {
                BinJson item;
                if (!Value(item, depth + 1)) return false;
                v.Push(item);
            } while (Eat(','));
            return Eat(']');
        }
        if (Word("true"))  { v = BinJson(true); return true; }
        if (Word("false")) { v = BinJson(false); return true; }
        if (Word("null"))  { v = BinJson(); return true; }
        // number
        const char* s = p;
        bool real = false;
        if (p < end && (*p == '-' || *p == '+')) ++p;
        while (p < end && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '-' || *p == '+')) {
            if (*p == '.' || *p == 'e' || *p == 'E') real = true;
            ++p;
        }
        if (p == s) return false;
        const std::string num(s, p);
        if (real) v = BinJson(strtod(num.c_str(), nullptr));
        else v = BinJson((int64_t)strtoll(num.c_str(), nullptr, 10));
        return true;
    }
};
}

bool BinJson::FromText(const std::string& text)
{
    TextParser tp{ text.data(), text.data() + text.size() };
    if (text.size() >= 3 && (uint8_t)text[0] == 0xEF && (uint8_t)text[1] == 0xBB && (uint8_t)text[2] == 0xBF) tp.p += 3;   // UTF-8 BOM
    BinJson v;
    if (!tp.Value(v, 0)) return false;
    tp.Skip();
    if (tp.p != tp.end) return false;
    *this = v;
    return true;
}

std::string BinJson::ToText(int indent) const
{
    std::string out;
    WriteText(out, indent, 0);
    return out;
}

void BinJson::WriteText(std::string& out, int indent, int level) const
{
    std::string pad = indent > 0 ? std::string((size_t)indent * (level + 1), ' ') : "";
    std::string padEnd = indent > 0 ? std::string((size_t)indent * level, ' ') : "";
    const char* nl = indent > 0 ? "\n" : "";
    char buf[64];

    switch (m_type)
    {
    case Null:   out += "null"; break;
    case False:  out += "false"; break;
    case True:   out += "true"; break;
    case Int:    snprintf(buf, sizeof buf, "%lld", (long long)m_int); out += buf; break;
    case Float:  snprintf(buf, sizeof buf, "%.17g", m_float); out += buf; break;
    case String: EscapeText(out, m_str); break;
    case Binary: snprintf(buf, sizeof buf, "{\"$bin\": %zu}", m_bin.size()); out += buf; break;
    case Array:
        if (m_arr.empty()) { out += "[]"; break; }
        out += "["; out += nl;
        for (size_t i = 0; i < m_arr.size(); i++)
        {
            out += pad;
            m_arr[i].WriteText(out, indent, level + 1);
            if (i + 1 < m_arr.size()) out += ",";
            out += nl;
        }
        out += padEnd; out += "]";
        break;
    case Object:
        if (m_obj.empty()) { out += "{}"; break; }
        out += "{"; out += nl;
        for (size_t i = 0; i < m_obj.size(); i++)
        {
            out += pad;
            EscapeText(out, m_obj[i].first);
            out += indent > 0 ? ": " : ":";
            m_obj[i].second.WriteText(out, indent, level + 1);
            if (i + 1 < m_obj.size()) out += ",";
            out += nl;
        }
        out += padEnd; out += "}";
        break;
    }
}
