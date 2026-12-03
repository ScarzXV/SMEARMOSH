#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace sm {

// Built-in character sets for ASCII mode.
struct Charset { const char* name; const char* chars; };
const std::vector<Charset>& charsets();   // last entry is "Custom"

// A ramp of glyphs rasterized from the embedded font, ordered dark -> bright.
// Stored as one strip: count * cellW wide, cellH tall, R8 coverage, top row first.
struct GlyphSet {
    int count = 0, cellW = 0, cellH = 0;
    std::vector<uint8_t> pixels;
    int version = 0;               // bumps on every rebuild (renderers re-upload)
    float aspect() const { return cellH ? float(cellW) / cellH : 0.6f; }
    int stripW() const { return count * cellW; }
    uint8_t at(int glyph, int x, int y) const { return pixels[size_t(y) * stripW() + glyph * cellW + x]; }
};

// Rebuild `out` from a UTF-8 string. sortByDensity orders glyphs by ink coverage.
void buildGlyphSet(const std::string& utf8, bool sortByDensity, GlyphSet& out);

}  // namespace sm
