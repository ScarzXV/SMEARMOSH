#include "audio.h"
#include <algorithm>
#include <cmath>
#include <cstring>

#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#include "miniaudio.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}

namespace sm {

struct AudioReader::Impl {
    AVFormatContext* fmt = nullptr;
    AVCodecContext* dec = nullptr;
    SwrContext* swr = nullptr;
    AVPacket* pkt = nullptr;
    AVFrame* fr = nullptr;
    int st = -1;
    double origin = 0, tb = 0;
    std::vector<float> buf;      // stereo
    int64_t at = 0;              // sample index of buf[0]
    bool synced = false, eof = false, flushed = false;

    void close() {
        if (swr) swr_free(&swr);
        if (fr) av_frame_free(&fr);
        if (pkt) av_packet_free(&pkt);
        if (dec) avcodec_free_context(&dec);
        if (fmt) avformat_close_input(&fmt);
        st = -1; buf.clear(); synced = eof = flushed = false;
    }
    int64_t end() const { return at + int64_t(buf.size() / 2); }

    bool more() {   // decodes one more frame into buf
        if (eof) return false;
        for (;;) {
            const int r = avcodec_receive_frame(dec, fr);
            if (r == 0) break;
            if (r != AVERROR(EAGAIN) || flushed) { eof = true; return false; }
            for (;;) {
                if (av_read_frame(fmt, pkt) < 0) { avcodec_send_packet(dec, nullptr); flushed = true; break; }
                const bool mine = pkt->stream_index == st;
                if (mine) avcodec_send_packet(dec, pkt);
                av_packet_unref(pkt);
                if (mine) break;
            }
        }
        if (!synced) {
            const int64_t ts = fr->best_effort_timestamp;
            if (ts != AV_NOPTS_VALUE) at = int64_t(std::llround((ts * tb - origin) * kRate));
            synced = true;
        }
        const int cap = int(av_rescale_rnd(swr_get_delay(swr, fr->sample_rate) + fr->nb_samples, kRate, fr->sample_rate, AV_ROUND_UP)) + 32;
        const size_t old = buf.size();
        buf.resize(old + size_t(cap) * 2);
        uint8_t* o[1] = {reinterpret_cast<uint8_t*>(buf.data() + old)};
        const int got = swr_convert(swr, o, cap, (const uint8_t**)fr->extended_data, fr->nb_samples);
        buf.resize(old + size_t(std::max(0, got)) * 2);
        av_frame_unref(fr);
        return true;
    }
    void seek(int64_t s) {
        const int64_t ts = int64_t((double(s) / kRate + origin - 0.05) / tb);
        if (av_seek_frame(fmt, st, ts, AVSEEK_FLAG_BACKWARD) < 0) av_seek_frame(fmt, st, 0, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(dec);
        swr_init(swr);
        buf.clear();
        at = s;
        synced = eof = flushed = false;
    }
};

AudioReader::AudioReader() : d_(new Impl) {}
AudioReader::~AudioReader() { d_->close(); }
bool AudioReader::ended() const { return d_->eof; }

bool AudioReader::open(const std::string& path) {
    Impl& d = *d_;
    d.close();
    if (avformat_open_input(&d.fmt, path.c_str(), nullptr, nullptr) < 0) return false;
    if (avformat_find_stream_info(d.fmt, nullptr) < 0) { d.close(); return false; }
    const AVCodec* c = nullptr;
    d.st = av_find_best_stream(d.fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &c, 0);
    if (d.st < 0 || !c) { d.close(); return false; }
    AVStream* s = d.fmt->streams[d.st];
    d.dec = avcodec_alloc_context3(c);
    avcodec_parameters_to_context(d.dec, s->codecpar);
    d.dec->pkt_timebase = s->time_base;
    if (avcodec_open2(d.dec, c, nullptr) < 0) { d.close(); return false; }
    AVChannelLayout out = AV_CHANNEL_LAYOUT_STEREO, in{};
    if (d.dec->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC) av_channel_layout_default(&in, std::max(1, d.dec->ch_layout.nb_channels));
    else av_channel_layout_copy(&in, &d.dec->ch_layout);
    const int r = swr_alloc_set_opts2(&d.swr, &out, AV_SAMPLE_FMT_FLT, kRate, &in, d.dec->sample_fmt, d.dec->sample_rate, 0, nullptr);
    av_channel_layout_uninit(&in);
    if (r < 0 || swr_init(d.swr) < 0) { d.close(); return false; }
    d.pkt = av_packet_alloc();
    d.fr = av_frame_alloc();
    d.tb = av_q2d(s->time_base);
    // same zero point as the picture, so sound stays in sync
    const int v = av_find_best_stream(d.fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    const AVStream* ref = v >= 0 && !(d.fmt->streams[v]->disposition & AV_DISPOSITION_ATTACHED_PIC) ? d.fmt->streams[v] : s;
    d.origin = ref->start_time != AV_NOPTS_VALUE ? ref->start_time * av_q2d(ref->time_base) : 0;
    return true;
}

void AudioReader::read(int64_t s, float* out, int n) {
    Impl& d = *d_;
    std::memset(out, 0, size_t(n) * 8);
    if (!d.dec) return;
    if (s < d.at || s > d.end() + kRate) d.seek(std::max<int64_t>(0, s));
    while (d.end() < s + n) {
        if (!d.more()) break;
        if (d.end() <= s && d.buf.size() > size_t(kRate)) { d.at = d.end(); d.buf.clear(); }
    }
    const int64_t a = std::max(s, d.at), b = std::min(s + n, d.end());
    if (b > a) std::memcpy(out + (a - s) * 2, d.buf.data() + (a - d.at) * 2, size_t(b - a) * 8);
    const int64_t drop = std::min<int64_t>(s + n - 256 - d.at, int64_t(d.buf.size() / 2));   // keep a little for resampling
    if (drop > 4096) { d.buf.erase(d.buf.begin(), d.buf.begin() + drop * 2); d.at += drop; }
}

void Mixer::mix(const Project& p, double t, float* out, int n) {
    std::memset(out, 0, size_t(n) * 8);
    const double t1 = t + double(n) / kRate;
    ++tick_;
    for (auto& tr : p.tracks) {
        if (tr.kind == TrackKind::Fx || tr.kind == TrackKind::Lyrics || tr.muted) continue;
        for (auto& c : tr.clips) {
            if (c.off || c.muted || c.volume <= 0 || c.end() <= t || c.start >= t1) continue;
            const Media* m = p.findMedia(c.media);
            if (!m || !m->audio) continue;
            R& r = readers_[c.id];
            if (!r.r || r.path != m->path) { r.r.reset(new AudioReader); r.path = m->path; r.ok = r.r->open(m->path); }
            r.used = tick_;
            if (!r.ok) continue;
            const int i0 = std::max(0, int(std::ceil((c.start - t) * kRate - 1e-3))), i1 = std::min(n, int(std::ceil((c.end() - t) * kRate - 1e-3)));
            if (i1 <= i0) continue;
            const double src = (c.in + (t + double(i0) / kRate - c.start) * c.speed) * kRate;
            auto gain = [&](int i) { return c.volume * c.fade(t + double(i) / kRate); };
            const float g0 = gain(i0), g1 = gain(i1 - 1);
            const float dg = (g1 - g0) / std::max(1, i1 - i0 - 1);
            if (std::fabs(c.speed - 1) < 1e-4f) {
                tmp_.resize(size_t(i1 - i0) * 2);
                r.r->read(std::llround(src), tmp_.data(), i1 - i0);
                for (int i = i0; i < i1; ++i) {
                    const float g = g0 + dg * (i - i0);
                    out[i * 2] += tmp_[(i - i0) * 2] * g; out[i * 2 + 1] += tmp_[(i - i0) * 2 + 1] * g;
                }
            } else {
                const int64_t s0 = int64_t(std::floor(src));
                const int need = int((i1 - i0) * double(c.speed)) + 3;
                tmp_.resize(size_t(need) * 2);
                r.r->read(s0, tmp_.data(), need);
                for (int i = i0; i < i1; ++i) {
                    const double x = src - s0 + (i - i0) * double(c.speed);
                    const int k = std::min(need - 2, int(x));
                    const float f = float(x - k), g = g0 + dg * (i - i0);
                    for (int ch = 0; ch < 2; ++ch) out[i * 2 + ch] += (tmp_[k * 2 + ch] * (1 - f) + tmp_[(k + 1) * 2 + ch] * f) * g;
                }
            }
        }
    }
    for (int i = 0; i < n * 2; ++i) {   // soft limit instead of hard clipping
        const float v = out[i], a = std::fabs(v);
        if (a > 0.9f) out[i] = std::copysign(0.9f + 0.1f * std::tanh((a - 0.9f) * 10.0f), v);
    }
    while (readers_.size() > 24) {
        auto old = readers_.begin();
        for (auto it = readers_.begin(); it != readers_.end(); ++it) if (it->second.used < old->second.used) old = it;
        readers_.erase(old);
    }
}

struct AudioOut::Impl { ma_device dev; std::function<void(float*, int)> fill; };
AudioOut::AudioOut() : d_(new Impl) {}
AudioOut::~AudioOut() { stop(); }
bool AudioOut::start(std::function<void(float*, int)> fill) {
    if (on_) return true;
    d_->fill = std::move(fill);
    ma_device_config c = ma_device_config_init(ma_device_type_playback);
    c.playback.format = ma_format_f32;
    c.playback.channels = 2;
    c.sampleRate = kRate;
    c.pUserData = d_.get();
    c.dataCallback = [](ma_device* d, void* o, const void*, ma_uint32 n) { static_cast<Impl*>(d->pUserData)->fill(static_cast<float*>(o), int(n)); };
    if (ma_device_init(nullptr, &c, &d_->dev) != MA_SUCCESS) return false;
    latency_ = std::min(0.2, double(d_->dev.playback.internalPeriodSizeInFrames) * d_->dev.playback.internalPeriods / std::max(1u, d_->dev.playback.internalSampleRate));
    if (ma_device_start(&d_->dev) != MA_SUCCESS) { ma_device_uninit(&d_->dev); return false; }
    return on_ = true;
}
void AudioOut::stop() { if (on_) { ma_device_uninit(&d_->dev); on_ = false; } }

std::vector<uint8_t> audioPeaks(const std::string& path, double dur, const std::atomic<bool>& quit) {
    std::vector<uint8_t> out;
    AudioReader r;
    if (!r.open(path)) return out;
    const int step = kRate / 100, block = 100;
    std::vector<float> b(size_t(step) * block * 2);
    const int64_t total = int64_t(dur * 100) + 1;
    out.reserve(size_t(total));
    while (!quit && int64_t(out.size()) < total) {
        r.read(int64_t(out.size()) * step, b.data(), step * block);
        for (int k = 0; k < block; ++k) {
            float m = 0;
            for (int i = 0; i < step * 2; ++i) m = std::max(m, std::fabs(b[size_t(k) * step * 2 + i]));
            out.push_back(uint8_t(std::min(1.0f, m) * 255));
        }
        if (r.ended()) break;
    }
    return out;
}

}  // namespace sm
