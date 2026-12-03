#include "decoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavdevice/avdevice.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace sm {

static const int kMaxDecodeLong = 1920;

static void ensureDevices() {
    static bool done = false;
    if (!done) { avdevice_register_all(); done = true; }
}

static const char* cameraFormatName() {
#if defined(_WIN32)
    return "dshow";
#elif defined(__APPLE__)
    return "avfoundation";
#else
    return "v4l2";
#endif
}

std::vector<CameraInfo> listCameras() {
    ensureDevices();
    std::vector<CameraInfo> out;
    const AVInputFormat* fmt = av_find_input_format(cameraFormatName());
    if (!fmt) return out;
    AVDeviceInfoList* list = nullptr;
    if (avdevice_list_input_sources(fmt, nullptr, nullptr, &list) >= 0 && list) {
        for (int i = 0; i < list->nb_devices; ++i) {
            AVDeviceInfo* d = list->devices[i];
            bool video = d->nb_media_types == 0;
            for (int k = 0; k < d->nb_media_types; ++k)
                if (d->media_types[k] == AVMEDIA_TYPE_VIDEO) video = true;
            if (!video || !d->device_name) continue;
            CameraInfo c;
            c.label = d->device_description ? d->device_description : d->device_name;
#if defined(_WIN32)
            c.id = std::string("video=") + d->device_name;
#elif defined(__APPLE__)
            c.id = std::to_string(i);
#else
            c.id = d->device_name;
#endif
            out.push_back(c);
        }
        avdevice_free_list_devices(&list);
    }
    return out;
}

struct Decoder::Impl {
    AVFormatContext* fmt = nullptr;
    AVCodecContext* dec = nullptr;
    SwsContext* sws = nullptr;
    AVPacket* pkt = nullptr;
    AVFrame* frame = nullptr;
    int stream = -1, outW = 0, outH = 0, swsInW = 0, swsInH = 0, swsFmt = -1;
    double timeBase = 0, fps = 30, duration = 0, lastPts = 0;
    bool eofSent = false;

    void reset() {
        if (sws) sws_freeContext(sws);
        if (frame) av_frame_free(&frame);
        if (pkt) av_packet_free(&pkt);
        if (dec) avcodec_free_context(&dec);
        if (fmt) avformat_close_input(&fmt);
        sws = nullptr; frame = nullptr; pkt = nullptr; dec = nullptr; fmt = nullptr;
        stream = -1; swsFmt = -1; lastPts = 0; eofSent = false;
    }

    bool setup(std::string& err) {
        if (avformat_find_stream_info(fmt, nullptr) < 0) { err = "No stream info"; return false; }
        const AVCodec* codec = nullptr;
        stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
        if (stream < 0 || !codec) { err = "No video stream"; return false; }
        AVStream* st = fmt->streams[stream];
        dec = avcodec_alloc_context3(codec);
        avcodec_parameters_to_context(dec, st->codecpar);
        dec->thread_count = 0;
        if (avcodec_open2(dec, codec, nullptr) < 0) { err = "Could not open decoder"; return false; }
        pkt = av_packet_alloc();
        frame = av_frame_alloc();
        timeBase = av_q2d(st->time_base);
        AVRational fr = av_guess_frame_rate(fmt, st, nullptr);
        fps = fr.num > 0 ? av_q2d(fr) : 30.0;
        if (fps < 1 || fps > 240) fps = 30;
        duration = fmt->duration > 0 ? fmt->duration / double(AV_TIME_BASE) : 0;
        return true;
    }

    bool convert(Frame& out) {
        if (!sws || swsInW != frame->width || swsInH != frame->height || swsFmt != frame->format) {
            if (sws) sws_freeContext(sws);
            swsInW = frame->width; swsInH = frame->height; swsFmt = frame->format;
            outW = swsInW; outH = swsInH;
            int lng = outW > outH ? outW : outH;
            if (lng > kMaxDecodeLong) { outW = outW * kMaxDecodeLong / lng; outH = outH * kMaxDecodeLong / lng; }
            outW = outW < 2 ? 2 : outW & ~1;
            outH = outH < 2 ? 2 : outH & ~1;
            sws = sws_getContext(swsInW, swsInH, (AVPixelFormat)swsFmt, outW, outH, AV_PIX_FMT_RGBA,
                                 SWS_BILINEAR, nullptr, nullptr, nullptr);
            if (!sws) return false;
        }
        out.w = outW; out.h = outH;
        out.rgba.resize(size_t(outW) * outH * 4);
        uint8_t* dst[4] = {out.rgba.data(), nullptr, nullptr, nullptr};
        int stride[4] = {outW * 4, 0, 0, 0};
        sws_scale(sws, frame->data, frame->linesize, 0, frame->height, dst, stride);
        return true;
    }
};

Decoder::Decoder() : d_(new Impl) {}
Decoder::~Decoder() { d_->reset(); }
void Decoder::close() { d_->reset(); }
bool Decoder::isOpen() const { return d_->dec != nullptr; }
double Decoder::fps() const { return d_->fps; }
double Decoder::duration() const { return d_->duration; }

bool Decoder::openFile(const std::string& path, std::string& err) {
    d_->reset();
    if (avformat_open_input(&d_->fmt, path.c_str(), nullptr, nullptr) < 0) {
        err = "Could not open file";
        d_->reset();
        return false;
    }
    if (!d_->setup(err)) { d_->reset(); return false; }
    return true;
}

bool Decoder::openCamera(const CameraInfo& cam, std::string& err) {
    ensureDevices();
    d_->reset();
    const AVInputFormat* ifmt = av_find_input_format(cameraFormatName());
    if (!ifmt) { err = "Camera input not available in this FFmpeg build"; return false; }
    AVDictionary* opts = nullptr;
#if defined(_WIN32)
    av_dict_set(&opts, "rtbufsize", "128M", 0);
#elif defined(__APPLE__)
    av_dict_set(&opts, "framerate", "30", 0);
#endif
    int r = avformat_open_input(&d_->fmt, cam.id.c_str(), ifmt, &opts);
    av_dict_free(&opts);
    if (r < 0) { err = "Could not open camera (in use by another app?)"; d_->reset(); return false; }
    if (!d_->setup(err)) { d_->reset(); return false; }
    return true;
}

bool Decoder::read(Frame& out, double& pts) {
    Impl& d = *d_;
    if (!d.dec) return false;
    while (true) {
        int r = avcodec_receive_frame(d.dec, d.frame);
        if (r == 0) {
            int64_t ts = d.frame->best_effort_timestamp;
            d.lastPts = (ts == AV_NOPTS_VALUE) ? d.lastPts + 1.0 / d.fps : ts * d.timeBase;
            pts = d.lastPts;
            bool ok = d.convert(out);
            av_frame_unref(d.frame);
            return ok;
        }
        if (r != AVERROR(EAGAIN)) return false;   // EOF or error
        if (d.eofSent) return false;
        while (true) {
            int rr = av_read_frame(d.fmt, d.pkt);
            if (rr == AVERROR(EAGAIN)) continue;
            if (rr < 0) { avcodec_send_packet(d.dec, nullptr); d.eofSent = true; break; }
            if (d.pkt->stream_index == d.stream) {
                avcodec_send_packet(d.dec, d.pkt);
                av_packet_unref(d.pkt);
                break;
            }
            av_packet_unref(d.pkt);
        }
    }
}

bool Decoder::rewind() {
    Impl& d = *d_;
    if (!d.fmt) return false;
    if (av_seek_frame(d.fmt, d.stream, 0, AVSEEK_FLAG_BACKWARD) < 0 &&
        avformat_seek_file(d.fmt, -1, INT64_MIN, 0, 0, 0) < 0)
        return false;
    avcodec_flush_buffers(d.dec);
    d.eofSent = false;
    d.lastPts = 0;
    return true;
}

}  // namespace sm
