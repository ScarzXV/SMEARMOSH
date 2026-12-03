#pragma once
#include "common.h"
#include <cmath>

namespace sm {

// Threshold in (0,1) for dither dot (x, y). Must match ditherThreshold() in the GLSL shader.
inline float bayerN(int x, int y, int bits) {
    int v = 0;
    for (int i = 0; i < bits; ++i) {
        int xb = (x >> i) & 1, yb = (y >> i) & 1;
        v |= (((xb ^ yb) << 1) | yb) << (2 * (bits - 1 - i));
    }
    return (float(v) + 0.5f) / float(1 << (2 * bits));
}

inline float ditherThreshold(int type, int x, int y) {
    auto fract = [](float v) { return v - std::floor(v); };
    switch (DitherType(type)) {
        case DitherType::Bayer2: return bayerN(x, y, 1);
        case DitherType::Bayer4: return bayerN(x, y, 2);
        case DitherType::Bayer8: return bayerN(x, y, 3);
        case DitherType::Halftone: {
            const float P = 6.0f;   // dot pitch in dither dots, grid rotated 45 degrees
            float rx = (x + y) * 0.70710678f / P, ry = (x - y) * 0.70710678f / P;
            float lx = fract(rx) - 0.5f, ly = fract(ry) - 0.5f;
            float t = 3.14159265f * (lx * lx + ly * ly);
            return t < 0.999f ? t : 0.999f;
        }
        case DitherType::Lines: {
            float ly = fract((y + 0.5f) / 4.0f);
            return std::fabs(ly - 0.5f) * 2.0f * 0.98f + 0.01f;
        }
        case DitherType::Crosshatch: {
            const float P = 6.0f;
            float t1 = std::fabs(fract((x + y + 0.5f) / P) - 0.5f) * 2.0f;
            float t2 = std::fabs(fract((x - y + 0.5f) / P) - 0.5f) * 2.0f;
            return (t1 < t2 ? t1 : t2) * 0.98f + 0.01f;
        }
        case DitherType::Noise:
        default: return hash3(uint32_t(x), uint32_t(y), 4242u) * 0.98f + 0.01f;
    }
}

}  // namespace sm
