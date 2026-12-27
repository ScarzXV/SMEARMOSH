#include "renderer_cpu.h"
#include "dither.h"
#include <algorithm>
#include <cmath>

namespace sm {

static const int kCpuWorkW = 640;   // work resolution cap for effects on the CPU

static inline float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
static inline float luma(const float* c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }

void CpuRenderer::resize(int outW, int outH) {
    w_ = outW; h_ = outH;
    out_.assign(size_t(w_) * h_ * 4, 255);
}

void CpuRenderer::setSource(const Frame& f) {
    if (f.empty()) return;
    int w = std::min(f.w, kCpuWorkW);
    int h = std::max(1, int(float(f.h) * w / f.w + 0.5f));
    src_.w = w; src_.h = h;
    src_.px.resize(size_t(w) * h * 3);
    const float sx = float(f.w) / w, sy = float(f.h) / h;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            // 2x2 box over the source footprint
            float acc[3] = {0, 0, 0};
            for (int j = 0; j < 2; ++j)
                for (int i = 0; i < 2; ++i) {
                    int ux = std::min(f.w - 1, int((x + 0.25f + 0.5f * i) * sx));
                    int uy = std::min(f.h - 1, int((y + 0.25f + 0.5f * j) * sy));
                    const uint8_t* s = &f.rgba[(size_t(uy) * f.w + ux) * 4];
                    const float al = s[3] / 255.0f;
                    acc[0] += s[0] * al; acc[1] += s[1] * al; acc[2] += s[2] * al;
                }
            float* d = &src_.px[(size_t(y) * w + x) * 3];
            d[0] = acc[0] / 1020.0f; d[1] = acc[1] / 1020.0f; d[2] = acc[2] / 1020.0f;
        }
    sw_ = f.w; sh_ = f.h;
}

// Bilinear sample, uv top-left origin, clamped.
static void sample(const std::vector<float>& px, int w, int h, float u, float v, float* o) {
    float fx = clamp01(u) * w - 0.5f, fy = clamp01(v) * h - 0.5f;
    int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
    float tx = fx - x0, ty = fy - y0;
    int x1 = std::min(w - 1, std::max(0, x0 + 1)), y1 = std::min(h - 1, std::max(0, y0 + 1));
    x0 = std::min(w - 1, std::max(0, x0)); y0 = std::min(h - 1, std::max(0, y0));
    const float* a = &px[(size_t(y0) * w + x0) * 3];
    const float* b = &px[(size_t(y0) * w + x1) * 3];
    const float* c = &px[(size_t(y1) * w + x0) * 3];
    const float* d = &px[(size_t(y1) * w + x1) * 3];
    for (int k = 0; k < 3; ++k)
        o[k] = (a[k] * (1 - tx) + b[k] * tx) * (1 - ty) + (c[k] * (1 - tx) + d[k] * tx) * ty;
}

// Separable box blur, radius r (px), in place via tmp.
static void boxBlur(std::vector<float>& px, std::vector<float>& tmp, int w, int h, int r) {
    if (r <= 0) return;
    tmp.resize(px.size());
    const float inv = 1.0f / (2 * r + 1);
    for (int y = 0; y < h; ++y)
        for (int k = 0; k < 3; ++k) {
            float acc = 0;
            for (int i = -r; i <= r; ++i) acc += px[(size_t(y) * w + std::clamp(i, 0, w - 1)) * 3 + k];
            for (int x = 0; x < w; ++x) {
                tmp[(size_t(y) * w + x) * 3 + k] = acc * inv;
                int add = std::min(w - 1, x + r + 1), sub = std::max(0, x - r);
                acc += px[(size_t(y) * w + add) * 3 + k] - px[(size_t(y) * w + sub) * 3 + k];
            }
        }
    for (int x = 0; x < w; ++x)
        for (int k = 0; k < 3; ++k) {
            float acc = 0;
            for (int i = -r; i <= r; ++i) acc += tmp[(size_t(std::clamp(i, 0, h - 1)) * w + x) * 3 + k];
            for (int y = 0; y < h; ++y) {
                px[(size_t(y) * w + x) * 3 + k] = acc * inv;
                int add = std::min(h - 1, y + r + 1), sub = std::max(0, y - r);
                acc += tmp[(size_t(add) * w + x) * 3 + k] - tmp[(size_t(sub) * w + x) * 3 + k];
            }
        }
}

// Shared colour math (mirrors stage A of the GPU shader).
static void adjustColor(float* c, const Params& p, float pulseE) {
    float b = p.brightness + pulseE * kPulseBrightness;
    for (int k = 0; k < 3; ++k) c[k] = (c[k] + b - 0.5f) * p.contrast + 0.5f;
    float l = luma(c);
    for (int k = 0; k < 3; ++k) c[k] = l + (c[k] - l) * p.saturation;
    float range = std::max(0.01f, p.lumHi - p.lumLo);
    for (int k = 0; k < 3; ++k) {
        c[k] = std::pow(clamp01(c[k]), 1.0f / std::max(0.05f, p.gamma));
        c[k] = clamp01((c[k] - p.lumLo) / range);
    }
}

static void hueRotate(float* c, float deg) {
    float Y = 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2];
    float I = 0.596f * c[0] - 0.274f * c[1] - 0.322f * c[2];
    float Q = 0.211f * c[0] - 0.523f * c[1] + 0.312f * c[2];
    float a = deg * 3.14159265f / 180.0f, cs = std::cos(a), sn = std::sin(a);
    float I2 = I * cs - Q * sn, Q2 = I * sn + Q * cs;
    c[0] = clamp01(Y + 0.956f * I2 + 0.621f * Q2);
    c[1] = clamp01(Y - 0.272f * I2 - 0.647f * Q2);
    c[2] = clamp01(Y - 1.106f * I2 + 1.703f * Q2);
}

void CpuRenderer::render(const Params& p, const GlyphSet& glyphs) {
    uint8_t* o = out_.data();
    auto put = [&](size_t i, const float* c) {
        o[i * 4 + 0] = uint8_t(clamp01(c[0]) * 255.0f + 0.5f);
        o[i * 4 + 1] = uint8_t(clamp01(c[1]) * 255.0f + 0.5f);
        o[i * 4 + 2] = uint8_t(clamp01(c[2]) * 255.0f + 0.5f);
        o[i * 4 + 3] = 255;
    };
    if (!sw_) {
        for (size_t i = 0; i < size_t(w_) * h_; ++i) put(i, p.bg);
        return;
    }
    // (glow + sparkle run in post() on the finished art)
    const int W = src_.w, H = src_.h;
    const float pulseE = p.pulse * pulseEnvelope(p.time, p.pulseBpm, p.pulseShape);
    mask_.assign(size_t(w_) * h_, 0.0f);
    const uint32_t tick = uint32_t(std::max(0.0f, p.time) * 12.0f);

    // ---- stage A ----
    a_.w = W; a_.h = H;
    a_.px.resize(size_t(W) * H * 3);
    for (int y = 0; y < H; ++y) {
        float v = (y + 0.5f) / H;
        float shift = 0.0f;
        if (p.glitch > 0) {
            uint32_t band = uint32_t(v * 24.0f);
            if (hash3(band, tick, 1) < p.glitch * 0.6f) shift = (hash3(band, tick, 2) - 0.5f) * 0.25f * p.glitch;
        }
        const float split = p.glitch * 0.012f;
        for (int x = 0; x < W; ++x) {
            float u = (x + 0.5f) / W + shift;
            float c[3], t[3];
            if (split > 0) {
                sample(src_.px, W, H, u + split, v, t); c[0] = t[0];
                sample(src_.px, W, H, u, v, t);         c[1] = t[1];
                sample(src_.px, W, H, u - split, v, t); c[2] = t[2];
            } else {
                const float* s = &src_.px[(size_t(y) * W + std::clamp(int(u * W), 0, W - 1)) * 3];
                c[0] = s[0]; c[1] = s[1]; c[2] = s[2];
            }
            adjustColor(c, p, pulseE);
            if (p.noise > 0) {
                float n = (hash3(x, y, tick) - 0.5f) * p.noise * 0.5f;
                for (float& k : c) k = clamp01(k + n);
            }
            if (p.threshold > 0 && luma(c) < p.threshold) c[0] = c[1] = c[2] = 0;
            float* d = &a_.px[(size_t(y) * W + x) * 3];
            d[0] = c[0]; d[1] = c[1]; d[2] = c[2];
        }
    }

    // ---- stage B ----
    b_ = a_;
    if (p.blur > 0) {
        int r = std::max(1, int(p.blur * W / 40.0f));
        boxBlur(b_.px, tmp_.px, W, H, r);
        boxBlur(b_.px, tmp_.px, W, H, r);
    }
    if (p.sharpen > 0) {
        std::vector<float> small = b_.px;
        boxBlur(small, tmp_.px, W, H, 1);
        for (size_t i = 0; i < b_.px.size(); ++i)
            b_.px[i] = clamp01(b_.px[i] + p.sharpen * (b_.px[i] - small[i]));
    }
    // ---- stage C ----
    const FitRect r = fitRect(sw_, sh_, w_, h_, p.fill != 0);
    const float ox = std::floor(r.x), oy = std::floor(r.y);
    auto toUv = [&](float px, float py, float* uv) {   // output px (bottom-left) -> B uv (top-left)
        uv[0] = (px - r.x) / r.w;
        uv[1] = 1.0f - (py - r.y) / r.h;
    };
    auto inside = [&](int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; };

    if (!p.asciiOn && !p.ditherOn) {
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) {
                float c[3], uv[2];
                if (!inside(x, y)) { put(size_t(y) * w_ + x, p.bg); continue; }
                toUv(x + 0.5f, y + 0.5f, uv);
                sample(b_.px, W, H, uv[0], uv[1], c);
                mask_[size_t(y) * w_ + x] = luma(c);
                put(size_t(y) * w_ + x, c);
            }
        post(p, pulseE);
        return;
    }

    // per-dot dither values, per-cell ascii values (computed once, then splatted)
    const int ds = std::max(1, p.ditherScale);
    const int cellH = cellHeightFromDetail(p.detail);
    const int cellW = std::max(2, int(cellH * glyphs.aspect() + 0.5f));
    const int levels = std::max(2, p.ditherLevels);

    // Precompute one colour per dither dot and per ASCII cell.
    const int rw = int(std::ceil(r.w)) + 1, rh = int(std::ceil(r.h)) + 1;
    const int dCols = rw / ds + 1, dRows = rh / ds + 1;
    std::vector<float> dotCol, cellCol;
    if (p.ditherOn) {
        dotCol.resize(size_t(dCols) * dRows * 3);
        for (int dy = 0; dy < dRows; ++dy)
            for (int dx = 0; dx < dCols; ++dx) {
                float uv[2];
                toUv(ox + (dx + 0.5f) * ds, oy + (dy + 0.5f) * ds, uv);
                sample(b_.px, W, H, uv[0], uv[1], &dotCol[(size_t(dy) * dCols + dx) * 3]);
            }
    }
    const int cCols = rw / cellW + 1, cRows = rh / cellH + 1;
    if (p.asciiOn) {
        cellCol.resize(size_t(cCols) * cRows * 3);
        for (int cy = 0; cy < cRows; ++cy)
            for (int cx = 0; cx < cCols; ++cx) {
                float acc[3] = {0, 0, 0};
                for (int j = 0; j < 3; ++j)
                    for (int i = 0; i < 3; ++i) {
                        float uv[2], c[3];
                        toUv(ox + cx * cellW + (i + 0.5f) * cellW / 3.0f, oy + cy * cellH + (j + 0.5f) * cellH / 3.0f, uv);
                        sample(b_.px, W, H, uv[0], uv[1], c);
                        acc[0] += c[0]; acc[1] += c[1]; acc[2] += c[2];
                    }
                float* d = &cellCol[(size_t(cy) * cCols + cx) * 3];
                d[0] = acc[0] / 9; d[1] = acc[1] / 9; d[2] = acc[2] / 9;
            }
    }

    for (int y = 0; y < h_; ++y) {
        for (int x = 0; x < w_; ++x) {
            float out[3] = {p.bg[0], p.bg[1], p.bg[2]};
            if (!inside(x, y)) { put(size_t(y) * w_ + x, out); continue; }
            const int qx = x - int(ox), qy = y - int(oy);
            float& m = mask_[size_t(y) * w_ + x];
            if (p.ditherOn) {
                int dx = qx / ds, dy = qy / ds;
                const float* c = &dotCol[(size_t(std::min(dy, dRows - 1)) * dCols + std::min(dx, dCols - 1)) * 3];
                float l = luma(c);
                if (p.invert) l = 1.0f - l;
                float t = ditherThreshold(p.ditherType, dx, dy);
                float vlev = l * (levels - 1);
                float f = std::floor(vlev);
                float a = std::min(float(levels - 1), f + (vlev - f > t ? 1.0f : 0.0f)) / (levels - 1);
                const float* ink = p.ditherColor ? c : p.ditherInk;
                for (int k = 0; k < 3; ++k) out[k] = p.bg[k] + (ink[k] - p.bg[k]) * a;
                m = std::max(m, l);
            }
            if (p.asciiOn && glyphs.count > 0) {
                int cx = qx / cellW, cy = qy / cellH;
                int lx = qx - cx * cellW, ly = qy - cy * cellH;
                const float* c = &cellCol[(size_t(std::min(cy, cRows - 1)) * cCols + std::min(cx, cCols - 1)) * 3];
                float l = luma(c);
                if (p.invert) l = 1.0f - l;
                float lr = (l - p.asciiBlack) / std::max(0.001f, 1.0f - p.asciiBlack);   // black stays empty
                float cov = 0.0f;
                if (lr > 0.0f) {
                    int gi = std::min(glyphs.count - 1, int(lr * glyphs.count));
                    int gx = std::min(glyphs.cellW - 1, lx * glyphs.cellW / cellW);
                    int gy = std::min(glyphs.cellH - 1, (cellH - 1 - ly) * glyphs.cellH / cellH);
                    cov = glyphs.at(gi, gx, gy) / 255.0f;
                }
                const float* ink = p.asciiColor ? c : p.asciiInk;
                for (int k = 0; k < 3; ++k) out[k] += (ink[k] - out[k]) * cov;
                m = std::max(m, l);
            }
            put(size_t(y) * w_ + x, out);
        }
    }
    post(p, pulseE);
}

// Post: glow kept on the subject, sparkles, then hue shift over everything.
void CpuRenderer::post(const Params& p, float pulseE) {
    const float glowAmt = p.glow * (1.0f + pulseE);
    uint8_t* o = out_.data();
    const bool hue = p.hueShift != 0.0f;
    if (glowAmt > 0) {
        int gw = std::max(1, w_ / 4), gh = std::max(1, h_ / 4);
        glow_.w = gw; glow_.h = gh;
        glow_.px.assign(size_t(gw) * gh * 3, 0);
        maskLo_.px.assign(size_t(gw) * gh * 3, 0);
        for (int y = 0; y < gh; ++y)
            for (int x = 0; x < gw; ++x) {
                float acc[3] = {0, 0, 0}, ma = 0;
                for (int j = 0; j < 4; ++j)
                    for (int i = 0; i < 4; ++i) {
                        size_t idx = size_t(std::min(h_ - 1, y * 4 + j)) * w_ + std::min(w_ - 1, x * 4 + i);
                        const uint8_t* s = &o[idx * 4];
                        const float al = s[3] / 255.0f;
                    acc[0] += s[0] * al; acc[1] += s[1] * al; acc[2] += s[2] * al;
                        ma += mask_[idx];
                    }
                float* d = &glow_.px[(size_t(y) * gw + x) * 3];
                d[0] = acc[0] / 4080.0f; d[1] = acc[1] / 4080.0f; d[2] = acc[2] / 4080.0f;
                maskLo_.px[(size_t(y) * gw + x) * 3] = ma / 16.0f;
            }
        int r = 1 + int(p.glowRadius * 6.0f);
        boxBlur(glow_.px, tmp_.px, gw, gh, r);
        boxBlur(glow_.px, tmp_.px, gw, gh, r);
        boxBlur(maskLo_.px, tmp_.px, gw, gh, std::max(1, r / 2));
        auto smooth = [](float e0, float e1, float v) { float t = clamp01((v - e0) / (e1 - e0)); return t * t * (3 - 2 * t); };
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x) {
                float g[3], mm[3];
                sample(glow_.px, gw, gh, (x + 0.5f) / w_, (y + 0.5f) / h_, g);
                sample(maskLo_.px, gw, gh, (x + 0.5f) / w_, (y + 0.5f) / h_, mm);
                float m = smooth(0.10f, 0.45f, mm[0]);
                uint8_t* d = &o[(size_t(y) * w_ + x) * 4];
                for (int k = 0; k < 3; ++k) {
                    float gv = clamp01(std::max(0.0f, g[k] - 0.10f) / 0.9f * glowAmt * 2.5f * m);
                    float c = d[k] / 255.0f;
                    d[k] = uint8_t(clamp01(1.0f - (1.0f - c) * (1.0f - gv)) * 255.0f + 0.5f);
                }
            }
    }
    if (p.sparkle > 0) {
        const int blk = std::max(4, int(h_ / 40.0f * (0.35f + p.sparkleSize * 1.65f)));
        const uint32_t stick = uint32_t(std::max(0.0f, p.time) * 10.0f);
        for (int by = 0; by < h_ / blk; ++by)
            for (int bx = 0; bx < w_ / blk; ++bx) {
                if (hash3(bx, by, stick + 77) >= p.sparkle * 0.06f) continue;
                int cx = bx * blk + blk / 2, cy = by * blk + blk / 2;
                float acc = 0;
                int n = 0;
                for (int j = 0; j < blk; j += 2)
                    for (int i = 0; i < blk; i += 2, ++n) acc += mask_[size_t(by * blk + j) * w_ + bx * blk + i];
                if (acc / std::max(1, n) < 0.45f) continue;   // only on bright subject
                float amp = 0.6f + 0.4f * hash3(bx, by, stick + 9);
                int R = blk * 2;
                for (int dy = -R; dy <= R; ++dy)
                    for (int dx = -R; dx <= R; ++dx) {
                        int x = cx + dx, y = cy + dy;
                        if (x < 0 || y < 0 || x >= w_ || y >= h_) continue;
                        float ax = std::fabs(float(dx)) / blk, ay = std::fabs(float(dy)) / blk;
                        float sp = amp * (std::exp(-ax * 1.2f) * std::exp(-ay * 8.0f) + std::exp(-ay * 1.2f) * std::exp(-ax * 8.0f));
                        uint8_t* d = &o[(size_t(y) * w_ + x) * 4];
                        for (int k = 0; k < 3; ++k) d[k] = uint8_t(std::min(255.0f, d[k] + sp * 255.0f));
                    }
            }
    }
    if (hue) {
        for (size_t i = 0; i < size_t(w_) * h_; ++i) {
            uint8_t* d = &o[i * 4];
            float c[3] = {d[0] / 255.0f, d[1] / 255.0f, d[2] / 255.0f};
            hueRotate(c, p.hueShift);
            d[0] = uint8_t(c[0] * 255.0f + 0.5f); d[1] = uint8_t(c[1] * 255.0f + 0.5f); d[2] = uint8_t(c[2] * 255.0f + 0.5f);
        }
    }
}

}  // namespace sm
