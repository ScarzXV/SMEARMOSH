#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace sm {

constexpr const char* kAppName = "SMEARMOSH";
constexpr const char* kAppVersion = "0.9.0";
constexpr const char* kAppWebsite = "https://scarz.cc";
constexpr const char* kAppAuthor = "ScarzXV";
constexpr const char* kUpdateRepo = "ScarzXV/SMEARMOSH";   // GitHub repo whose Releases feed the updater

enum class DitherType : int { Bayer2 = 0, Bayer4, Bayer8, Halftone, Lines, Crosshatch, Noise, Count };
inline const char* ditherTypeName(int i) {
    static const char* n[] = {"Bayer 2x2", "Bayer 4x4", "Bayer 8x8", "Halftone dots",
                              "Scan lines", "Crosshatch", "Noise"};
    return (i >= 0 && i < int(DitherType::Count)) ? n[i] : "?";
}

// Everything the renderers need for one frame. Shared by GPU + CPU paths.
struct Params {
    // ---- style ----
    bool asciiOn = true;
    bool ditherOn = false;
    float detail = 0.6f;         // ASCII: 0 = big cells, 1 = finest
    float asciiBlack = 0.12f;    // ASCII: darker than this stays empty (no characters on black)
    int asciiColor = 0;          // 0 mono, 1 source color
    float asciiInk[3] = {0.94f, 0.71f, 1.0f};
    int ditherType = int(DitherType::Bayer8);
    int ditherScale = 2;         // px per dither dot (1..8)
    int ditherLevels = 2;        // tones (2..8)
    int ditherColor = 0;         // 0 mono, 1 source color
    float ditherInk[3] = {0.55f, 0.25f, 0.70f};
    float bg[3] = {0.03f, 0.02f, 0.05f};
    bool invert = false;
    // ---- effects ----
    float brightness = 0.0f;     // -1..1
    float contrast = 1.0f;       // 0..3
    float gamma = 1.0f;          // 0.2..3
    float saturation = 1.0f;     // 0..3
    float hueShift = 0.0f;       // degrees
    float lumLo = 0.0f, lumHi = 1.0f;  // luminance range (levels)
    float threshold = 0.0f;      // 0 = off
    float blur = 0.0f;           // 0..1
    float sharpen = 0.0f;        // 0..2
    float glow = 0.0f;           // 0..2
    float glowRadius = 0.5f;     // 0..1
    float sparkle = 0.0f;        // 0..1
    float sparkleSize = 0.5f;    // 0..1
    float pulse = 0.0f;          // 0..1
    float pulseBpm = 120.0f;
    int pulseShape = 0;          // 0 smooth, 1 bouncy, 2 aggressive
    float stutter = 0.0f;        // 0..1 (frame holds, handled by the app)
    float glitch = 0.0f;         // 0..1
    float noise = 0.0f;          // 0..1
    // ---- framing ----
    int fill = 0;                // 0 fit (letterbox), 1 fill (crop)
    // ---- runtime ----
    float time = 0.0f;           // seconds, drives animated effects
};

// Names every saved field once: used by project files, presets and undo.
template <class P, class F> void visitParams(P& p, F&& f) {
    f("asciiOn", p.asciiOn); f("ditherOn", p.ditherOn); f("detail", p.detail); f("asciiBlack", p.asciiBlack);
    f("asciiColor", p.asciiColor); f("asciiInkR", p.asciiInk[0]); f("asciiInkG", p.asciiInk[1]); f("asciiInkB", p.asciiInk[2]);
    f("ditherType", p.ditherType); f("ditherScale", p.ditherScale); f("ditherLevels", p.ditherLevels); f("ditherColor", p.ditherColor);
    f("ditherInkR", p.ditherInk[0]); f("ditherInkG", p.ditherInk[1]); f("ditherInkB", p.ditherInk[2]);
    f("bgR", p.bg[0]); f("bgG", p.bg[1]); f("bgB", p.bg[2]); f("invert", p.invert);
    f("brightness", p.brightness); f("contrast", p.contrast); f("gamma", p.gamma); f("saturation", p.saturation);
    f("hueShift", p.hueShift); f("lumLo", p.lumLo); f("lumHi", p.lumHi); f("threshold", p.threshold);
    f("blur", p.blur); f("sharpen", p.sharpen); f("glow", p.glow); f("glowRadius", p.glowRadius);
    f("sparkle", p.sparkle); f("sparkleSize", p.sparkleSize); f("pulse", p.pulse); f("pulseBpm", p.pulseBpm);
    f("pulseShape", p.pulseShape); f("stutter", p.stutter); f("glitch", p.glitch); f("noise", p.noise); f("fill", p.fill);
}

inline void resetEffects(Params& p) {
    Params d;
    p.brightness = d.brightness; p.contrast = d.contrast; p.gamma = d.gamma; p.saturation = d.saturation;
    p.hueShift = d.hueShift; p.lumLo = d.lumLo; p.lumHi = d.lumHi; p.threshold = d.threshold;
    p.blur = d.blur; p.sharpen = d.sharpen; p.glow = d.glow; p.glowRadius = d.glowRadius;
    p.sparkle = d.sparkle; p.sparkleSize = d.sparkleSize; p.pulse = d.pulse; p.pulseBpm = d.pulseBpm;
    p.pulseShape = d.pulseShape; p.stutter = d.stutter;
    p.glitch = d.glitch; p.noise = d.noise;
}

// ASCII cell height (px) from the detail slider; width follows the font's aspect.
inline int cellHeightFromDetail(float detail) {
    float t = detail < 0 ? 0 : (detail > 1 ? 1 : detail);
    return int(32.0f - t * 26.0f + 0.5f);   // 32 .. 6 px
}

// Beat envelope for "pulse", once per beat. Must match pulseEnv() in the GLSL.
//   0 smooth: gentle swell   1 bouncy: decaying bounces   2 aggressive: hard hit, fast decay
inline const char* pulseShapeName(int i) {
    static const char* n[] = {"Smooth", "Bouncy", "Aggressive"};
    return (i >= 0 && i < 3) ? n[i] : "?";
}
inline float pulseEnvelope(float time, float bpm, int shape) {
    float ph = time * bpm / 60.0f;
    ph -= std::floor(ph);
    if (shape == 0) return 0.5f - 0.5f * std::cos(6.2831853f * ph);
    if (shape == 1) return std::exp(-ph * 3.0f) * std::fabs(std::cos(ph * 3.14159265f * 2.5f));
    return std::exp(-ph * 6.0f);
}
constexpr float kPulseBrightness = 0.25f;   // how much a full pulse lifts brightness

// An RGBA8 frame, top row first (decoder / stb layout).
struct Frame {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
    bool empty() const { return w == 0 || h == 0; }
};

// Placement of a source inside the output (px, origin bottom-left). Fill may exceed the output.
struct FitRect { float x, y, w, h; };
inline FitRect fitRect(int srcW, int srcH, int outW, int outH, bool fill) {
    float sx = float(outW) / srcW, sy = float(outH) / srcH;
    float s = fill ? (sx > sy ? sx : sy) : (sx < sy ? sx : sy);
    FitRect r;
    r.w = srcW * s; r.h = srcH * s;
    r.x = (outW - r.w) * 0.5f; r.y = (outH - r.h) * 0.5f;
    return r;
}

// Integer hash -> [0,1). Identical in GLSL (see renderer_gpu.cpp).
inline float hash3(uint32_t x, uint32_t y, uint32_t z) {
    uint32_t h = x * 374761393u + y * 668265263u + z * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return float(h & 0xFFFFFFu) / 16777216.0f;
}

}  // namespace sm
