// BinJson.h - binary JSON value tree, used by .sowlvl level files.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <utility>

// File layout: "BJSN" magic, u32 version, then one root value.
// Value: u8 type tag + payload (little endian).
//   Null/False/True: no payload
//   Int:    i64
//   Float:  f64
//   String: u32 length + UTF-8 bytes
//   Binary: u32 length + raw bytes (tile maps, heightmaps...)
//   Array:  u32 count + values
//   Object: u32 count + (u32 keyLen + key + value) pairs, insertion order kept
class BinJson
{
public:
    enum Type : uint8_t { Null = 0, False = 1, True = 2, Int = 3, Float = 4, String = 5, Binary = 6, Array = 7, Object = 8 };
    typedef std::pair<std::string, BinJson> Member;

    static const uint32_t kMagic = 0x4E534A42; // "BJSN"
    static const uint32_t kVersion = 1;

    BinJson() : m_type(Null), m_int(0), m_float(0.0) {}
    BinJson(bool v) : m_type(v ? True : False), m_int(0), m_float(0.0) {}
    BinJson(int v) : m_type(Int), m_int(v), m_float(0.0) {}
    BinJson(int64_t v) : m_type(Int), m_int(v), m_float(0.0) {}
    BinJson(double v) : m_type(Float), m_int(0), m_float(v) {}
    BinJson(const char* v) : m_type(String), m_int(0), m_float(0.0), m_str(v ? v : "") {}
    BinJson(const std::string& v) : m_type(String), m_int(0), m_float(0.0), m_str(v) {}

    static BinJson MakeArray()  { BinJson j; j.m_type = Array; return j; }
    static BinJson MakeObject() { BinJson j; j.m_type = Object; return j; }
    static BinJson MakeBinary(const void* data, size_t size);

    // Type checks
    Type GetType() const { return m_type; }
    bool IsNull() const   { return m_type == Null; }
    bool IsBool() const   { return m_type == True || m_type == False; }
    bool IsInt() const    { return m_type == Int; }
    bool IsNumber() const { return m_type == Int || m_type == Float; }
    bool IsString() const { return m_type == String; }
    bool IsBinary() const { return m_type == Binary; }
    bool IsArray() const  { return m_type == Array; }
    bool IsObject() const { return m_type == Object; }

    // Getters return def on type mismatch
    bool AsBool(bool def = false) const;
    int64_t AsInt(int64_t def = 0) const;
    double AsFloat(double def = 0.0) const;
    const std::string& AsString() const; // empty if not a string
    const std::vector<uint8_t>& AsBinary() const { return m_bin; }

    // Array / object
    size_t Size() const;
    BinJson& Push(const BinJson& v);                 // converts Null to Array
    BinJson& At(size_t i) { return m_arr[i]; }
    const BinJson& At(size_t i) const { return m_arr[i]; }

    bool Has(const std::string& key) const { return Find(key) != nullptr; }
    BinJson* Find(const std::string& key);
    const BinJson* Find(const std::string& key) const;
    BinJson& Set(const std::string& key, const BinJson& v); // converts Null to Object
    bool Remove(const std::string& key);
    BinJson& operator[](const std::string& key);       // inserts Null if missing
    const BinJson& operator[](const std::string& key) const; // static Null if missing
    BinJson& operator[](size_t i) { return m_arr[i]; }
    const BinJson& operator[](size_t i) const { return m_arr[i]; }

    std::vector<BinJson>& Items() { return m_arr; }
    const std::vector<BinJson>& Items() const { return m_arr; }
    std::vector<Member>& Members() { return m_obj; }
    const std::vector<Member>& Members() const { return m_obj; }

    // Convenience typed lookups for level loading
    int64_t GetInt(const std::string& key, int64_t def = 0) const;
    double GetFloat(const std::string& key, double def = 0.0) const;
    bool GetBool(const std::string& key, bool def = false) const;
    std::string GetString(const std::string& key, const std::string& def = "") const;

    // Serialization
    void Serialize(std::vector<uint8_t>& out) const;    // with header
    bool Deserialize(const uint8_t* data, size_t size); // false on corrupt data
    bool SaveFile(const char* path) const;
    bool LoadFile(const char* path);

    // Human readable JSON (debug / modding dumps). Binary blobs become {"$bin": size}.
    std::string ToText(int indent = 2) const;
    // Parses JSON text (dataset.json, datasetsSave.json...). False on a syntax error.
    bool FromText(const std::string& text);

private:
    void WriteValue(std::vector<uint8_t>& out) const;
    bool ReadValue(const uint8_t*& p, const uint8_t* end, int depth);
    void WriteText(std::string& out, int indent, int level) const;

    Type m_type;
    int64_t m_int;
    double m_float;
    std::string m_str;
    std::vector<uint8_t> m_bin;
    std::vector<BinJson> m_arr;
    std::vector<Member> m_obj;
};
