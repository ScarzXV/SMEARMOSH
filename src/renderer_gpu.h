#pragma once
#include "common.h"
#include "glyphs.h"
#include "lyrics.h"
#include <string>

namespace sm {

// OpenGL 3.3 renderer. Three fullscreen passes:
//   source -> A (adjust) -> B (blur/sharpen) -> C (style) -> out (post: glow, sparkle)
// A and B keep the source orientation (v=0 = top row) and are mipmapped, so blur/glow and
// per-cell averaging are cheap texture LOD lookups.
class GpuRenderer {
public:
    ~GpuRenderer();
    bool init(int outW, int outH, std::string& err);   // needs a current GL 3.3 context
    void resize(int outW, int outH);
    void upload(const Frame& src);
    void render(const Params& p, const GlyphSet& glyphs, const std::vector<LyBatch>& lyrics);
    void readback(std::vector<uint8_t>& dst);           // RGBA8, bottom row first
    unsigned outputTexture() const { return outTex_; }
    int width() const { return w_; }
    int height() const { return h_; }
    bool hasSource() const { return srcW_ > 0; }
private:
    struct Target { unsigned tex = 0, fbo = 0; int w = 0, h = 0; };
    void makeTarget(Target& t, int w, int h, bool mips);
    unsigned progA_ = 0, progB_ = 0, progC_ = 0, progD_ = 0, vao_ = 0, srcTex_ = 0, glyphTex_ = 0, outTex_ = 0, outFbo_ = 0;
    unsigned progCopy_ = 0;
    Target a_, b_, c_, canvas_;
    LyricGpu lyr_;
    int glyphVersion_ = -1;
    int w_ = 0, h_ = 0, srcW_ = 0, srcH_ = 0;
};

}  // namespace sm
