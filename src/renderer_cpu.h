#pragma once
#include "common.h"
#include "glyphs.h"

namespace sm {

// CPU fallback. Same three stages as the GPU path:
//   A adjust (tone, hue, levels, glitch, noise, threshold)
//   B detail (blur, sharpen)
//   C style  (fit/fill, dither layer, ASCII layer)
//   post     (glow on the subject, sparkle, hue shift over everything)
// Output: RGBA8, bottom row first (GL orientation).
class CpuRenderer {
public:
    void resize(int outW, int outH);
    void setSource(const Frame& src);
    void render(const Params& p, const GlyphSet& glyphs);
    const std::vector<uint8_t>& output() const { return out_; }
    std::vector<uint8_t>& canvas() { return out_; }   // for drawing on top after render()
    int width() const { return w_; }
    int height() const { return h_; }
    bool hasSource() const { return sw_ > 0; }
private:
    void post(const Params& p, float pulseE);
    struct Img { int w = 0, h = 0; std::vector<float> px; };   // RGB float, top row first
    int w_ = 0, h_ = 0;
    std::vector<uint8_t> out_;
    int sw_ = 0, sh_ = 0;
    Img src_, a_, b_, tmp_, glow_, maskLo_;
    std::vector<float> mask_;   // per output px: subject brightness (keeps glow on the subject)
};

}  // namespace sm
