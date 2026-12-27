#include "media_cache.h"
#include "audio.h"
#include "compositor.h"
#include "decoder.h"
#include <algorithm>
#include <cmath>
#include <cstring>

extern "C" {
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

namespace sm {

static bool hasExt(const std::string& p, std::initializer_list<const char*> l) {
    size_t k = p.find_last_of('.');
    if (k == std::string::npos) return false;
    std::string e = p.substr(k + 1);
    for (char& c : e) c = char(std::tolower(uint8_t(c)));
    for (auto x : l) if (e == x) return true;
    return false;
}

bool probeMedia(const std::string& path, Media& m, std::string& err) {
    m.path = path;
    size_t k = path.find_last_of("/\\");
    m.name = k == std::string::npos ? path : path.substr(k + 1);
    if (hasExt(path, {"png", "jpg", "jpeg", "bmp", "tga", "psd"})) {
        Frame f;
        if (!loadImage(path, f)) { err = "Could not read " + m.name; return false; }
        m.kind = MediaKind::Image; m.w = f.w; m.h = f.h;
        return true;
    }
    AVFormatContext* f = nullptr;
    if (avformat_open_input(&f, path.c_str(), nullptr, nullptr) < 0 || avformat_find_stream_info(f, nullptr) < 0) {
        if (f) avformat_close_input(&f);
        err = m.name + " is not a photo, video or sound file";
        return false;
    }
    const int v = av_find_best_stream(f, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0), a = av_find_best_stream(f, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    const bool video = v >= 0 && !(f->streams[v]->disposition & AV_DISPOSITION_ATTACHED_PIC);
    m.audio = a >= 0;
    m.dur = f->duration > 0 ? f->duration / double(AV_TIME_BASE) : 0;
    if (video && f->streams[v]->duration > 0) m.dur = f->streams[v]->duration * av_q2d(f->streams[v]->time_base);
    avformat_close_input(&f);
    if (!video && !m.audio) { err = m.name + " has no picture or sound"; return false; }
    if (!video) { m.kind = MediaKind::Audio; return m.dur > 0 || (err = m.name + " has no length", false); }
    Decoder d;
    Frame fr;
    bool ch = false;
    if (!d.openFile(path, err) || !d.at(0, fr, ch)) { if (err.empty()) err = "Could not read " + m.name; return false; }
    m.kind = MediaKind::Video; m.w = fr.w; m.h = fr.h; m.fps = d.fps();
    if (m.dur <= 0) m.dur = std::max(1.0 / m.fps, d.duration());
    return true;
}

MediaCache::~MediaCache() {
    quit_ = true;
    cv_.notify_all();
    for (auto& t : th_) if (t.joinable()) t.join();
}

std::shared_ptr<MediaCache::Item> MediaCache::get(const Media& m) {
    std::lock_guard<std::mutex> lk(mu_);
    auto& i = items_[m.path];
    if (!i) {
        i = std::make_shared<Item>();
        queue_.push_back(m);
        for (auto& t : th_) if (!t.joinable()) t = std::thread(&MediaCache::worker, this);
        cv_.notify_one();
    }
    return i;
}

static void putCell(MediaCache::Item& it, int i, const Frame& f) {
    SwsContext* c = sws_getContext(f.w, f.h, AV_PIX_FMT_RGBA, it.cw, it.ch, AV_PIX_FMT_RGBA, SWS_AREA, nullptr, nullptr, nullptr);
    if (!c) return;
    const uint8_t* s[4] = {f.rgba.data(), nullptr, nullptr, nullptr};
    uint8_t* d[4] = {&it.strip.rgba[(size_t(i / it.cols) * it.ch * it.strip.w + size_t(i % it.cols) * it.cw) * 4], nullptr, nullptr, nullptr};
    int ss[4] = {f.w * 4, 0, 0, 0}, ds[4] = {it.strip.w * 4, 0, 0, 0};
    sws_scale(c, s, ss, 0, f.h, d, ds);
    sws_freeContext(c);
}

void MediaCache::worker() {
    while (!quit_) {
        Media m;
        std::shared_ptr<Item> it;
        {
            std::unique_lock<std::mutex> lk(mu_);
            cv_.wait(lk, [&] { return quit_ || !queue_.empty(); });
            if (quit_) return;
            m = queue_.front();
            queue_.pop_front();
            it = items_[m.path];
        }
        if (m.kind != MediaKind::Audio && m.w > 0 && m.h > 0) {
            it->ch = 72;
            it->cw = std::clamp(m.w * 72 / m.h, 24, 180) & ~1;
            it->count = m.kind == MediaKind::Image ? 1 : std::clamp(int(m.dur), 1, 60);
            it->cols = std::min(10, it->count);
            it->step = m.kind == MediaKind::Image ? 1e9 : m.dur / it->count;
            it->strip.w = it->cols * it->cw;
            it->strip.h = (it->count + it->cols - 1) / it->cols * it->ch;
            it->strip.rgba.assign(size_t(it->strip.w) * it->strip.h * 4, 0);
            Frame f;
            if (m.kind == MediaKind::Image) { if (loadImage(m.path, f)) putCell(*it, 0, f); }
            else {
                Decoder d;
                std::string e;
                double p = 0;
                if (d.openFile(m.path, e))
                    for (int i = 0; i < it->count && !quit_; ++i)
                        if (d.seekTo((i + 0.5) * it->step, f, p)) putCell(*it, i, f);
            }
            it->stripReady = true;
        }
        if (m.audio && !quit_) { it->peaks = audioPeaks(m.path, m.dur, quit_); it->peaksReady = true; }
    }
}

}  // namespace sm
