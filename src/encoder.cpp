#include "encoder.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace sm {

AVCodecContext* openVideoEncoder(int w, int h, int fps, bool globalHeader, bool noBFrames, std::string& name, int quality) {
    const char* names[] = {"libx264", "h264_mf", "h264_nvenc", "h264_qsv", "h264_amf", "libopenh264", "mpeg4"};
    for (const char* n : names) {
        const AVCodec* c = avcodec_find_encoder_by_name(n);
        if (!c) continue;
        AVCodecContext* e = avcodec_alloc_context3(c);
        e->width = w; e->height = h;
        e->time_base = AVRational{1, fps};
        e->framerate = AVRational{fps, 1};
        e->pix_fmt = AV_PIX_FMT_YUV420P;
        e->gop_size = noBFrames ? fps : fps * 2;   // replay buffer: a keyframe every second
        // generous: ASCII art has lots of edges
        e->bit_rate = int64_t(w) * h * fps / (quality <= 0 ? 14 : quality == 1 ? 6 : 3);
        if (noBFrames) e->max_b_frames = 0;
        if (globalHeader) e->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        AVDictionary* o = nullptr;
        if (std::string(n) == "libx264") {
            av_dict_set(&o, "preset", "veryfast", 0);
            av_dict_set(&o, "crf", noBFrames ? "20" : quality <= 0 ? "24" : quality == 1 ? "18" : "14", 0);
            if (noBFrames) av_dict_set(&o, "bf", "0", 0);
        }
        int r = avcodec_open2(e, c, &o);
        av_dict_free(&o);
        if (r == 0) { name = n; return e; }
        avcodec_free_context(&e);
    }
    return nullptr;
}

bool AacTrack::add(AVFormatContext* fmt) {
    const AVCodec* c = avcodec_find_encoder(AV_CODEC_ID_AAC);
    if (!c) return false;
    enc_ = avcodec_alloc_context3(c);
    enc_->sample_fmt = AV_SAMPLE_FMT_FLTP;
    enc_->sample_rate = 48000;
    enc_->bit_rate = 192000;
    enc_->time_base = AVRational{1, 48000};
    av_channel_layout_default(&enc_->ch_layout, 2);
    if (fmt->oformat->flags & AVFMT_GLOBALHEADER) enc_->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (avcodec_open2(enc_, c, nullptr) < 0) { avcodec_free_context(&enc_); return false; }
    fmt_ = fmt;
    st_ = avformat_new_stream(fmt, nullptr);
    st_->time_base = enc_->time_base;
    avcodec_parameters_from_context(st_->codecpar, enc_);
    fr_ = av_frame_alloc();
    fr_->format = AV_SAMPLE_FMT_FLTP;
    fr_->sample_rate = 48000;
    fr_->nb_samples = enc_->frame_size;
    av_channel_layout_default(&fr_->ch_layout, 2);
    av_frame_get_buffer(fr_, 0);
    pkt_ = av_packet_alloc();
    pts_ = 0;
    return true;
}
void AacTrack::send(int n) {
    if (n > 0) {
        av_frame_make_writable(fr_);
        float *l = reinterpret_cast<float*>(fr_->data[0]), *r = reinterpret_cast<float*>(fr_->data[1]);
        for (int i = 0; i < enc_->frame_size; ++i) { l[i] = i < n ? fifo_[size_t(i) * 2] : 0; r[i] = i < n ? fifo_[size_t(i) * 2 + 1] : 0; }
        fifo_.erase(fifo_.begin(), fifo_.begin() + size_t(n) * 2);
        fr_->pts = pts_;
        pts_ += enc_->frame_size;
    }
    if (avcodec_send_frame(enc_, n > 0 ? fr_ : nullptr) < 0) return;
    while (avcodec_receive_packet(enc_, pkt_) == 0) {
        av_packet_rescale_ts(pkt_, enc_->time_base, st_->time_base);
        pkt_->stream_index = st_->index;
        av_interleaved_write_frame(fmt_, pkt_);
    }
}
void AacTrack::write(const float* s, int n) {
    if (!enc_) return;
    fifo_.insert(fifo_.end(), s, s + size_t(n) * 2);
    while (int(fifo_.size() / 2) >= enc_->frame_size) send(enc_->frame_size);
}
void AacTrack::finish() {
    if (!enc_) return;
    if (!fifo_.empty()) send(int(fifo_.size() / 2));
    send(0);
}
void AacTrack::close() {
    if (fr_) av_frame_free(&fr_);
    if (pkt_) av_packet_free(&pkt_);
    if (enc_) avcodec_free_context(&enc_);
    fifo_.clear();
    fmt_ = nullptr; st_ = nullptr;
}

struct Encoder::Impl {
    struct Item { std::vector<uint8_t> px; std::vector<float> snd; int64_t index; };
    AacTrack aac;
    AVFormatContext* fmt = nullptr;
    AVCodecContext* enc = nullptr;
    AVStream* st = nullptr;
    SwsContext* sws = nullptr;
    AVFrame* yuv = nullptr;
    AVPacket* pkt = nullptr;
    int w = 0, h = 0;
    int64_t nextPts = 0;
    std::atomic<int> written{0};
    std::string codec;

    std::thread thread;
    std::mutex mu;
    std::condition_variable cv, space;
    std::deque<Item> queue;
    size_t frames = 0;           // pictures waiting
    bool quit = false, open = false;
    static constexpr size_t kMaxQueue = 8;

    void drain() {
        while (avcodec_receive_packet(enc, pkt) == 0) {
            av_packet_rescale_ts(pkt, enc->time_base, st->time_base);
            pkt->stream_index = st->index;
            av_interleaved_write_frame(fmt, pkt);
        }
    }
    void encodeOne(const std::vector<uint8_t>& rgba, int64_t index) {
        av_frame_make_writable(yuv);
        const uint8_t* src[4] = {rgba.data(), nullptr, nullptr, nullptr};
        int stride[4] = {w * 4, 0, 0, 0};
        sws_scale(sws, src, stride, 0, h, yuv->data, yuv->linesize);
        if (index >= 0) nextPts = std::max(nextPts, index);
        yuv->pts = nextPts++;
        if (avcodec_send_frame(enc, yuv) == 0) drain();
        written++;
    }
    void run() {
        while (true) {
            Item f;
            {
                std::unique_lock<std::mutex> lk(mu);
                cv.wait(lk, [&] { return quit || !queue.empty(); });
                if (queue.empty() && quit) break;
                f = std::move(queue.front());
                queue.pop_front();
                if (!f.px.empty()) --frames;
            }
            space.notify_all();
            if (!f.px.empty()) encodeOne(f.px, f.index);
            if (!f.snd.empty()) aac.write(f.snd.data(), int(f.snd.size() / 2));
        }
    }
    void cleanup() {
        aac.close();
        if (sws) sws_freeContext(sws);
        if (yuv) av_frame_free(&yuv);
        if (pkt) av_packet_free(&pkt);
        if (enc) avcodec_free_context(&enc);
        if (fmt) {
            if (!(fmt->oformat->flags & AVFMT_NOFILE) && fmt->pb) avio_closep(&fmt->pb);
            avformat_free_context(fmt);
        }
        sws = nullptr; yuv = nullptr; pkt = nullptr; enc = nullptr; fmt = nullptr; st = nullptr;
        open = false;
    }
};

Encoder::Encoder() : d_(new Impl) {}
Encoder::~Encoder() { close(); }
bool Encoder::isOpen() const { return d_->open; }
int Encoder::framesWritten() const { return d_->written; }
const std::string& Encoder::codecName() const { return d_->codec; }

bool Encoder::open(const std::string& path, int w, int h, int fps, bool sound, int quality, std::string& err) {
    close();
    Impl& d = *d_;
    d.w = w & ~1; d.h = h & ~1;
    d.nextPts = 0; d.written = 0;
    if (avformat_alloc_output_context2(&d.fmt, nullptr, "mp4", path.c_str()) < 0 || !d.fmt) {
        err = "Could not create MP4 container";
        return false;
    }
    d.enc = openVideoEncoder(d.w, d.h, fps, (d.fmt->oformat->flags & AVFMT_GLOBALHEADER) != 0, false, d.codec, quality);
    const AVCodec* codec = d.enc ? d.enc->codec : nullptr;
    if (!codec) { err = "No H.264/MPEG-4 encoder available"; d.cleanup(); return false; }
    d.st = avformat_new_stream(d.fmt, nullptr);
    avcodec_parameters_from_context(d.st->codecpar, d.enc);
    d.st->time_base = d.enc->time_base;
    if (sound) d.aac.add(d.fmt);
    d.queue.clear(); d.frames = 0;
    if (!(d.fmt->oformat->flags & AVFMT_NOFILE) && avio_open(&d.fmt->pb, path.c_str(), AVIO_FLAG_WRITE) < 0) {
        err = "Could not write " + path;
        d.cleanup();
        return false;
    }
    if (avformat_write_header(d.fmt, nullptr) < 0) { err = "Could not write MP4 header"; d.cleanup(); return false; }
    d.sws = sws_getContext(d.w, d.h, AV_PIX_FMT_RGBA, d.w, d.h, AV_PIX_FMT_YUV420P, SWS_BICUBIC, nullptr, nullptr, nullptr);
    d.yuv = av_frame_alloc();
    d.yuv->format = AV_PIX_FMT_YUV420P; d.yuv->width = d.w; d.yuv->height = d.h;
    av_frame_get_buffer(d.yuv, 0);
    d.pkt = av_packet_alloc();
    d.quit = false;
    d.open = true;
    d.thread = std::thread(&Impl::run, &d);
    return true;
}

bool Encoder::push(const uint8_t* rgba, bool block, int64_t index) {
    Impl& d = *d_;
    if (!d.open) return false;
    // rgba may be wider/taller by 1px if the size was odd: copy the even-sized region
    std::vector<uint8_t> f(size_t(d.w) * d.h * 4);
    for (int y = 0; y < d.h; ++y) std::copy_n(rgba + size_t(y) * d.w * 4, size_t(d.w) * 4, &f[size_t(y) * d.w * 4]);
    std::unique_lock<std::mutex> lk(d.mu);
    if (d.frames >= Impl::kMaxQueue) {
        if (!block) return false;
        d.space.wait(lk, [&] { return d.frames < Impl::kMaxQueue; });
    }
    ++d.frames;
    d.queue.push_back({std::move(f), {}, index});
    lk.unlock();
    d.cv.notify_one();
    return true;
}

void Encoder::pushAudio(const float* s, int n) {
    Impl& d = *d_;
    if (!d.open || n <= 0) return;
    { std::lock_guard<std::mutex> lk(d.mu); d.queue.push_back({{}, std::vector<float>(s, s + size_t(n) * 2), -1}); }
    d.cv.notify_one();
}

void Encoder::close() {
    Impl& d = *d_;
    if (!d.open) return;
    {
        std::lock_guard<std::mutex> lk(d.mu);
        d.quit = true;
    }
    d.cv.notify_all();
    if (d.thread.joinable()) d.thread.join();
    avcodec_send_frame(d.enc, nullptr);
    d.drain();
    d.aac.finish();
    av_write_trailer(d.fmt);
    d.cleanup();
}

}  // namespace sm
