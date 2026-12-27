#include "lyrics.h"
#include "embed_lyrics.h"
#include "platform.h"
#include <glad/gl.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <queue>
#include <thread>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "imstb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

extern "C" {
extern const unsigned char g_font_ttf[];
extern const unsigned int g_font_ttf_size;
}

namespace sm {

static constexpr int kEm = 84, kOver = 3;   // atlas pixels per em; extra detail while measuring distances

struct LyricFonts::Info {
    std::vector<uint8_t> own;
    stbtt_fontinfo f{};
    float em = 1;      // font units -> size-matched em
};

LyricFonts& LyricFonts::get() { static LyricFonts f; return f; }
LyricFonts::~LyricFonts() = default;

static bool setup(stbtt_fontinfo& f, const uint8_t* d, float& em) {
    const int off = stbtt_GetFontOffsetForIndex(d, 0);
    if (off < 0 || !stbtt_InitFont(&f, d, off)) return false;
    // Fonts disagree wildly about size: match the average of capital and small letter height.
    auto height = [&](int c) { int x0, y0, x1, y1; return stbtt_GetCodepointBox(&f, c, &x0, &y0, &x1, &y1) ? float(y1) : 0.0f; };
    float cap = height('H'), low = height('x');
    if (cap <= 0) cap = height('A');
    if (low <= 0) low = cap * 0.7f;
    if (cap <= 0) return false;
    em = 0.60f / (0.5f * cap + 0.5f * low * 1.35f);
    return true;
}

LyricFonts::LyricFonts() : px_(size_t(W) * H * 2, 0) {
    for (int i = 0; i < g_lyricFontCount; ++i) {
        auto n = std::make_unique<Info>();
        if (!setup(n->f, g_lyricFonts[i].data, n->em)) continue;
        info_.push_back(std::move(n));
        faces_.push_back({g_lyricFonts[i].name, g_lyricFonts[i].group, 1});
    }
    auto n = std::make_unique<Info>();
    setup(n->f, g_font_ttf, n->em);
    info_.push_back(std::move(n));
    faces_.push_back({"JetBrains Mono", "LOUD", 1});
    loadUserFonts();
}

int LyricFonts::find(const std::string& name) const {
    for (size_t i = 0; i < faces_.size(); ++i) if (faces_[i].name == name) return int(i);
    return 0;
}

bool LyricFonts::addFile(const std::string& path, std::string& name) {
    size_t k = path.find_last_of("/\\"), d = path.find_last_of('.');
    k = k == std::string::npos ? 0 : k + 1;
    name = path.substr(k, d == std::string::npos || d < k ? std::string::npos : d - k);
    for (char& c : name) if (c == '|') c = ' ';
    for (auto& f : faces_) if (f.name == name) return true;
    std::string data;
    if (!readTextFile(path, data) || data.size() < 1000) return false;
    auto n = std::make_unique<Info>();
    n->own.assign(data.begin(), data.end());
    if (!setup(n->f, n->own.data(), n->em)) return false;
    info_.push_back(std::move(n));
    faces_.push_back({name, "MY FONTS", 1});
    return true;
}

void LyricFonts::loadUserFonts() {
    const std::string dir = joinPath(configDir(), "fonts");
    std::string n;
    for (const char* e : {"ttf", "otf"}) for (auto& f : listFiles(dir, e)) addFile(joinPath(dir, f + "." + e), n);
}

float LyricFonts::advance(int face, uint32_t cp, uint32_t next) {
    const Info* f = info_[size_t(face)].get();
    if (!stbtt_FindGlyphIndex(&f->f, int(cp))) f = info_[size_t(g_lyricFontCount)].get();   // JetBrains Mono fills gaps
    int adv = 0, lsb = 0;
    stbtt_GetCodepointHMetrics(&f->f, int(cp), &adv, &lsb);
    if (next) adv += stbtt_GetCodepointKernAdvance(&f->f, int(cp), int(next));
    return float(adv) * f->em;
}

// Exact squared distance to the nearest zero, one line at a time (Felzenszwalb & Huttenlocher).
static void edt1(const float* f, float* d, int* at, int n, int stride, std::vector<int>& v, std::vector<float>& z) {
    int k = 0;
    v[0] = 0; z[0] = -FLT_MAX; z[1] = FLT_MAX;
    auto F = [&](int q) { return f[q * stride]; };
    for (int q = 1; q < n; ++q) {
        float s;
        for (;;) {
            const int p = v[size_t(k)];
            s = ((F(q) + float(q) * float(q)) - (F(p) + float(p) * float(p))) / float(2 * (q - p));
            if (s > z[size_t(k)] || k == 0) break;
            --k;
        }
        if (s <= z[size_t(k)]) { v[0] = q; k = 0; z[0] = -FLT_MAX; z[1] = FLT_MAX; continue; }
        ++k;
        v[size_t(k)] = q; z[size_t(k)] = s; z[size_t(k) + 1] = FLT_MAX;
    }
    k = 0;
    for (int q = 0; q < n; ++q) {
        while (z[size_t(k) + 1] < float(q)) ++k;
        const int p = v[size_t(k)];
        d[q] = float(q - p) * float(q - p) + F(p);
        at[q] = p;
    }
}
static std::vector<float> distanceTo(const std::vector<uint8_t>& ink, bool want, int w, int h) {
    std::vector<float> f(ink.size()), line(size_t(std::max(w, h)));
    for (size_t i = 0; i < ink.size(); ++i) f[i] = (ink[i] > 127) == want ? 0.0f : 1e12f;
    std::vector<int> v(size_t(std::max(w, h)) + 2), at(v.size());
    std::vector<float> z(v.size() + 1);
    for (int x = 0; x < w; ++x) { edt1(&f[size_t(x)], line.data(), at.data(), h, w, v, z); for (int y = 0; y < h; ++y) f[size_t(y) * w + x] = line[size_t(y)]; }
    for (int y = 0; y < h; ++y) { edt1(&f[size_t(y) * w], line.data(), at.data(), w, 1, v, z); std::copy_n(line.begin(), w, &f[size_t(y) * w]); }
    for (float& q : f) q = std::sqrt(q);
    return f;
}

void LyricFonts::beginFrame() {
    if (!full_) return;
    shapes_.clear();
    std::fill(px_.begin(), px_.end(), uint8_t(0));
    cx_ = cy_ = 2; row_ = 0; full_ = false; ++ver_;
}

const LyricFonts::Shape& LyricFonts::shape(int face, uint32_t cp) {
    auto key = std::make_pair(face, cp);
    auto it = shapes_.find(key);
    if (it != shapes_.end()) return it->second;
    Shape& s = shapes_[key];
    s = Shape{{0, 0, 0, 0}, {0, 0, 0, 0}, false};
    const Info* f = info_[size_t(face)].get();
    if (!stbtt_FindGlyphIndex(&f->f, int(cp))) f = info_[size_t(g_lyricFontCount)].get();
    const float sc = f->em * kEm;
    int x0, y0, x1, y1;
    stbtt_GetCodepointBitmapBox(&f->f, int(cp), sc, sc, &x0, &y0, &x1, &y1);
    if (x1 <= x0 || y1 <= y0) return s;
    const int pad = int(kLySpread * kEm) + 1, w = x1 - x0 + pad * 2, h = y1 - y0 + pad * 2;
    if (w > W / 2 || h > H / 4) return s;
    if (cx_ + w + 2 > W) { cx_ = 2; cy_ += row_ + 2; row_ = 0; }
    if (cy_ + h + 2 > H) { full_ = true; return s; }   // drawn next frame, after beginFrame() clears it

    const int bw = w * kOver, bh = h * kOver;
    std::vector<uint8_t> big(size_t(bw) * bh, 0);
    int gx0, gy0, gx1, gy1;
    stbtt_GetCodepointBitmapBox(&f->f, int(cp), sc * kOver, sc * kOver, &gx0, &gy0, &gx1, &gy1);
    const int ox = gx0 - x0 * kOver + pad * kOver, oy = gy0 - y0 * kOver + pad * kOver;
    if (ox < 0 || oy < 0 || ox + gx1 - gx0 > bw || oy + gy1 - gy0 > bh) return s;
    stbtt_MakeCodepointBitmap(&f->f, &big[size_t(oy) * bw + ox], gx1 - gx0, gy1 - gy0, bw, sc * kOver, sc * kOver, int(cp));
    const std::vector<float> out = distanceTo(big, true, bw, bh), in = distanceTo(big, false, bw, bh);

    // pen order: walk through the ink from the left end, stroke by stroke
    std::vector<uint8_t> ink(size_t(w) * h, 0);
    std::vector<float> dist(size_t(w) * h, -1), sd(size_t(w) * h);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        float v = 0; int cnt = 0;
        for (int j = 0; j < kOver; ++j) for (int i = 0; i < kOver; ++i) {
            const size_t k = size_t(y * kOver + j) * bw + size_t(x * kOver + i);
            v += big[k] > 127 ? in[k] - 0.5f : 0.5f - out[k];
            cnt += big[k] > 127;
        }
        sd[size_t(y) * w + x] = v / (kOver * kOver * kOver);
        ink[size_t(y) * w + x] = cnt >= 2;
    }
    using QE = std::pair<float, int>;
    float base = 0;
    for (;;) {
        int st = -1;
        float bestS = 1e9f;   // next stroke: leftmost, preferring the top
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
            const int k = y * w + x;
            if (ink[size_t(k)] && dist[size_t(k)] < 0) { const float q = float(x) + 0.35f * float(y); if (q < bestS) { bestS = q; st = k; } }
        }
        if (st < 0) break;
        std::priority_queue<QE, std::vector<QE>, std::greater<QE>> pq;
        std::vector<float> tmp(size_t(w) * h, 1e9f);
        tmp[size_t(st)] = 0;
        pq.push({0, st});
        float far = 0;
        while (!pq.empty()) {
            const QE e = pq.top();
            pq.pop();
            if (e.first > tmp[size_t(e.second)]) continue;
            dist[size_t(e.second)] = base + e.first;
            far = std::max(far, e.first);
            const int x = e.second % w, y = e.second / w;
            for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
                const int nx = x + i, ny = y + j, k = ny * w + nx;
                if ((!i && !j) || nx < 0 || ny < 0 || nx >= w || ny >= h || !ink[size_t(k)]) continue;
                const float c = e.first + (i && j ? 1.4142f : 1.0f);
                if (c < tmp[size_t(k)]) { tmp[size_t(k)] = c; pq.push({c, k}); }
            }
        }
        base += far + 3;
    }
    // spots outside the ink take the order of the nearest stroke, so glow appears with the pen
    std::vector<float> near(size_t(w) * h, 1e9f);
    std::priority_queue<QE, std::vector<QE>, std::greater<QE>> pq;
    for (int k = 0; k < w * h; ++k) if (ink[size_t(k)]) { near[size_t(k)] = 0; pq.push({0, k}); }
    while (!pq.empty()) {
        const QE e = pq.top();
        pq.pop();
        if (e.first > near[size_t(e.second)]) continue;
        const int x = e.second % w, y = e.second / w;
        for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
            const int nx = x + i, ny = y + j, k = ny * w + nx;
            if ((!i && !j) || nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
            const float c = e.first + (i && j ? 1.4142f : 1.0f);
            if (c < near[size_t(k)]) { near[size_t(k)] = c; dist[size_t(k)] = dist[size_t(e.second)]; pq.push({c, k}); }
        }
    }
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const size_t k = size_t(y) * w + x, o = (size_t(cy_ + y) * W + size_t(cx_ + x)) * 2;
        px_[o] = uint8_t(std::clamp(127.5f + 127.5f * sd[k] / (kLySpread * kEm), 0.0f, 255.0f));
        px_[o + 1] = uint8_t(std::clamp(255.0f * dist[k] / std::max(1.0f, base - 3), 0.0f, 255.0f));
    }
    const float e = 1.0f / kEm;
    s.b[0] = (float(x0 - pad) + 0.5f) * e; s.b[1] = (float(y0 - pad) + 0.5f) * e;
    s.b[2] = (float(x1 + pad) - 0.5f) * e; s.b[3] = (float(y1 + pad) - 0.5f) * e;
    s.uv[2] = float(kEm) / W; s.uv[3] = float(kEm) / H;
    s.uv[0] = float(cx_ - (x0 - pad)) / W; s.uv[1] = float(cy_ - (y0 - pad)) / H;
    s.ink = true;
    cx_ += w + 2;
    row_ = std::max(row_, h);
    ++ver_;
    return s;
}

// ---------------------------------------------------------------------------
// Timing
void sylTimes(const Project& p, const Clip& c, std::vector<double>& on, std::vector<double>& off) {
    const LyricStyle& s = p.styles[size_t(c.style)];
    const double z = c.start - c.in;
    const double div = s.grid == 0 ? 2 : s.grid == 1 ? 3 : 4;
    const size_t n = c.syl.size();
    on.resize(n); off.resize(n);
    for (size_t i = 0; i < n; ++i) {
        double t = z + c.syl[i].t;
        if (s.beatLock > 0) {
            const double b = p.beatAt(c, t), g = std::floor(b * div + 0.5) / div;
            t += (p.beatTime(c, g) - t) * s.beatLock;
        }
        if (i) t = std::max(t, on[i - 1] + 0.02);
        on[i] = t;
    }
    for (size_t i = 0; i < n; ++i) {
        const double raw = on[i] + c.syl[i].dur;
        off[i] = i + 1 < n ? std::min(raw + 0.05, std::max(on[i + 1], on[i] + 0.04)) : raw;
    }
}

const char* const kPalettes[] = {"Neon", "Fire", "Ice", "Gold", "Candy", "Toxic"};
const int kPaletteCount = 6;
const float* rhymeColor(int pal, int g) {
    static const float c[6][8][3] = {
        {{1, .18f, .62f}, {.1f, .9f, 1}, {1, .85f, .1f}, {.45f, 1, .3f}, {.65f, .35f, 1}, {1, .45f, .12f}, {.2f, .5f, 1}, {1, .4f, .9f}},
        {{1, .25f, .05f}, {1, .7f, .1f}, {1, .1f, .25f}, {1, .5f, .0f}, {1, .9f, .4f}, {.9f, .15f, .0f}, {1, .35f, .35f}, {1, .6f, .25f}},
        {{.3f, .8f, 1}, {.75f, .95f, 1}, {.25f, .5f, 1}, {.4f, 1, .95f}, {.6f, .65f, 1}, {.1f, .7f, .9f}, {.8f, .8f, 1}, {.2f, .9f, .8f}},
        {{1, .82f, .3f}, {1, .95f, .7f}, {.95f, .6f, .2f}, {1, .75f, .5f}, {.9f, .8f, .45f}, {1, .68f, .1f}, {.85f, .55f, .3f}, {1, .9f, .5f}},
        {{1, .45f, .7f}, {.5f, .85f, 1}, {1, .9f, .5f}, {.7f, 1, .75f}, {.8f, .6f, 1}, {1, .65f, .5f}, {.55f, .7f, 1}, {1, .55f, .9f}},
        {{.5f, 1, .1f}, {.85f, 1, .1f}, {.1f, 1, .55f}, {.75f, .2f, 1}, {.3f, .9f, .3f}, {1, 1, .3f}, {.1f, .9f, .85f}, {.6f, .5f, 1}}};
    return c[std::clamp(pal, 0, 5)][((g % 8) + 8) % 8];
}

static float h1(uint32_t a, uint32_t b, uint32_t c) { return hash3(a * 7919u + 13u, b * 104729u + 7u, c * 31u + 3u); }
static float ease(float x) { x = std::clamp(x, 0.0f, 1.0f); return 1 - (1 - x) * (1 - x) * (1 - x); }
static float backOut(float x) { x = std::clamp(x, 0.0f, 1.0f) - 1; return 1 + 2.7f * x * x * x + 1.7f * x * x; }

static std::vector<uint32_t> codepoints(const std::string& s, bool upper) {
    std::vector<uint32_t> o;
    for (size_t i = 0; i < s.size();) {
        const uint8_t c = uint8_t(s[i]);
        const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        uint32_t v = n == 1 ? c : c & (0xFF >> (n + 1));
        for (int k = 1; k < n && i + size_t(k) < s.size(); ++k) v = v << 6 | (uint8_t(s[i + size_t(k)]) & 63);
        i += size_t(n);
        if (upper) { if (v < 0x80) v = uint32_t(std::toupper(int(v))); else if ((v >= 0xE0 && v <= 0xFE && v != 0xF7)) v -= 32; }
        if (v == 0x2019) v = '\'';
        o.push_back(v);
    }
    return o;
}

struct Piece {                   // one syllable
    std::vector<uint32_t> cp;
    size_t syl;
    float x = 0, w = 0;          // within its word, em, base font
};
struct Word {
    std::vector<Piece> p;
    float w = 0, x = 0, y = 0, size = 1, rot = 0;   // em width; center in px; px per em
    bool key = false;
};

static float measure(LyricFonts& F, int face, const std::vector<uint32_t>& cp, uint32_t next) {
    float w = 0;
    for (size_t i = 0; i < cp.size(); ++i) w += F.advance(face, cp[i], i + 1 < cp.size() ? cp[i + 1] : next);
    return w;
}

static void placeWords(std::vector<Word>& ws, const LyricStyle& s, const std::vector<double>& on, double t, uint32_t seed, float W, float H) {
    const float boxW = W * s.width, base = std::min(W, H) * 0.17f * s.size, space = 0.26f;
    const LyLayout lay = LyLayout(s.layout);
    if (lay == LyLayout::Word) {
        int cur = -1;
        for (size_t i = 0; i < ws.size(); ++i) if (on[ws[i].p[0].syl] <= t) cur = int(i);
        for (size_t i = 0; i < ws.size(); ++i) {
            Word& w = ws[i];
            w.size = int(i) == cur ? std::min(base * 2.4f * (w.key ? 1.0f + 0.4f * s.key : 1.0f), boxW / std::max(0.3f, w.w)) : 0;
        }
        return;
    }
    if (lay == LyLayout::Scatter) {
        const int n = int(ws.size()), cols = W > H ? std::min(4, std::max(2, (n + 2) / 3)) : 2, rows = std::max(1, (n + cols - 1) / cols);
        std::vector<int> cell(size_t(cols * rows));
        for (size_t i = 0; i < cell.size(); ++i) cell[i] = int(i);
        for (size_t i = cell.size(); i > 1; --i) std::swap(cell[i - 1], cell[size_t(h1(seed, uint32_t(i), 5) * float(i))]);
        const float cw = boxW / float(cols), ch = std::min(H * 0.8f / float(rows), base * 2.6f);
        for (int i = 0; i < n; ++i) {
            Word& w = ws[size_t(i)];
            const int c = cell[size_t(i)];
            const float sz = base * (1.2f + 1.1f * h1(seed, uint32_t(i), 9) * s.scatter) * (w.key ? 1 + 0.6f * s.key : 1);
            w.size = std::min({sz, cw * 1.15f / std::max(0.3f, w.w), ch * 1.1f});
            w.x = (float(c % cols) + 0.5f - float(cols) * 0.5f) * cw + (h1(seed, uint32_t(i), 1) - 0.5f) * std::max(0.0f, cw - w.w * w.size) * s.scatter;
            w.y = (float(c / cols) + 0.5f - float(rows) * 0.5f) * ch + (h1(seed, uint32_t(i), 2) - 0.5f) * ch * 0.4f * s.scatter;
            w.rot = (h1(seed, uint32_t(i), 3) - 0.5f) * 0.7f * s.scatter;
        }
        return;
    }
    // stack / line: break into rows
    const bool stack = lay == LyLayout::Stack;
    float total = 0;
    for (auto& w : ws) total += w.w + space;
    const float target = stack ? std::max(3.2f, total / std::max(1.0f, std::floor(std::sqrt(total / (W > H ? 3.6f : 2.0f)) + 0.5f)))
                               : boxW / base;
    std::vector<std::vector<size_t>> rows(1);
    float rw = 0;
    for (size_t i = 0; i < ws.size(); ++i) {
        const float ww = ws[i].w;
        const bool alone = stack && ws[i].key && s.key > 0.35f;
        if (!rows.back().empty() && (alone || rw + space + ww > target * (stack ? 1.18f : 1.0f))) { rows.emplace_back(); rw = 0; }
        rows.back().push_back(i);
        rw += ww + space;
        if (alone && i + 1 < ws.size()) { rows.emplace_back(); rw = 0; }
    }
    std::vector<float> sz, hgt;
    float all = 0;
    for (auto& r : rows) {
        float w = -space;
        bool key = false;
        for (size_t i : r) { w += ws[i].w + space; key |= ws[i].key; }
        const float cap = base * (key ? 1.75f + 0.9f * s.key : 1.75f);
        sz.push_back(stack ? std::min(cap, boxW / std::max(0.4f, w)) : std::min(base, boxW / std::max(0.4f, w)));
        hgt.push_back(sz.back() * 0.92f * s.spacing);
        all += hgt.back();
    }
    const float k = std::min(1.0f, H * 0.80f / std::max(1.0f, all));
    float y = -all * k * 0.5f;
    for (size_t r = 0; r < rows.size(); ++r) {
        const float z = sz[r] * k;
        float w = -space;
        for (size_t i : rows[r]) w += ws[i].w + space;
        float x = -w * z * 0.5f;
        for (size_t i : rows[r]) {
            ws[i].size = z;
            ws[i].x = x + ws[i].w * z * 0.5f;
            ws[i].y = y + hgt[r] * k * 0.5f;
            x += (ws[i].w + space) * z;
        }
        y += hgt[r] * k;
    }
}

static void buildCaption(const Project& pr, const Clip& c, double t, int W, int H, LyBatch& b) {
    LyricFonts& F = LyricFonts::get();
    const LyricStyle& s = pr.styles[size_t(c.style)];
    std::vector<double> on, off;
    sylTimes(pr, c, on, off);
    const int baseFace = F.find(s.font);
    std::vector<int> pool;
    if (s.swap) {
        std::string n;
        for (char ch : s.swaps + "|") { if (ch != '|') { n += ch; continue; } if (!n.empty()) { const int f = F.find(n); if (F.faces()[size_t(f)].name == n) pool.push_back(f); } n.clear(); }
    }
    std::vector<Word> ws;
    int sung = 0;
    for (size_t i = 0; i < c.syl.size(); ++i) {
        if (on[i] < c.start - 0.12 || on[i] >= c.end()) continue;   // cut off by a split or trim
        if (c.syl[i].word || ws.empty()) ws.emplace_back();
        Piece p;
        p.cp = codepoints(c.syl[i].text, s.upper);
        p.syl = i;
        ws.back().p.push_back(p);
        ws.back().key |= c.syl[i].key;
        if (on[i] <= t) sung = int(i) + 1;
    }
    if (ws.empty()) return;
    for (auto& w : ws)
        for (size_t k = 0; k < w.p.size(); ++k) {
            w.p[k].x = w.w;
            w.p[k].w = measure(F, baseFace, w.p[k].cp, k + 1 < w.p.size() && !w.p[k + 1].cp.empty() ? w.p[k + 1].cp[0] : 0);
            w.w += w.p[k].w;
        }
    const uint32_t seed = uint32_t(c.id);
    placeWords(ws, s, on, t, seed, float(W), float(H));

    const double beat = pr.beatAt(c, t);
    const float bp = float(beat - std::floor(beat)), beatEnv = std::exp(-bp * 5.0f);
    const float clipFade = c.fade(t) * c.opacity;
    // leaving
    const float left = float(c.end() - t);
    const LyOut outK = LyOut(s.out);
    const float outP = s.outTime > 0.001f && outK != LyOut::Cut ? std::clamp(1 - left / std::min(s.outTime, float(c.dur) * 0.6f), 0.0f, 1.0f) : 0;
    // hits shake the whole block
    float hit = 0;
    for (size_t i = 0; i < on.size(); ++i) if (on[i] <= t) hit = std::max(hit, float(std::exp(-(t - on[i]) * 14)) * (c.syl[i].key ? 1.5f : c.syl[i].word ? 0.8f : 0.5f));
    const uint32_t shakeN = uint32_t(std::floor(t * 30));
    const float sh = s.shake * hit * float(std::min(W, H)) * 0.035f;
    const float cx = W * (0.5f + s.x * 0.5f + c.x * 0.5f) + (h1(shakeN, seed, 1) - 0.5f) * sh, cy = H * (0.5f + s.y * 0.5f + c.y * 0.5f) + (h1(shakeN, seed, 2) - 0.5f) * sh;
    const float big = (1 + s.bounce * 0.16f * beatEnv) * c.scale;
    const float ba = s.angle * 0.0174533f + s.bounce * 0.02f * beatEnv * (int(std::floor(beat)) % 2 ? 1 : -1);
    const float bc = std::cos(ba), bs = std::sin(ba);

    std::vector<LyGlyph> ghosts;
    for (size_t wi = 0; wi < ws.size(); ++wi) {
        const Word& w = ws[wi];
        if (w.size <= 0) continue;
        for (size_t pi = 0; pi < w.p.size(); ++pi) {
            const Piece& p = w.p[pi];
            const size_t si = p.syl;
            const Syl& y = c.syl[si];
            const bool line = s.layout == int(LyLayout::Line);
            const float since = float(t - on[si]);
            if (since < 0 && !line) continue;
            const bool wait = since < 0;
            // ---- which font right now? ----
            const uint32_t unit = s.swapUnit ? uint32_t(wi) : uint32_t(si);
            int f0 = baseFace, f1 = baseFace;
            float mixK = 0;
            if (!pool.empty() && s.swapAmount > 0 && !wait) {
                double tick, len, into;   // seconds
                if (s.swapRate == 0) { tick = sung; into = sung > 0 ? t - on[size_t(sung) - 1] : 0; len = 0.2; }
                else {
                    const double per = s.swapRate == 1 ? 0.5 : s.swapRate == 2 ? 1 : 2;
                    tick = std::floor(beat / per);
                    len = std::max(0.05, pr.beatTime(c, (tick + 1) * per) - pr.beatTime(c, tick * per));
                    into = t - pr.beatTime(c, tick * per);
                }
                auto pick = [&](double k) {
                    const uint32_t q = uint32_t(int64_t(k) + 100000);
                    if (h1(unit, q, seed) >= s.swapAmount) return baseFace;
                    return pool[size_t(h1(unit + 77, q, seed) * float(pool.size())) % pool.size()];
                };
                f1 = pick(tick);
                f0 = pick(tick - 1);
                const float m = s.morph * float(std::min(0.45, len * 0.9));
                mixK = m > 0.005f ? ease(std::clamp(float(into) / m, 0.0f, 1.0f)) : 1;
                if (f0 == f1) mixK = 0;
            }
            // ---- how it enters ----
            int in = s.in;
            if (in == int(LyIn::Random)) in = 1 + int(h1(seed, unit, 21) * 7) % 7;
            const float pIn = s.inTime > 0.001f ? std::clamp(since / s.inTime, 0.0f, 1.0f) : 1;
            float sc = 1, dx = 0, dy = 0, rot = 0, skew = 0, alpha = 1, drip = s.ink ? s.drip : 0, weight = 0, reveal = 1;
            if (!wait) switch (LyIn(in)) {
                case LyIn::Pop: sc = 0.35f + 0.65f * backOut(pIn); alpha = std::min(1.0f, pIn * 3); break;
                case LyIn::Slam: sc = 1 + 1.9f * (1 - ease(pIn)); alpha = std::min(1.0f, pIn * 2.5f); break;
                case LyIn::Drop: { const float q = 1 - pIn; dy = -0.9f * q * q + 0.10f * std::sin(pIn * 6.2831853f) * q; alpha = std::min(1.0f, pIn * 3); } break;
                case LyIn::Rise: dy = 0.55f * (1 - ease(pIn)); alpha = ease(pIn); break;
                case LyIn::Spin: rot = (1 - ease(pIn)) * (h1(seed, unit, 4) > 0.5f ? 2.4f : -2.4f); sc = 0.3f + 0.7f * ease(pIn); alpha = std::min(1.0f, pIn * 3); break;
                case LyIn::Whip: { const float q = 1 - ease(pIn), d = wi % 2 ? 1.0f : -1.0f; dx = d * 3.2f * q; skew = d * 0.9f * q; alpha = std::min(1.0f, pIn * 4); } break;
                case LyIn::Flicker: alpha = pIn >= 1 || h1(uint32_t(t * 30), unit, 6) > 0.45f - 0.4f * pIn ? 1.0f : 0.12f; break;
                default: break;
            }
            const float sylHit = wait ? 0 : std::exp(-since * 9), held = !wait && t < off[si] ? 1.0f : 0.0f;
            rot += (h1(seed, uint32_t(wi), 31) - 0.5f) * 0.22f * s.tilt;
            dy += (h1(seed, uint32_t(wi), 32) - 0.5f) * 0.12f * s.tilt + s.wave * 0.10f * std::sin(float(t) * 5 + float(si) * 0.7f);
            sc *= 1 + s.bounce * 0.12f * sylHit;
            if (s.ink) weight += s.weight * 0.05f + s.swell * (0.026f * sylHit + 0.014f * beatEnv + 0.010f * held);
            // ---- color ----
            float col[3] = {s.col[0], s.col[1], s.col[2]}, gl[4] = {s.glowCol[0], s.glowCol[1], s.glowCol[2], s.glow * (0.8f + 0.8f * sylHit + 0.3f * beatEnv)};
            float flash = 0.25f * sylHit;
            if (y.rhyme >= 0 && s.rhyme > 0 && !wait) {
                const float hold = std::max(0.05f, s.rhymeHold);
                float fl = std::exp(-since / hold);
                if (s.rhymeEcho) for (size_t q = 0; q < on.size(); ++q) if (q != si && c.syl[q].rhyme == y.rhyme && on[q] <= t && on[q] > on[si]) fl = std::max(fl, float(std::exp(-(t - on[q]) / hold)) * 0.85f);
                const float* rc = rhymeColor(s.palette, y.rhyme);
                const float k = std::clamp(s.rhymeTint * (0.55f + 0.45f * fl), 0.0f, 1.0f), ga = s.rhyme * (0.45f + 1.25f * fl), sum = ga + gl[3] + 1e-4f;
                for (int q = 0; q < 3; ++q) { col[q] += (rc[q] - col[q]) * k; gl[q] = (gl[q] * gl[3] + rc[q] * ga) / sum; }
                gl[3] = sum;
                flash = std::max(flash * 0.6f, 0.9f * std::exp(-since * 7) * fl * std::min(1.0f, s.rhyme));
                weight += 0.007f * fl * s.rhyme;
            }
            if (wait) { alpha = 0.32f; gl[3] *= 0.2f; }
            // ---- how it leaves ----
            if (outP > 0) switch (outK) {
                case LyOut::Fade: alpha *= 1 - outP; break;
                case LyOut::Explode: alpha *= 1 - outP * outP; break;
                case LyOut::Fall: dy += 2.6f * outP * outP * (0.6f + h1(seed, unit, 41)); rot += outP * (h1(seed, unit, 42) - 0.5f) * 2; alpha *= 1 - outP * outP * outP; break;
                case LyOut::Melt: drip = std::max(drip, 1.0f) * (1 + outP); weight -= 0.10f * outP; dy += 0.25f * outP * outP; alpha *= 1 - outP * outP; break;
                case LyOut::Unwrite: reveal = 1 - outP; break;
                default: break;
            }
            alpha *= clipFade;
            if (alpha <= 0.003f) continue;

            // ---- lay the letters out in both fonts ----
            struct Lt { float x; };
            auto layout = [&](int face, std::vector<float>& xs, float& fit) {
                float cur = 0;
                xs.clear();
                for (size_t i = 0; i < p.cp.size(); ++i) { xs.push_back(cur); cur += F.advance(face, p.cp[i], i + 1 < p.cp.size() ? p.cp[i + 1] : 0); }
                fit = face == baseFace ? 1 : std::min(1.12f, p.w * 1.04f / std::max(0.05f, cur));
                const float lead = (p.w - cur * fit) * 0.5f;
                for (float& x : xs) x = x * fit + (face == baseFace ? 0 : lead);
            };
            std::vector<float> xa, xb;
            float fa = 1, fb = 1;
            layout(f0, xa, fa);
            if (mixK > 0) layout(f1, xb, fb); else { xb = xa; fb = fa; }
            const float z = w.size * big, pcx = p.x + p.w * 0.5f - w.w * 0.5f, pcy = 0;   // syllable center in the word, em
            const float cr = std::cos(rot), sr = std::sin(rot), wr = std::cos(w.rot), wsn = std::sin(w.rot);
            const float penT = s.write && !wait ? since / std::max(0.02f, float(std::max(0.06, off[si] - on[si])) / std::max(0.1f, s.penSpeed)) : 9;
            for (size_t i = 0; i < p.cp.size(); ++i) {
                const LyricFonts::Shape &A = F.shape(f0, p.cp[i]), &B = mixK > 0 ? F.shape(f1, p.cp[i]) : A;
                if (!A.ink && !B.ink) continue;
                LyGlyph g{};
                const float fit = fa + (fb - fa) * mixK, lx = xa[i] + (xb[i] - xa[i]) * mixK;
                // letter origin relative to the syllable center; baseline sits below the middle
                float gx = lx - p.w * 0.5f, gy = 0.27f, gRot = 0;
                float ex = 0, ey = 0;
                if (outP > 0 && outK == LyOut::Explode) {
                    const float an = h1(seed, uint32_t(si * 17 + i), 51) * 6.2831853f, r = outP * (1.5f + 3.5f * h1(seed, uint32_t(si * 17 + i), 52));
                    ex = std::cos(an) * r; ey = std::sin(an) * r; gRot = outP * (h1(seed, uint32_t(si * 17 + i), 53) - 0.5f) * 9;
                }
                const float k = sc * fit;
                const float gc = std::cos(gRot), gs = std::sin(gRot);
                // em -> syllable space -> word -> block -> screen
                auto M = [&](float x, float yy, bool pt, float& X, float& Y) {
                    float ax = (gc * x - gs * yy) * k, ay = (gs * x + gc * yy) * k;
                    if (pt) { ax += gx * sc + ex; ay += gy * sc + ey; }
                    ax += skew * -ay;
                    float bx = cr * ax - sr * ay, by = sr * ax + cr * ay;
                    if (pt) { bx += pcx + dx; by += pcy + dy; }
                    float dxw = (wr * bx - wsn * by) * z, dyw = (wsn * bx + wr * by) * z;
                    if (pt) { dxw += w.x * big; dyw += w.y * big; }
                    X = bc * dxw - bs * dyw + (pt ? cx : 0);
                    Y = bs * dxw + bc * dyw + (pt ? cy : 0);
                };
                M(0, 0, true, g.ox, g.oy);
                M(1, 0, false, g.ux, g.uy);
                M(0, 1, false, g.vx, g.vy);
                std::copy_n(A.uv, 4, g.A); std::copy_n(A.b, 4, g.Ab); std::copy_n(B.uv, 4, g.B); std::copy_n(B.b, 4, g.Bb);
                g.box[0] = std::min(A.b[0], B.b[0]); g.box[1] = std::min(A.b[1], B.b[1]);
                g.box[2] = std::max(A.b[2], B.b[2]); g.box[3] = std::max(A.b[3], B.b[3]);
                if (!A.ink) std::copy_n(B.b, 4, g.box);
                if (!B.ink) std::copy_n(A.b, 4, g.box);
                g.box[3] += drip > 0 ? std::max(0.0f, drip * 0.62f - 0.2f) : 0;
                if (s.fill == int(LyFill::Fire)) { g.box[1] -= 0.25f; g.box[0] -= 0.05f; g.box[2] += 0.05f; }
                std::copy_n(col, 3, g.col); g.col[3] = alpha;
                std::copy_n(gl, 4, g.glow);
                const float seedG = h1(seed, uint32_t(si), uint32_t(i) + 61);
                float rv = reveal;
                if (penT < 1.2f) rv = std::min(rv, std::clamp(penT * float(p.cp.size()) * 1.05f - float(i), 0.0f, 1.0f));
                if (rv <= 0) continue;
                g.P[0] = weight; g.P[1] = rv; g.P[2] = mixK; g.P[3] = seedG;
                g.Q[0] = std::sqrt(std::fabs(g.ux * g.vy - g.uy * g.vx)); g.Q[1] = drip; g.Q[2] = s.ink ? s.wobble * (1 + sylHit) : 0; g.Q[3] = flash;
                if (g.Q[0] < 0.5f) continue;
                const float split = s.split * (0.09f * sylHit + 0.03f * beatEnv) * g.Q[0];
                if (split > 0.7f) for (int e = 0; e < 2; ++e) {
                    LyGlyph q = g;
                    q.ox += e ? split : -split;
                    q.col[0] = e ? 0.05f : 1; q.col[1] = e ? 0.9f : 0.1f; q.col[2] = e ? 1 : 0.35f; q.col[3] = alpha * 0.75f;
                    q.glow[3] = 0; q.Q[3] = 0;
                    ghosts.push_back(q);
                }
                b.g.push_back(g);
            }
        }
    }
    b.time = float(std::fmod(t, 1000.0));
    b.outline = s.outline * 0.09f;
    std::copy_n(s.outCol, 3, b.outCol); std::copy_n(s.col2, 3, b.col2);
    b.nib = s.ink ? s.nib : 0;
    b.nibX = std::cos(s.nibAngle * 0.0174533f); b.nibY = std::sin(s.nibAngle * 0.0174533f);
    b.glowR = s.glowRadius; b.pen = s.write ? s.penGlow : 0; b.fill = s.fill; b.under = s.under;
    if (!ghosts.empty()) b.g.insert(b.g.begin(), ghosts.begin(), ghosts.end());
}

void buildLyrics(const Project& p, double t, int w, int h, std::vector<LyBatch>& out) {
    out.clear();
    bool any = false;
    for (int i = int(p.tracks.size()) - 1; i >= 0; --i) {
        const Track& tr = p.tracks[size_t(i)];
        if (tr.kind != TrackKind::Lyrics || tr.hidden) continue;
        for (auto& c : tr.clips) {
            if (!c.caption() || c.off || !c.covers(t)) continue;
            if (const Clip* o = c.owner ? p.find(c.owner) : nullptr) if (t < o->start - 0.1 || t > o->end() + 0.1) continue;   // that part of the song was trimmed off
            if (!any) { LyricFonts::get().beginFrame(); any = true; }
            LyBatch b{};
            buildCaption(p, c, t, w, h, b);
            if (!b.g.empty()) out.push_back(std::move(b));
        }
    }
}

// ---------------------------------------------------------------------------
// The shader, compiled twice: as C++ here and as GLSL below.
namespace lyc {
struct vec2 { float x, y; vec2(float a, float b) : x(a), y(b) {} };
struct vec3 { float x, y, z; vec3(float a, float b, float c) : x(a), y(b), z(c) {} };
struct vec4 { float x, y, z, w; vec4(float a, float b, float c, float d) : x(a), y(b), z(c), w(d) {} };
static inline float fract(float x) { return x - std::floor(x); }
static inline float floor(float x) { return std::floor(x); }
static inline float mix(float a, float b, float k) { return a + (b - a) * k; }
static inline float clamp(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float smoothstep(float a, float b, float x) { x = clamp((x - a) / (b - a), 0, 1); return x * x * (3 - 2 * x); }
static inline float max(float a, float b) { return a > b ? a : b; }
static inline float min(float a, float b) { return a < b ? a : b; }
static inline float exp(float x) { return std::exp(x); }
static inline float sin(float x) { return std::sin(x); }
static inline float abs(float x) { return std::fabs(x); }
static inline float sqrt(float x) { return std::sqrt(x); }
struct Shader {
    float uTime = 0, uNib = 0, uNibX = 0, uNibY = 0, uGlowR = 0, uOutline = 0, uOutR = 0, uOutG = 0, uOutB = 0, uC2R = 0, uC2G = 0, uC2B = 0, uPen = 0;
    int uPass = 0, uFill = 0;
    const uint8_t* tex = nullptr;
    int tw = 1, th = 1;
    vec2 lyTex(vec2 uv) const {
        const float x = uv.x * float(tw) - 0.5f, y = uv.y * float(th) - 0.5f;
        const int xi = int(x), yi = int(y);
        const float fx = x - float(xi), fy = y - float(yi);
        const uint8_t* a = tex + (size_t(std::clamp(yi, 0, th - 2)) * size_t(tw) + size_t(std::clamp(xi, 0, tw - 2))) * 2;
        const uint8_t* b = a + size_t(tw) * 2;
        auto s = [&](int c) { return ((a[c] * (1 - fx) + a[c + 2] * fx) * (1 - fy) + (b[c] * (1 - fx) + b[c + 2] * fx) * fy) / 255.0f; };
        return vec2(s(0), s(1));
    }
#define LY_SPREAD float(kLySpread)
#define LY_CODE(...) __VA_ARGS__
#include "lyric_shade.inl"
#undef LY_CODE
#undef LY_SPREAD
};
}  // namespace lyc

#define LY_STR2(...) #__VA_ARGS__
#define LY_CODE(...) LY_STR2(__VA_ARGS__)
static const char* const kLyGlsl =
#include "lyric_shade.inl"
    ;
#undef LY_CODE

template <class F> static void forPasses(const std::vector<LyBatch>& bs, bool under, F f) {
    for (auto& b : bs) if (b.under == under) for (int pass = 0; pass < 2; ++pass) f(b, pass);
}

void drawLyricsCpu(const std::vector<LyBatch>& bs, bool under, uint8_t* rgba, int W, int H, bool bottomUp) {
    LyricFonts& F = LyricFonts::get();
    forPasses(bs, under, [&](const LyBatch& b, int pass) {
        lyc::Shader s;
        s.uTime = b.time; s.uNib = b.nib; s.uNibX = b.nibX; s.uNibY = b.nibY; s.uGlowR = b.glowR; s.uOutline = b.outline;
        s.uOutR = b.outCol[0]; s.uOutG = b.outCol[1]; s.uOutB = b.outCol[2]; s.uC2R = b.col2[0]; s.uC2G = b.col2[1]; s.uC2B = b.col2[2];
        s.uPen = b.pen; s.uPass = pass; s.uFill = b.fill;
        s.tex = F.atlas().data(); s.tw = F.atlasW(); s.th = F.atlasH();
        const int nt = std::clamp(int(std::thread::hardware_concurrency()), 1, 4);
        auto band = [&](int ya, int yb) {
            for (auto& g : b.g) {
                const float det = g.ux * g.vy - g.uy * g.vx;
                if (std::fabs(det) < 1e-4f) continue;
                float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
                for (int k = 0; k < 4; ++k) {
                    const float ex = g.box[k & 1 ? 2 : 0], ey = g.box[k & 2 ? 3 : 1], X = g.ox + ex * g.ux + ey * g.vx, Y = g.oy + ex * g.uy + ey * g.vy;
                    x0 = std::min(x0, X); x1 = std::max(x1, X); y0 = std::min(y0, Y); y1 = std::max(y1, Y);
                }
                auto v4 = [](const float* q) { return lyc::vec4(q[0], q[1], q[2], q[3]); };
                const lyc::vec4 A = v4(g.A), Ab = v4(g.Ab), B = v4(g.B), Bb = v4(g.Bb), c = v4(g.col), gl = v4(g.glow), P = v4(g.P), Q = v4(g.Q);
                for (int y = std::max(ya, int(y0)); y < std::min(yb, int(y1) + 1); ++y)
                    for (int x = std::max(0, int(x0)); x < std::min(W, int(x1) + 1); ++x) {
                        const float dx = float(x) + 0.5f - g.ox, dy = float(y) + 0.5f - g.oy;
                        const float ex = (dx * g.vy - dy * g.vx) / det, ey = (dy * g.ux - dx * g.uy) / det;
                        if (ex < g.box[0] || ex > g.box[2] || ey < g.box[1] || ey > g.box[3]) continue;
                        const lyc::vec4 o = s.lyShade(lyc::vec2(ex, ey), A, Ab, B, Bb, c, gl, P, Q);
                        if (o.w <= 0.002f && o.x + o.y + o.z <= 0.004f) continue;
                        uint8_t* d = rgba + (size_t(bottomUp ? H - 1 - y : y) * size_t(W) + size_t(x)) * 4;
                        const float k = 1 - o.w;
                        d[0] = uint8_t(std::min(255.0f, o.x * 255 + d[0] * k + 0.5f));
                        d[1] = uint8_t(std::min(255.0f, o.y * 255 + d[1] * k + 0.5f));
                        d[2] = uint8_t(std::min(255.0f, o.z * 255 + d[2] * k + 0.5f));
                        d[3] = uint8_t(std::min(255.0f, o.w * 255 + d[3] * k + 0.5f));
                    }
            }
        };
        std::vector<std::thread> th;
        for (int i = 1; i < nt; ++i) th.emplace_back(band, H * i / nt, H * (i + 1) / nt);
        band(0, H / nt);
        for (auto& q : th) q.join();
    });
}

// ---------------------------------------------------------------------------
LyricGpu::~LyricGpu() = default;   // the GL context is already gone at exit

bool LyricGpu::init(std::string& err) {
    const char* vs = R"(#version 330 core
layout(location=0) in vec4 aPos; layout(location=1) in vec4 aA; layout(location=2) in vec4 aAb; layout(location=3) in vec4 aB; layout(location=4) in vec4 aBb;
layout(location=5) in vec4 aCol; layout(location=6) in vec4 aGlow; layout(location=7) in vec4 aP; layout(location=8) in vec4 aQ;
out vec2 e; flat out vec4 A, Ab, B, Bb, C, G, P, Q;
void main() { gl_Position = vec4(aPos.xy, 0.0, 1.0); e = aPos.zw; A = aA; Ab = aAb; B = aB; Bb = aBb; C = aCol; G = aGlow; P = aP; Q = aQ; }
)";
    const std::string fs = std::string(R"(#version 330 core
in vec2 e; flat in vec4 A, Ab, B, Bb, C, G, P, Q;
out vec4 fragColor;
uniform sampler2D uTex;
uniform float uTime, uNib, uNibX, uNibY, uGlowR, uOutline, uOutR, uOutG, uOutB, uC2R, uC2G, uC2B, uPen;
uniform int uPass, uFill;
#define LY_SPREAD )") + std::to_string(kLySpread) + "\nvec2 lyTex(vec2 uv) { return textureLod(uTex, uv, 0.0).rg; }\n" + kLyGlsl +
        "\nvoid main() { fragColor = lyShade(e, A, Ab, B, Bb, C, G, P, Q); }\n";
    auto comp = [&](GLenum k, const char* src) {
        const GLuint s = glCreateShader(k);
        glShaderSource(s, 1, &src, nullptr);
        glCompileShader(s);
        GLint ok = 0;
        glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[1024]; glGetShaderInfoLog(s, sizeof log, nullptr, log); err = log; }
        return s;
    };
    const GLuint v = comp(GL_VERTEX_SHADER, vs), f = comp(GL_FRAGMENT_SHADER, fs.c_str());
    prog_ = glCreateProgram();
    glAttachShader(prog_, v); glAttachShader(prog_, f);
    glLinkProgram(prog_);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(prog_, GL_LINK_STATUS, &ok);
    if (!ok) { if (err.empty()) err = "lyrics shader did not link"; glDeleteProgram(prog_); prog_ = 0; return false; }
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glGenTextures(1, &tex_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    for (GLuint i = 0; i < 9; ++i) {
        glEnableVertexAttribArray(i);
        glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, 36 * sizeof(float), reinterpret_cast<const void*>(size_t(i) * 16));
    }
    glBindVertexArray(0);
    return true;
}

void LyricGpu::draw(const std::vector<LyBatch>& bs, bool under, int W, int H, bool bottomUp) {
    bool any = false;
    for (auto& b : bs) any |= b.under == under;
    if (!any || !prog_) return;
    LyricFonts& F = LyricFonts::get();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_);
    if (ver_ != F.version()) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, F.atlasW(), F.atlasH(), 0, GL_RG, GL_UNSIGNED_BYTE, F.atlas().data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        ver_ = F.version();
    }
    glUseProgram(prog_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnable(GL_BLEND);
    if (under) glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    else glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    auto U = [&](const char* n, float v) { glUniform1f(glGetUniformLocation(prog_, n), v); };
    glUniform1i(glGetUniformLocation(prog_, "uTex"), 0);
    forPasses(bs, under, [&](const LyBatch& b, int pass) {
        if (pass == 0) {
            v_.clear();
            for (auto& g : b.g)
                for (int k : {0, 1, 2, 2, 1, 3}) {
                    const float ex = g.box[k & 1 ? 2 : 0], ey = g.box[k & 2 ? 3 : 1];
                    const float X = (g.ox + ex * g.ux + ey * g.vx) / float(W) * 2 - 1, Y = (g.oy + ex * g.uy + ey * g.vy) / float(H) * 2 - 1;
                    v_.insert(v_.end(), {X, bottomUp ? -Y : Y, ex, ey});
                    for (const float* q : {g.A, g.Ab, g.B, g.Bb, g.col, g.glow, g.P, g.Q}) v_.insert(v_.end(), q, q + 4);
                }
            glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(v_.size() * sizeof(float)), v_.data(), GL_STREAM_DRAW);
        }
        U("uTime", b.time); U("uNib", b.nib); U("uNibX", b.nibX); U("uNibY", b.nibY); U("uGlowR", b.glowR); U("uOutline", b.outline);
        U("uOutR", b.outCol[0]); U("uOutG", b.outCol[1]); U("uOutB", b.outCol[2]); U("uC2R", b.col2[0]); U("uC2G", b.col2[1]); U("uC2B", b.col2[2]);
        U("uPen", b.pen);
        glUniform1i(glGetUniformLocation(prog_, "uPass"), pass);
        glUniform1i(glGetUniformLocation(prog_, "uFill"), b.fill);
        glDrawArrays(GL_TRIANGLES, 0, GLsizei(b.g.size() * 6));
    });
    glDisable(GL_BLEND);
    glBindVertexArray(0);
}

}  // namespace sm
