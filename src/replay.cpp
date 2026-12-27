#include "replay.h"
#include "encoder.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

namespace sm {

struct ReplayBuffer::Impl {
    AVCodecContext* enc = nullptr;
    AVCodecParameters* par = nullptr;
    SwsContext* sws = nullptr;
    AVFrame* yuv = nullptr;
    AVPacket* pkt = nullptr;
    int w = 0, h = 0, fps = 30, maxSeconds = 120;
    int64_t nextPts = 0;
    bool open = false;

    // frames waiting to be encoded
    std::thread worker;
    std::mutex qmu;
    std::condition_variable qcv;
    std::deque<std::pair<std::vector<uint8_t>, int64_t>> queue;
    bool quit = false;

    // encoded packets (pts in frames)
    mutable std::mutex pmu;
    std::deque<AVPacket*> packets;
    std::deque<int16_t> snd;     // last maxSeconds of sound
    int64_t sndAt = 0;           // sample index of snd[0]

    // clip writer
    std::thread saver;
    std::atomic<bool> busy{false};
    std::mutex rmu;
    std::string result;

    void encodeOne(const std::vector<uint8_t>& rgba, int64_t index) {
        av_frame_make_writable(yuv);
        const uint8_t* src[4] = {rgba.data(), nullptr, nullptr, nullptr};
        int stride[4] = {w * 4, 0, 0, 0};
        sws_scale(sws, src, stride, 0, h, yuv->data, yuv->linesize);
        nextPts = std::max(nextPts, index);
        yuv->pts = nextPts++;
        if (avcodec_send_frame(enc, yuv) < 0) return;
        while (avcodec_receive_packet(enc, pkt) == 0) {
            AVPacket* keep = av_packet_clone(pkt);
            av_packet_unref(pkt);
            std::lock_guard<std::mutex> lk(pmu);
            packets.push_back(keep);
            // drop whole seconds from the front, always leaving a keyframe first
            const int64_t cutoff = keep->pts - int64_t(maxSeconds) * fps;
            while (packets.size() > 1 && packets.front()->pts < cutoff) {
                av_packet_free(&packets.front());
                packets.pop_front();
                while (!packets.empty() && !(packets.front()->flags & AV_PKT_FLAG_KEY)) {
                    av_packet_free(&packets.front());
                    packets.pop_front();
                }
            }
        }
    }
    void run() {
        while (true) {
            std::pair<std::vector<uint8_t>, int64_t> f;
            {
                std::unique_lock<std::mutex> lk(qmu);
                qcv.wait(lk, [&] { return quit || !queue.empty(); });
                if (quit) break;
                f = std::move(queue.front());
                queue.pop_front();
            }
            encodeOne(f.first, f.second);
        }
    }
    void freePackets() {
        std::lock_guard<std::mutex> lk(pmu);
        for (AVPacket*& p : packets) av_packet_free(&p);
        packets.clear();
    }
};

static std::string writeMp4(const std::string& path, const AVCodecParameters* par, int fps,
                            std::vector<AVPacket*>& pkts, const std::vector<int16_t>& snd) {
    AVFormatContext* fmt = nullptr;
    std::string err;
    if (avformat_alloc_output_context2(&fmt, nullptr, "mp4", path.c_str()) < 0 || !fmt) return "Could not create MP4";
    AVStream* st = avformat_new_stream(fmt, nullptr);
    avcodec_parameters_copy(st->codecpar, par);
    st->codecpar->codec_tag = 0;
    st->time_base = AVRational{1, fps};
    AacTrack aac;
    if (!snd.empty()) aac.add(fmt);
    if (avio_open(&fmt->pb, path.c_str(), AVIO_FLAG_WRITE) < 0) err = "Could not write " + path;
    else if (avformat_write_header(fmt, nullptr) < 0) err = "Could not write MP4 header";
    else {
        const int64_t base = pkts.front()->pts;
        const AVRational src{1, fps};
        size_t at = 0;
        std::vector<float> f;
        for (AVPacket* p : pkts) {
            const size_t upTo = std::min(snd.size(), size_t((p->pts - base + 1) * 48000 / fps) * 2);
            f.clear();
            for (; at < upTo; ++at) f.push_back(snd[at] / 32767.0f);
            if (!f.empty()) aac.write(f.data(), int(f.size() / 2));
            p->pts -= base;
            p->dts = p->pts;   // no B-frames in the replay stream
            p->stream_index = 0;
            av_packet_rescale_ts(p, src, st->time_base);
            av_interleaved_write_frame(fmt, p);   // takes ownership of the payload
        }
        aac.finish();
        av_write_trailer(fmt);
    }
    if (fmt->pb) avio_closep(&fmt->pb);
    avformat_free_context(fmt);
    for (AVPacket*& p : pkts) av_packet_free(&p);
    return err;
}

ReplayBuffer::ReplayBuffer() : d_(new Impl) {}
ReplayBuffer::~ReplayBuffer() {
    stop();
    if (d_->saver.joinable()) d_->saver.join();
}
bool ReplayBuffer::running() const { return d_->open; }
int ReplayBuffer::fps() const { return d_->fps; }
bool ReplayBuffer::saving() const { return d_->busy; }

bool ReplayBuffer::start(int w, int h, int fps, int maxSeconds, std::string& err) {
    stop();
    Impl& d = *d_;
    d.w = w & ~1; d.h = h & ~1; d.fps = fps; d.maxSeconds = maxSeconds;
    d.nextPts = 0;
    { std::lock_guard<std::mutex> lk(d.pmu); d.snd.clear(); d.sndAt = 0; }
    std::string name;
    d.enc = openVideoEncoder(d.w, d.h, fps, true, true, name);
    if (!d.enc) { err = "No video encoder for the clip buffer"; return false; }
    d.par = avcodec_parameters_alloc();
    avcodec_parameters_from_context(d.par, d.enc);
    d.sws = sws_getContext(d.w, d.h, AV_PIX_FMT_RGBA, d.w, d.h, AV_PIX_FMT_YUV420P, SWS_BICUBIC, nullptr, nullptr, nullptr);
    d.yuv = av_frame_alloc();
    d.yuv->format = AV_PIX_FMT_YUV420P; d.yuv->width = d.w; d.yuv->height = d.h;
    av_frame_get_buffer(d.yuv, 0);
    d.pkt = av_packet_alloc();
    d.quit = false;
    d.open = true;
    d.worker = std::thread(&Impl::run, &d);
    return true;
}

void ReplayBuffer::stop() {
    Impl& d = *d_;
    if (!d.open) return;
    {
        std::lock_guard<std::mutex> lk(d.qmu);
        d.quit = true;
        d.queue.clear();
    }
    d.qcv.notify_all();
    if (d.worker.joinable()) d.worker.join();
    d.freePackets();
    if (d.sws) sws_freeContext(d.sws);
    if (d.yuv) av_frame_free(&d.yuv);
    if (d.pkt) av_packet_free(&d.pkt);
    if (d.par) avcodec_parameters_free(&d.par);
    if (d.enc) avcodec_free_context(&d.enc);
    d.sws = nullptr;
    d.open = false;
}

void ReplayBuffer::push(const uint8_t* rgba, int64_t index) {
    Impl& d = *d_;
    if (!d.open) return;
    std::lock_guard<std::mutex> lk(d.qmu);
    if (d.queue.size() >= 4) return;   // encoder behind: drop
    std::vector<uint8_t> f(size_t(d.w) * d.h * 4);
    for (int y = 0; y < d.h; ++y) std::copy_n(rgba + size_t(y) * d.w * 4, size_t(d.w) * 4, &f[size_t(y) * d.w * 4]);
    d.queue.emplace_back(std::move(f), index);
    d.qcv.notify_one();
}

void ReplayBuffer::pushAudio(const float* s, int n) {
    Impl& d = *d_;
    if (!d.open) return;
    std::lock_guard<std::mutex> lk(d.pmu);
    for (int i = 0; i < n * 2; ++i) d.snd.push_back(int16_t(std::clamp(s[i], -1.0f, 1.0f) * 32767));
    const size_t cap = size_t(d.maxSeconds + 2) * 48000 * 2;
    if (d.snd.size() > cap) {
        const size_t drop = d.snd.size() - cap;
        d.snd.erase(d.snd.begin(), d.snd.begin() + drop);
        d.sndAt += int64_t(drop / 2);
    }
}

double ReplayBuffer::bufferedSeconds() const {
    std::lock_guard<std::mutex> lk(d_->pmu);
    if (d_->packets.empty()) return 0;
    return double(d_->packets.back()->pts - d_->packets.front()->pts + 1) / d_->fps;
}

bool ReplayBuffer::saveClip(double seconds, const std::string& path, std::string& err) {
    Impl& d = *d_;
    if (!d.open) { err = "Clip buffer is off"; return false; }
    if (d.busy) { err = "Still saving the last clip"; return false; }
    std::vector<AVPacket*> pkts;
    std::vector<int16_t> snd;
    {
        std::lock_guard<std::mutex> lk(d.pmu);
        if (d.packets.empty()) { err = "Nothing buffered yet"; return false; }
        const int64_t want = d.packets.back()->pts - int64_t(seconds * d.fps) + 1;
        // last keyframe at or before the wanted start (the front is always a keyframe),
        // so the clip is never shorter than asked
        size_t start = 0;
        for (size_t i = 0; i < d.packets.size(); ++i)
            if ((d.packets[i]->flags & AV_PKT_FLAG_KEY) && d.packets[i]->pts <= want) start = i;
        for (size_t i = start; i < d.packets.size(); ++i) pkts.push_back(av_packet_clone(d.packets[i]));
        const int64_t from = pkts.front()->pts * 48000 / d.fps, to = (pkts.back()->pts + 1) * 48000 / d.fps, have = d.sndAt + int64_t(d.snd.size() / 2);
        if (have > from) {
            snd.assign(size_t(std::max<int64_t>(0, d.sndAt - from)) * 2, 0);
            const auto a = d.snd.begin() + std::max<int64_t>(0, from - d.sndAt) * 2;
            snd.insert(snd.end(), a, d.snd.begin() + std::max(std::max<int64_t>(0, from - d.sndAt), std::min(have, to) - d.sndAt) * 2);
            // a clip of pure silence needs no sound track
            if (std::none_of(snd.begin(), snd.end(), [](int16_t v) { return v > 8 || v < -8; })) snd.clear();
        }
    }
    AVCodecParameters* par = avcodec_parameters_alloc();
    avcodec_parameters_copy(par, d.par);
    const int fps = d.fps;
    const double secs = double(pkts.back()->pts - pkts.front()->pts + 1) / fps;
    if (d.saver.joinable()) d.saver.join();
    d.busy = true;
    d.saver = std::thread([this, path, par, fps, secs, pkts, snd]() mutable {
        std::string e = writeMp4(path, par, fps, pkts, snd);
        avcodec_parameters_free(&par);
        char msg[64];
        std::snprintf(msg, sizeof msg, "%.0f s clip", secs);
        std::lock_guard<std::mutex> lk(d_->rmu);
        d_->result = e.empty() ? std::string("Saved ") + msg + ": " + path : "Clip failed: " + e;
        d_->busy = false;
    });
    return true;
}

std::string ReplayBuffer::takeResult() {
    std::lock_guard<std::mutex> lk(d_->rmu);
    std::string r;
    std::swap(r, d_->result);
    return r;
}

}  // namespace sm
