// SaveArchive.h – binary archive (.map, .edt, savegames) and the CSaveAr wrapper for
// the savegame serializers (SaveGame.cpp and the per-module parts). One call reads or
// writes a field, so every serializer is a single walk over the original field order.
// Sizes follow the original: I = DWORD, W = WORD, U8 / B = BYTE (bool: == 1).
#pragma once
#include "SowCommon.h"
#include <type_traits>

// Archive errors (bad data, end of file)
struct ArchiveError : std::runtime_error
{
    explicit ArchiveError(const char* msg) : std::runtime_error(msg) {}
};

// Byte buffer archive in the original MFC layout: raw little-endian values, strings
// as BYTE length (0xFF -> WORD length, 0xFFFF -> DWORD length) + chars.
class SowArchive
{
public:
    std::vector<BYTE> data;
    size_t pos = 0;
    bool storing;

    explicit SowArchive(bool store) : storing(store) {}
    SowArchive(const void* p, size_t n) : data((const BYTE*)p, (const BYTE*)p + n), storing(false) {}

    bool IsStoring() const { return storing; }
    bool IsLoading() const { return !storing; }

    // load: whole file into the buffer
    bool LoadFile(const std::string& path) { pos = 0; storing = false; return ReadFileBytes(path, data); }
    // store: write the buffer out
    bool SaveFile(const std::string& path) const { return WriteFileBytes(path, data.data(), data.size()); }

    size_t Read(void* dst, size_t n)
    {
        if (n > data.size() - pos) n = data.size() - pos;
        if (n) memcpy(dst, data.data() + pos, n);
        pos += n;
        return n;
    }
    void Write(const void* src, size_t n) { data.insert(data.end(), (const BYTE*)src, (const BYTE*)src + n); }
    void Need(void* dst, size_t n) { if (Read(dst, n) != n) throw ArchiveError("Unexpected end of file."); }

    template <class T, class = typename std::enable_if<std::is_arithmetic<T>::value>::type>
    SowArchive& operator<<(T v) { Write(&v, sizeof v); return *this; }
    template <class T, class = typename std::enable_if<std::is_arithmetic<T>::value>::type>
    SowArchive& operator>>(T& v) { Need(&v, sizeof v); return *this; }

    SowArchive& operator<<(const std::string& s)
    {
        const DWORD len = (DWORD)s.size();
        if (len < 0xFF) *this << (BYTE)len;
        else if (len < 0xFFFE) *this << (BYTE)0xFF << (WORD)len;
        else *this << (BYTE)0xFF << (WORD)0xFFFF << len;
        Write(s.data(), len);
        return *this;
    }
    SowArchive& operator>>(std::string& s)
    {
        DWORD len; BYTE b; *this >> b; len = b;
        if (b == 0xFF) {
            WORD w; *this >> w; len = w;
            if (w == 0xFFFE) throw ArchiveError("Unicode strings are not supported.");
            if (w == 0xFFFF) *this >> len;
        }
        if (len > data.size() - pos) throw ArchiveError("Unexpected end of file.");
        s.assign((const char*)data.data() + pos, len);
        pos += len;
        return *this;
    }
};

class CSaveAr
{
public:
    explicit CSaveAr(SowArchive& ar) : m_ar(ar) {}
    bool St() const { return m_ar.IsStoring(); }

    void I(int& v)   { if (St()) m_ar << (LONG)v; else { LONG t; m_ar >> t; v = (int)t; } }
    void I(DWORD& v) { if (St()) m_ar << v; else m_ar >> v; }
    void W(WORD& v)  { if (St()) m_ar << v; else m_ar >> v; }
    void U8(BYTE& v) { if (St()) m_ar << v; else m_ar >> v; }
    void B(bool& v)  { BYTE t = v ? 1 : 0; U8(t); if (!St()) v = (t == 1); }
    void S(std::string& s) { if (St()) m_ar << s; else m_ar >> s; }
    // a field the port doesn't keep: `def` is written, the stored value is read and dropped
    void Skip(int def = 0) { int t = def; I(t); }
    void SkipB(bool def = false) { bool t = def; B(t); }
    // a value that only goes one way: written from `out`, returned when loading
    int  Val(int out) { int t = out; I(t); return t; }
    bool ValB(bool out) { bool t = out; B(t); return t; }
    // WORD schema + WORD tag; a wrong tag on load is
    // ArchiveError. Returns the schema.
    int Tag(WORD schema, WORD tag)
    {
        WORD s = schema, t = tag;
        W(s); W(t);
        if (!St() && t != tag) throw ArchiveError("Unexpected object in the archive.");
        return s;
    }
    // string marker ("P2v3", "Checksum", ...); load: mismatch -> FatalError(msg) + throw
    void Marker(const char* text, const char* what)
    {
        std::string s = text;
        S(s);
        if (!St() && s != text) {
            FatalError(std::string("The savegame is corrupted") + what);
            throw ArchiveError("Invalid archive format.");
        }
    }
    SowArchive& m_ar;
};

// object ids: kind << 22 | subtype << 19 | owner << 16 | generation << 10 | slot
// slots over 1023 keep their high bits at 25..27 (0 in original saves)
inline int MakeObjectId(int kind, int subtype, int owner, int slot)
{
    return (kind << 22) | ((subtype & 7) << 19) | ((owner & 7) << 16) | (slot & 0x3FF) | ((slot >> 10 & 7) << 25);
}
inline int IdKind(int id)   { return (id >> 22) & 7; }
inline int IdOwner(int id)  { return (id >> 16) & 7; }
inline int IdSlot(int id)   { return (id & 0x3FF) | ((id >> 25 & 7) << 10); }
