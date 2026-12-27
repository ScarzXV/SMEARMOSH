#include "compositor.h"
#include "platform.h"
#include "stb_image.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" {
#include <libswscale/swscale.h>
}

namespace sm {

Compositor::Reader::~Reader() { if (sws) sws_freeContext(sws); }
Compositor::~Compositor() = default;
void Compositor::clear() {
    std::lock_guard<std::mutex> lk(mu_);
    readers_.clear();
    mosh_.clear(); moshN_.clear();
    lastN_ = -1;
}

// Orientation tag (1..8) from a JPEG's EXIF block; phones store photos sideways and rely on it.
static int exifOrientation(const std::vector<uint8_t>& d) {
    if (d.size() < 4 || d[0] != 0xFF || d[1] != 0xD8) return 1;
    for (size_t i = 2; i + 4 < d.size() && d[i] == 0xFF;) {
        const size_t len = size_t(d[i + 2]) << 8 | d[i + 3];
        if (d[i + 1] == 0xDA) break;
        if (d[i + 1] == 0xE1 && len > 16 && i + 2 + len <= d.size() && !std::memcmp(&d[i + 4], "Exif", 4)) {
            const uint8_t* t = &d[i + 10];
            const size_t n = len - 8;
            const bool le = t[0] == 'I';
            auto u16 = [&](size_t o) { return o + 2 > n ? 0u : le ? unsigned(t[o] | t[o + 1] << 8) : unsigned(t[o] << 8 | t[o + 1]); };
            auto u32 = [&](size_t o) { return le ? u16(o) | u16(o + 2) << 16 : u16(o) << 16 | u16(o + 2); };
            const size_t ifd = u32(4);
            for (unsigned k = 0, c = u16(ifd); k < c && k < 64; ++k)
                if (u16(ifd + 2 + k * 12) == 0x0112) { const int o = int(u16(ifd + 10 + k * 12)); return o >= 1 && o <= 8 ? o : 1; }
        }
        i += 2 + len;
    }
    return 1;
}

static void orient(Frame& f, int o) {
    if (o <= 1) return;
    const int w = f.w, h = f.h;
    Frame r;
    r.w = o >= 5 ? h : w; r.h = o >= 5 ? w : h;
    r.rgba.resize(f.rgba.size());
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x) {
            int sx = x, sy = y;
            switch (o) {
                case 2: sx = w - 1 - x; break;
                case 3: sx = w - 1 - x; sy = h - 1 - y; break;
                case 4: sy = h - 1 - y; break;
                case 5: sx = y; sy = x; break;
                case 6: sx = y; sy = h - 1 - x; break;
                case 7: sx = w - 1 - y; sy = h - 1 - x; break;
                case 8: sx = w - 1 - y; sy = x; break;
            }
            std::memcpy(&r.rgba[(size_t(y) * r.w + x) * 4], &f.rgba[(size_t(sy) * w + sx) * 4], 4);
        }
    f = std::move(r);
}

bool loadImage(const std::string& path, Frame& out) {
    std::vector<uint8_t> head(65536 * 2);
    if (FILE* f = openFileUtf8(path, "rb")) { head.resize(std::fread(head.data(), 1, head.size(), f)); std::fclose(f); } else return false;
    int w = 0, h = 0, n = 0;
    unsigned char* px = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!px) return false;
    const int lng = std::max(w, h), cap = 2560;
    if (lng > cap) {
        out.w = std::max(2, w * cap / lng); out.h = std::max(2, h * cap / lng);
        out.rgba.resize(size_t(out.w) * out.h * 4);
        SwsContext* c = sws_getContext(w, h, AV_PIX_FMT_RGBA, out.w, out.h, AV_PIX_FMT_RGBA, SWS_AREA, nullptr, nullptr, nullptr);
        const uint8_t* src[4] = {px, nullptr, nullptr, nullptr};
        uint8_t* dst[4] = {out.rgba.data(), nullptr, nullptr, nullptr};
        int ss[4] = {w * 4, 0, 0, 0}, ds[4] = {out.w * 4, 0, 0, 0};
        if (c) { sws_scale(c, src, ss, 0, h, dst, ds); sws_freeContext(c); }
    } else {
        out.w = w; out.h = h;
        out.rgba.assign(px, px + size_t(w) * h * 4);
    }
    stbi_image_free(px);
    orient(out, exifOrientation(head));
    return true;
}

// One decoder per clip on screen. After a split, the second half takes over the first half's
// decoder, so playing through a cut in the same take never has to seek.
std::shared_ptr<Compositor::Reader> Compositor::reader(const Project&, const Clip& c, const Media& m, double srcT) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = readers_.find(c.id);
    if (it != readers_.end() && it->second->path == m.path) { it->second->used = ++tick_; return it->second; }
    for (auto r = readers_.begin(); r != readers_.end(); ++r)
        if (r->second->path == m.path && r->second.use_count() == 1 && srcT >= r->second->last - 0.02 && srcT <= r->second->last + 0.3) {
            auto keep = r->second;
            readers_.erase(r);
            keep->used = ++tick_;
            readers_[c.id] = keep;
            return keep;
        }
    auto n = std::make_shared<Reader>();
    n->path = m.path;
    n->used = ++tick_;
    readers_[c.id] = n;
    while (readers_.size() > 10) {
        auto old = readers_.end();
        for (auto r = readers_.begin(); r != readers_.end(); ++r)
            if (r->second.use_count() == 1 && (old == readers_.end() || r->second->used < old->second->used)) old = r;
        if (old == readers_.end()) break;
        readers_.erase(old);
    }
    return n;
}

static double srcTime(const Clip& c, double t) { return c.in + (t - c.start) * c.speed; }

template <class R> static bool readAt(R& r, const Media& m, double srcT) {
    if (r.bad) return false;
    if (m.kind == MediaKind::Image) {
        if (r.frame.empty() && !loadImage(m.path, r.frame)) r.bad = true;
        r.last = srcT;
        return !r.bad;
    }
    std::string err;
    if (!r.dec.isOpen() && !r.dec.openFile(m.path, err)) { r.bad = true; return false; }
    bool ch = false;
    const bool ok = r.dec.at(srcT, r.frame, ch);
    r.last = srcT;
    if (ch) r.kw = 0;   // scaled copy is stale
    return ok;
}

void Compositor::prewarm(const Project& p, double from, double to) {
    for (auto& tr : p.tracks) {
        if (tr.kind != TrackKind::Video || tr.hidden) continue;
        for (size_t i = 0; i < tr.clips.size(); ++i) {
            const Clip& c = tr.clips[i];
            const Media* m = p.findMedia(c.media);
            if (!m || c.off || c.start <= from || c.start > to) continue;
            if (i) {   // continues the clip before it: its decoder will be handed over
                const Clip& b = tr.clips[i - 1];
                if (b.media == c.media && std::fabs(srcTime(b, c.start) - c.in) < 0.02 && std::fabs(b.end() - c.start) < 0.02) continue;
            }
            { std::lock_guard<std::mutex> lk(mu_); if (readers_.count(c.id)) continue; }
            auto r = reader(p, c, *m, -1e6);
            std::lock_guard<std::mutex> lk(r->mu);
            if (r->last < -1e8) readAt(*r, *m, c.in);
        }
    }
}

// dst: canvas. src already scaled to (sw, sh); placed at (px, py).
static void blend(Frame& dst, const uint8_t* src, int sw, int sh, int px, int py, float opacity, int mode) {
    const int op = std::clamp(int(opacity * 256 + 0.5f), 0, 256);
    const int x0 = std::max(0, px), x1 = std::min(dst.w, px + sw), y0 = std::max(0, py), y1 = std::min(dst.h, py + sh);
    for (int y = y0; y < y1; ++y) {
        const uint8_t* s = src + (size_t(y - py) * sw + (x0 - px)) * 4;
        uint8_t* d = &dst.rgba[(size_t(y) * dst.w + x0) * 4];
        for (int x = x0; x < x1; ++x, s += 4, d += 4) {
            const int a = (s[3] * op + 128) >> 8;
            if (!a) continue;
            if (mode == 0 && a >= 255) { std::memcpy(d, s, 4); continue; }
            for (int k = 0; k < 3; ++k) {
                int v = s[k];
                if (mode == 1) v = 255 - (255 - s[k]) * (255 - d[k]) / 255;
                else if (mode == 2) v = std::min(255, s[k] + d[k]);
                else if (mode == 3) v = s[k] * d[k] / 255;
                d[k] = uint8_t(d[k] + (v - d[k]) * a / 255);
            }
            d[3] = uint8_t(std::max<int>(d[3], a));
        }
    }
}

bool Compositor::layers(const Project& p, double t, const Setup& s, bool canvasOnly, Frame& out) {
    struct L { const Clip* c; const Media* m; };
    std::vector<L> ls;
    for (int i = int(p.tracks.size()) - 1; i >= 0; --i) {
        const Track& tr = p.tracks[i];
        if (tr.kind != TrackKind::Video || tr.hidden) continue;
        for (auto& c : tr.clips) {
            const Media* m = c.media && !c.off && c.covers(t) ? p.findMedia(c.media) : nullptr;
            if (m && m->kind != MediaKind::Audio) { ls.push_back({&c, m}); break; }
        }
    }
    const double lng = std::max(s.outW, s.outH), k = lng > 1920 ? 1920 / lng : 1;
    const int W = std::max(16, int(s.outW * k) & ~1), H = std::max(16, int(s.outH * k) & ~1);

    auto plain = [&](const Clip& c) { return c.scale == 1 && c.x == 0 && c.y == 0 && c.opacity == 1 && c.blend == 0 && c.fade(t) >= 1; };
    if (!canvasOnly && ls.size() == 1 && plain(*ls[0].c)) {
        const double st = srcTime(*ls[0].c, stutterTime(t, stutterAt(p, t, s.stutter)));
        auto r = reader(p, *ls[0].c, *ls[0].m, st);
        std::lock_guard<std::mutex> lk(r->mu);
        if (readAt(*r, *ls[0].m, st)) { out = r->frame; return true; }
    }
    out.w = W; out.h = H;
    out.rgba.assign(size_t(W) * H * 4, 0);
    const double tt = stutterTime(t, stutterAt(p, t, s.stutter));
    for (auto& l : ls) {
        const Clip& c = *l.c;
        const double st = std::max(c.in, srcTime(c, tt));
        auto r = reader(p, c, *l.m, st);
        std::lock_guard<std::mutex> lk(r->mu);
        if (!readAt(*r, *l.m, st) || r->frame.empty()) continue;
        const Frame& f = r->frame;
        const FitRect fr = fitRect(f.w, f.h, W, H, s.fill);
        const int dw = std::clamp(int(fr.w * c.scale + 0.5f), 2, 8192), dh = std::clamp(int(fr.h * c.scale + 0.5f), 2, 8192);
        const int px = int(std::lround((W - dw) * 0.5 + c.x * W)), py = int(std::lround((H - dh) * 0.5 + c.y * H));
        const uint8_t* src = f.rgba.data();
        if (dw != f.w || dh != f.h) {
            if (r->kw != f.w || r->kh != f.h || r->dw != dw || r->dh != dh) {
                r->sws = sws_getCachedContext(r->sws, f.w, f.h, AV_PIX_FMT_RGBA, dw, dh, AV_PIX_FMT_RGBA,
                                              dw < f.w / 2 ? SWS_AREA : SWS_BILINEAR, nullptr, nullptr, nullptr);
                if (!r->sws) continue;
                r->scaled.w = dw; r->scaled.h = dh;
                r->scaled.rgba.resize(size_t(dw) * dh * 4);
                const uint8_t* sp[4] = {src, nullptr, nullptr, nullptr};
                uint8_t* dp[4] = {r->scaled.rgba.data(), nullptr, nullptr, nullptr};
                int ss[4] = {f.w * 4, 0, 0, 0}, ds[4] = {dw * 4, 0, 0, 0};
                sws_scale(r->sws, sp, ss, 0, f.h, dp, ds);
                r->kw = f.w; r->kh = f.h; r->dw = dw; r->dh = dh;
            }
            src = r->scaled.rgba.data();
        }
        blend(out, src, dw, dh, px, py, c.opacity * c.fade(t), c.blend);
    }
    return true;
}

// Identifies the take on screen: equal on both sides of a split, different across a real cut.
static std::string takeKey(const Project& p, double t) {
    for (int pass = 0; pass < 2; ++pass)
        for (int i = int(p.tracks.size()) - 1; i >= 0; --i) {
            if (p.tracks[i].kind != TrackKind::Video || p.tracks[i].hidden) continue;
            if ((pass == 0) != (i == p.mainTrack())) continue;
            for (auto& c : p.tracks[i].clips)
                if (!c.off && c.covers(t)) {
                    char b[64];
                    std::snprintf(b, sizeof b, "%d:%d", c.media, int(std::lround((c.start - c.in / c.speed) * p.fps)));
                    return b;
                }
        }
    return "";
}

bool Compositor::render(const Project& p, uint64_t version, double t, const Setup& s, Frame& out, const std::function<bool()>& stop) {
    // which datamosh blocks are on, bottom to top
    struct M { const Clip* c; int64_t a; };
    const int64_t n = int64_t(std::floor(t * p.fps + 0.01));
    auto startN = [&](const Clip& c) { return int64_t(std::floor(c.start * p.fps + 0.5)); };
    auto endN = [&](const Clip& c) { return int64_t(std::floor(c.end() * p.fps + 0.5)); };
    std::vector<M> ms;
    for (int i = int(p.tracks.size()) - 1; i >= 0; --i)
        if (p.tracks[i].kind == TrackKind::Fx && !p.tracks[i].hidden)
            for (auto& c : p.tracks[i].clips)
                if (isMosh(c.fx) && !c.off && n >= startN(c) && n < endN(c)) ms.push_back({&c, startN(c)});
    if (ms.empty()) { lastN_ = -1; mosh_.clear(); moshN_.clear(); return layers(p, t, s, false, out); }

    if (version != version_ || s.outW != lastW_ || s.outH != lastH_) { mosh_.clear(); moshN_.clear(); lastN_ = -1; }
    version_ = version; lastW_ = s.outW; lastH_ = s.outH;
    if (n == lastN_ && !lastOut_.empty()) { out = lastOut_; return true; }

    bool cont = true;
    int64_t from = n;
    for (auto& m : ms) {
        auto it = moshN_.find(m.c->id);
        const bool fresh = it == moshN_.end();
        if (fresh ? n > m.a : (n <= it->second || n - it->second > 6)) cont = false;
        from = std::min(from, m.a);
    }
    for (auto it = mosh_.begin(); it != mosh_.end();) {
        bool on = false;
        for (auto& m : ms) on |= m.c->id == it->first;
        if (on) ++it; else { moshN_.erase(it->first); it = mosh_.erase(it); }
    }
    int64_t stride = 1, i = n;
    if (!cont) {   // jumped in: replay the block from its first frame (coarser in the preview when it's long)
        mosh_.clear(); moshN_.clear();
        i = from;
        if (!s.exact) stride = std::max<int64_t>(1, (n - from + 59) / 60);
        lastKey_ = takeKey(p, double(from) / p.fps);
    }
    for (;;) {
        if (stop && stop()) { mosh_.clear(); moshN_.clear(); lastN_ = -1; return false; }
        const double ti = (double(i) + 0.01) / p.fps;
        if (!layers(p, ti, s, true, out)) return false;
        const std::string key = takeKey(p, ti);
        const bool cut = key != lastKey_;
        lastKey_ = key;
        for (auto& m : ms) {
            if (i < m.a) continue;
            auto& st = mosh_[m.c->id];
            if (!st) st = std::make_unique<MoshState>();
            MoshState::Step q{m.c->fx, m.c->p};
            q.fade = m.c->fade(ti);
            q.frame = i - m.a;
            auto prev = moshN_.find(m.c->id);
            q.advance = prev == moshN_.end() ? 1 : int(i - prev->second);
            q.fps = p.fps;
            q.cut = cut;
            if (m.c->fx == FxType::Melt && prev == moshN_.end()) {
                const std::string first = takeKey(p, ti);
                for (int64_t k = i + 1; k < endN(*m.c) && !q.cutAhead; ++k) q.cutAhead = takeKey(p, (double(k) + 0.01) / p.fps) != first;
            }
            st->step(out, q);
            moshN_[m.c->id] = i;
        }
        if (i >= n) break;
        i = std::min(n, i + stride);
    }
    lastN_ = n;
    lastOut_ = out;
    return true;
}

}  // namespace sm
