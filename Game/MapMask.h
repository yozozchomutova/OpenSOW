// MapMask.h - greyscale picture over the map, painted in the level editor and saved as a JPEG
#pragma once
#include <cstdint>
#include <vector>

class MapMask
{
public:
    static const int kScale = 4;                      // map pixels per mask pixel, from the top-left corner

    int Width() const { return m_w; }
    int Height() const { return m_h; }
    const uint8_t* Pixels() const { return m_px.data(); }
    bool Blank() const;                               // all black or empty
    int  At(int mapX, int mapY) const;                // 0..255, 0 outside
    unsigned Stamp() const { return m_stamp; }        // unique for every content, 0 = never filled

    void Fit(int mapW, int mapH);                     // size for a map in pixels, keeps the painted part
    void Fill(uint8_t value);
    void SoftenEdges(int width);                      // 50% outline -> even fade, width in map pixels
    // Soft brush along a line, map pixels. Paints up to value (1 = white) or erases towards black;
    // soft = part of the radius that fades out, 0..1
    void Paint(float x0, float y0, float x1, float y1, float radius, float soft, float value, bool erase);

    bool LoadJpg(const void* data, int size);         // false = cleared (no data or damaged)
    const std::vector<uint8_t>& Jpg() const;          // kept until the mask changes, empty if there is no mask

private:
    void Changed();

    int m_w = 0, m_h = 0;
    std::vector<uint8_t> m_px;
    mutable std::vector<uint8_t> m_jpg;               // loaded or encoded: saving again loses no quality
    unsigned m_stamp = 0;
};
