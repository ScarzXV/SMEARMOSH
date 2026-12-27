#include "mosh.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>

extern "C" {
#include <libswscale/swscale.h>
}

namespace sm {

static constexpr int kB = 8;   // motion search block, in small-picture pixels

MoshState::~MoshState() { if (sws_) sws_freeContext(sws_); }
void MoshState::reset() { have_ = melted_ = false; }

static inline int sad8(const uint8_t* a, const uint8_t* b, int stride) {
    int s = 0;
    for (int y = 0; y < kB; ++y, a += stride, b += stride)
        for (int x = 0; x < kB; ++x) s += std::abs(int(a[x]) - int(b[x]));
    return s;
}

// Finds, for each block of the current picture, where it came from in the previous one.
void MoshState::motion(const Frame& cur) {
    std::swap(small_, smallPrev_);
    small_.resize(size_t(sw_) * sh_);
    const uint8_t* src[4] = {cur.rgba.data(), nullptr, nullptr, nullptr};
    int ss[4] = {cur.w * 4, 0, 0, 0}, ds[4] = {sw_, 0, 0, 0};
    uint8_t* dst[4] = {small_.data(), nullptr, nullptr, nullptr};
    sws_scale(sws_, src, ss, 0, cur.h, dst, ds);
    std::vector<Mv> last = mv_;
    std::fill(mv_.begin(), mv_.end(), Mv{0, 0});
    if (!have_) return;
    const int R = 28;
    for (int gy = 0; gy < gh_; ++gy)
        for (int gx = 0; gx < gw_; ++gx) {
            const int x0 = gx * kB, y0 = gy * kB;
            const uint8_t* c = &small_[size_t(y0) * sw_ + x0];
            auto cost = [&](int dx, int dy) {
                const int x = x0 + dx, y = y0 + dy;
                if (x < 0 || y < 0 || x + kB > sw_ || y + kB > sh_ || std::abs(dx) > R || std::abs(dy) > R) return 1 << 28;
                return sad8(c, &smallPrev_[size_t(y) * sw_ + x], sw_) + 2 * (std::abs(dx) + std::abs(dy));
            };
            int bx = 0, by = 0, best = cost(0, 0) - 48;   // still areas stay still
            const int still = best;
            auto tryMv = [&](Mv m) {
                int dx = int(std::lround(m.x)), dy = int(std::lround(m.y)), k = cost(dx, dy);
                if (k < best) { best = k; bx = dx; by = dy; }
            };
            const size_t i = size_t(gy) * gw_ + gx;
            if (best > 0) {
                if (gx) tryMv(mv_[i - 1]);
                if (gy) { tryMv(mv_[i - gw_]); if (gx + 1 < gw_) tryMv(mv_[i - gw_ + 1]); }
                tryMv(last[i]);
                for (int step = 8; step >= 1; step >>= 1)
                    for (int it = 0; it < 6; ++it) {
                        const int cx = bx, cy = by;
                        static const int d[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
                        for (auto& o : d) {
                            int k = cost(cx + o[0] * step, cy + o[1] * step);
                            if (k < best) { best = k; bx = cx + o[0] * step; by = cy + o[1] * step; }
                        }
                        if (bx == cx && by == cy) break;
                    }
            }
            Mv m{float(bx), float(by)};
            if (best < still && (bx || by)) {   // sub-pixel: slow movement matters at full size
                auto sub = [](int l, int c0, int r) { int d = l - 2 * c0 + r; return d > 0 && l < (1 << 27) && r < (1 << 27) ? std::clamp(0.5f * float(l - r) / d, -0.5f, 0.5f) : 0.0f; };
                m.x += sub(cost(bx - 1, by), best, cost(bx + 1, by));
                m.y += sub(cost(bx, by - 1), best, cost(bx, by + 1));
            }
            mv_[i] = m;
        }
}

MoshState::Mv MoshState::at(int px, int py) const {
    const int gx = std::clamp(px * sw_ / w_ / kB, 0, gw_ - 1), gy = std::clamp(py * sh_ / h_ / kB, 0, gh_ - 1);
    const Mv m = mv_[size_t(gy) * gw_ + gx];
    return Mv{m.x * w_ / sw_, m.y * h_ / sh_};
}

// Copies a w*h block whose top-left source is (sx, sy), clamping at the picture edge.
static void copyBlock(const uint8_t* src, uint8_t* dst, int W, int H, int x, int y, int w, int h, int sx, int sy) {
    const bool inside = sx >= 0 && sx + w <= W;
    for (int j = 0; j < h; ++j) {
        const uint8_t* s = src + size_t(std::clamp(sy + j, 0, H - 1)) * W * 4;
        uint8_t* d = dst + (size_t(y + j) * W + x) * 4;
        if (inside) std::memcpy(d, s + sx * 4, size_t(w) * 4);
        else for (int i = 0; i < w; ++i) std::memcpy(d + i * 4, s + std::clamp(sx + i, 0, W - 1) * 4, 4);
    }
}

// Splits rows of blocks over a few threads.
template <class F> static void parallelRows(int rows, F f) {
    const int n = std::clamp(int(std::thread::hardware_concurrency()), 1, 4);
    if (n == 1 || rows < 8) { f(0, rows); return; }
    std::vector<std::thread> th;
    for (int i = 1; i < n; ++i) th.emplace_back([=] { f(rows * i / n, rows * (i + 1) / n); });
    f(0, rows / n);
    for (auto& t : th) t.join();
}

void MoshState::step(Frame& io, const Step& s) {
    if (io.empty()) return;
    if (io.w != w_ || io.h != h_) {
        w_ = io.w; h_ = io.h;
        sw_ = std::max(kB * 2, std::min(480, w_) / kB * kB);
        sh_ = std::max(kB * 2, int(double(h_) * sw_ / w_) / kB * kB);
        gw_ = sw_ / kB; gh_ = sh_ / kB;
        mv_.assign(size_t(gw_) * gh_, Mv{0, 0});
        if (sws_) sws_freeContext(sws_);
        sws_ = sws_getContext(w_, h_, AV_PIX_FMT_RGBA, sw_, sh_, AV_PIX_FMT_GRAY8, SWS_AREA, nullptr, nullptr, nullptr);
        have_ = melted_ = false;
    }
    const size_t bytes = size_t(w_) * h_ * 4;
    motion(io);
    const uint8_t* cur = io.rgba.data();
    if (!have_) {
        held_.assign(cur, cur + bytes);
        prev_ = held_;
        have_ = true;
        melted_ = s.type != FxType::Melt || !s.cutAhead;
        hold_.clear();
        grabbed_ = s.frame;
        return;
    }
    next_.resize(bytes);
    const FxType type = s.type;
    if (type == FxType::Melt && !melted_) {
        if (!s.cut) { held_.assign(cur, cur + bytes); std::memcpy(prev_.data(), cur, bytes); return; }
        melted_ = true;
    }
    if (s.cut) std::fill(mv_.begin(), mv_.end(), Mv{0, 0});   // motion across a cut means nothing

    if (type == FxType::Bloom) {
        const int64_t again = int64_t(s.p[3] * s.fps + 0.5);
        if (again > 0 && s.frame - grabbed_ >= again) { hold_.clear(); grabbed_ = s.frame; std::memcpy(held_.data(), cur, bytes); }
        // Use the strongest motion seen in the first frames, then keep repeating it.
        auto energy = [](const std::vector<Mv>& v) { double e = 0; for (auto& m : v) e += std::fabs(m.x) + std::fabs(m.y); return e; };
        if (!s.cut && s.frame - grabbed_ <= 4 && (hold_.empty() || energy(mv_) > energy(hold_))) hold_ = mv_;
        if (!hold_.empty()) mv_ = hold_;
    }

    const int B = std::max(4, int((type == FxType::BlockGlitch ? s.p[1] : s.p[2]) * std::max(w_, h_) / 1280.0f + 0.5f));
    const int rows = (h_ + B - 1) / B;
    const uint32_t fr = uint32_t(s.frame);
    parallelRows(rows, [&](int r0, int r1) {
        for (int by = r0; by < r1; ++by)
            for (int bx = 0; bx * B < w_; ++bx) {
                const int x = bx * B, y = by * B, bw = std::min(B, w_ - x), bh = std::min(B, h_ - y);
                uint8_t* out = next_.data();
                auto clean = [&] { copyBlock(cur, out, w_, h_, x, y, bw, bh, x, y); };
                if (s.fade < 1 && hash3(uint32_t(bx), uint32_t(by), 991u) >= s.fade) { clean(); continue; }
                const Mv m = at(x + bw / 2, y + bh / 2);
                // fractional motion is rounded with a changing threshold, so slow drifts still add up
                auto rnd = [&](float v, uint32_t k) { return int(std::floor(v + hash3(uint32_t(bx) * 3u + k, uint32_t(by), fr))); };

                if (type == FxType::BlockGlitch) {
                    const uint32_t tick = fr / 7u + uint32_t(hash3(uint32_t(bx), uint32_t(by), 5u) * 7.0f);
                    const float roll = hash3(uint32_t(bx), uint32_t(by) + 131u * (tick / 2u), 17u);
                    if (roll >= s.p[0] * 0.7f) { clean(); continue; }
                    const float a = hash3(uint32_t(bx), uint32_t(by), tick + 40u) - 0.5f, b = hash3(uint32_t(by), uint32_t(bx), tick + 60u) - 0.5f;
                    copyBlock(held_.data(), out, w_, h_, x, y, bw, bh, x + rnd(m.x + a * s.p[2] * B * 0.5f, 0), y + rnd(m.y + b * s.p[2] * B * 0.2f, 1));
                    if (hash3(uint32_t(bx) + 9u, uint32_t(by), tick + 80u) < s.p[3] * 0.5f && fr % 7u == 0) {
                        const int k = int(hash3(uint32_t(bx), uint32_t(by) + 3u, tick) * 3.0f);
                        const int add = int((hash3(uint32_t(bx) + 5u, uint32_t(by), tick) - 0.3f) * 220.0f);
                        for (int j = 0; j < bh; ++j) {
                            uint8_t* d = out + (size_t(y + j) * w_ + x) * 4;
                            for (int i = 0; i < bw; ++i, d += 4) { d[k] = uint8_t(std::clamp(d[k] + add, 0, 255)); std::swap(d[(k + 1) % 3], d[(k + 2) % 3]); }
                        }
                    }
                    continue;
                }

                const float str = s.p[0] * s.advance;
                const int sx = x + rnd(m.x * str, 0), sy = y + rnd(m.y * str, 1);
                copyBlock(held_.data(), out, w_, h_, x, y, bw, bh, sx, sy);
                if (type == FxType::Smear) {
                    const float mag = std::sqrt(m.x * m.x + m.y * m.y) * 1280.0f / std::max(w_, h_) / s.advance;
                    const float thr = 0.6f + (1.0f - s.p[3]) * 8.0f;
                    float k = mag > thr ? 1 - (1 - s.p[1]) * (1 - s.p[1]) : s.p[1] * 0.8f;
                    if (s.p[1] < 1 && s.advance > 1) k = std::pow(k, float(s.advance));
                    const int q = int(k * 256);
                    for (int j = 0; j < bh; ++j) {
                        uint8_t* d = out + (size_t(y + j) * w_ + x) * 4;
                        const uint8_t* c = cur + (size_t(y + j) * w_ + x) * 4;
                        for (int i = 0; i < bw * 4; ++i) d[i] = uint8_t(c[i] + (((d[i] - c[i]) * q) >> 8));
                    }
                    continue;
                }
                // melt / bloom: add part of what the motion could not explain, like P-frame residuals
                const int r = s.cut ? 0 : int(s.p[1] * 256);
                const int rec = type == FxType::Melt ? int(s.p[3] * s.p[3] * 0.25f * 256 * s.advance) : 0;
                if (!r && !rec) continue;
                const Mv live = type == FxType::Bloom ? Mv{0, 0} : m;
                const int px = x + int(std::lround(live.x)), py = y + int(std::lround(live.y));
                for (int j = 0; j < bh; ++j) {
                    uint8_t* d = out + (size_t(y + j) * w_ + x) * 4;
                    const uint8_t* c = cur + (size_t(y + j) * w_ + x) * 4;
                    const uint8_t* pr = prev_.data() + size_t(std::clamp(py + j, 0, h_ - 1)) * w_ * 4;
                    const bool in = px >= 0 && px + bw <= w_;
                    for (int i = 0; i < bw; ++i, d += 4, c += 4) {
                        const uint8_t* q = pr + (in ? px + i : std::clamp(px + i, 0, w_ - 1)) * 4;
                        for (int k = 0; k < 3; ++k) {
                            int v = d[k] + (((c[k] - q[k]) * r) >> 8);
                            v = std::clamp(v, 0, 255);
                            v += ((c[k] - v) * std::min(rec, 256)) >> 8;
                            d[k] = uint8_t(v);
                        }
                    }
                }
            }
    });
    std::swap(held_, next_);
    std::memcpy(prev_.data(), cur, bytes);
    std::memcpy(io.rgba.data(), held_.data(), bytes);
}

}  // namespace sm
