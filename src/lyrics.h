#pragma once
// Draws captions. Letters are kept as distance fields plus a "pen order" (how far along the stroke
// each spot is), so one shader can swell, slant, drip, glow, burn, morph and write them.
#include "project.h"
#include <map>
#include <memory>

namespace sm {

constexpr float kLySpread = 0.28f;      // distance range stored around each letter, in em

struct LyGlyph {
    float ox, oy, ux, uy, vx, vy;       // letter origin in px; px per em along x and y
    float box[4];                       // area to draw, em
    float A[4], Ab[4], B[4], Bb[4];     // atlas mapping and valid area of the two shapes being mixed
    float col[4], glow[4];
    float P[4];                         // weight, reveal, mix, seed
    float Q[4];                         // px per em, drip, wobble, flash
};
struct LyBatch {
    float time, outline, outCol[3], col2[3], nib, nibX, nibY, glowR, pen;
    int fill;
    bool under;
    std::vector<LyGlyph> g;
};

class LyricFonts {
public:
    struct Shape { float uv[4]; float b[4]; bool ink = false; };   // uv: offset + scale from em; b: em bounds
    struct Face { std::string name, group; float scale = 1; };
    static LyricFonts& get();
    const std::vector<Face>& faces() const { return faces_; }
    int find(const std::string& name) const;        // falls back to the first font
    bool addFile(const std::string& path, std::string& name);
    void loadUserFonts();
    float advance(int face, uint32_t cp, uint32_t next);   // em, size-matched between fonts
    const Shape& shape(int face, uint32_t cp);      // renders it into the atlas the first time
    float scaleOf(int face) const { return faces_[size_t(face)].scale; }
    int atlasW() const { return W; }
    int atlasH() const { return H; }
    const std::vector<uint8_t>& atlas() const { return px_; }   // 2 bytes per pixel
    int version() const { return ver_; }            // changes when the atlas does
    void beginFrame();                              // starts over when the atlas is nearly full
private:
    LyricFonts();
    ~LyricFonts();
    struct Info;
    static constexpr int W = 2048, H = 4096;
    std::vector<Face> faces_;
    std::vector<std::unique_ptr<Info>> info_;
    std::vector<uint8_t> px_;
    std::map<std::pair<int, uint32_t>, Shape> shapes_;
    int cx_ = 2, cy_ = 2, row_ = 0, ver_ = 0;
    bool full_ = false;
};

// Everything on screen at time t, in output pixels (y down).
void buildLyrics(const Project& p, double t, int w, int h, std::vector<LyBatch>& out);
// When a syllable starts and ends after beat lock, timeline seconds.
void sylTimes(const Project& p, const Clip& c, std::vector<double>& on, std::vector<double>& off);

void drawLyricsCpu(const std::vector<LyBatch>& b, bool under, uint8_t* rgba, int w, int h, bool bottomUp);

class LyricGpu {
public:
    ~LyricGpu();
    bool init(std::string& err);
    // Draws into the bound framebuffer. bottomUp: row 0 of the target is the bottom row.
    void draw(const std::vector<LyBatch>& b, bool under, int w, int h, bool bottomUp);
private:
    unsigned prog_ = 0, vao_ = 0, vbo_ = 0, tex_ = 0;
    int ver_ = -1;
    std::vector<float> v_;
};

const float* rhymeColor(int palette, int group);   // rgb
extern const char* const kPalettes[];
extern const int kPaletteCount;

}  // namespace sm
