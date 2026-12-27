#include "decoder.h"
#include <algorithm>
#include <cmath>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavdevice/avdevice.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dshow.h>
#endif

namespace sm {

static const int kMaxDecodeLong = 1920;

#if defined(_WIN32)
// Lists DirectShow cameras by reading only their names from the registry-backed property bag.
// FFmpeg's own listing instantiates every camera driver to query formats; some drivers
// (virtual cams, effect cams) crash or hang when loaded that way, which took the app down.
static std::vector<CameraInfo> listDshowCameras() {
    std::vector<CameraInfo> out;
    HRESULT ci = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ICreateDevEnum* de = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_ICreateDevEnum, (void**)&de))) {
        IEnumMoniker* em = nullptr;
        if (de->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, &em, 0) == S_OK && em) {
            IMoniker* m = nullptr;
            while (em->Next(1, &m, nullptr) == S_OK) {
                IPropertyBag* bag = nullptr;
                std::string name;
                if (SUCCEEDED(m->BindToStorage(nullptr, nullptr, IID_IPropertyBag, (void**)&bag))) {
                    VARIANT v;
                    VariantInit(&v);
                    if (SUCCEEDED(bag->Read(L"FriendlyName", &v, nullptr)) && v.vt == VT_BSTR && v.bstrVal) {
                        int n = WideCharToMultiByte(CP_UTF8, 0, v.bstrVal, -1, nullptr, 0, nullptr, nullptr);
                        name.assign(n > 0 ? n - 1 : 0, 0);
                        if (n > 1) WideCharToMultiByte(CP_UTF8, 0, v.bstrVal, -1, &name[0], n, nullptr, nullptr);
                    }
                    VariantClear(&v);
                    bag->Release();
                }
                m->Release();
                if (!name.empty()) out.push_back(CameraInfo{"video=" + name, name});
            }
            em->Release();
        }
        de->Release();
    }
    if (SUCCEEDED(ci)) CoUninitialize();
    return out;
}
#endif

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
#if defined(_WIN32)
    return listDshowCameras();
#endif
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

struct Decoder::Impl {  // (public so the static helpers can use it)
    AVFormatContext* fmt = nullptr;
    AVCodecContext* dec = nullptr;
    SwsContext* sws = nullptr;
    AVPacket* pkt = nullptr;
    AVFrame* frame = nullptr;
    int stream = -1, outW = 0, outH = 0, swsInW = 0, swsInH = 0, swsFmt = -1;
    double timeBase = 0, fps = 30, duration = 0, lastPts = 0;
    bool eofSent = false;
    int turn = 0;                 // clockwise quarter turns stored in the file (phone videos)
    Frame flat;
    AVFrame *cur = nullptr, *pend = nullptr;   // at(): frame on screen + the one after it
    double curPts = 0, pendPts = 0, shownPts = -1e18;
    bool haveCur = false, havePend = false;

    void reset() {
        if (cur) av_frame_free(&cur);
        if (pend) av_frame_free(&pend);
        haveCur = havePend = false; shownPts = -1e18; turn = 0;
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
        cur = av_frame_alloc();
        pend = av_frame_alloc();
        for (int i = 0; i < st->codecpar->nb_coded_side_data; ++i) {
            const AVPacketSideData& sd = st->codecpar->coded_side_data[i];
            if (sd.type != AV_PKT_DATA_DISPLAYMATRIX || sd.size < 36) continue;
            double a = av_display_rotation_get(reinterpret_cast<const int32_t*>(sd.data));   // counter-clockwise
            if (a == a) turn = ((int(std::lround(-a / 90.0)) % 4) + 4) % 4;
        }
        duration = fmt->duration > 0 ? fmt->duration / double(AV_TIME_BASE) : 0;
        return true;
    }

    bool convert(Frame& out) {
        if (!turn) return convertFlat(out);
        if (!convertFlat(flat)) return false;
        const int w = flat.w, h = flat.h;
        out.w = turn == 2 ? w : h; out.h = turn == 2 ? h : w;
        out.rgba.resize(size_t(w) * h * 4);
        const uint32_t* s = reinterpret_cast<const uint32_t*>(flat.rgba.data());
        uint32_t* d = reinterpret_cast<uint32_t*>(out.rgba.data());
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const uint32_t v = s[size_t(y) * w + x];
                if (turn == 1) d[size_t(x) * h + (h - 1 - y)] = v;
                else if (turn == 2) d[size_t(h - 1 - y) * w + (w - 1 - x)] = v;
                else d[size_t(w - 1 - x) * h + y] = v;
            }
        return true;
    }
    bool convertFlat(Frame& out) {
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

// Receives the next decoded frame into d.frame (caller converts or unrefs). pts in seconds.
static bool receiveFrame(Decoder::Impl& d, double& pts) {
    while (true) {
        int r = avcodec_receive_frame(d.dec, d.frame);
        if (r == 0) {
            int64_t ts = d.frame->best_effort_timestamp;
            d.lastPts = (ts == AV_NOPTS_VALUE) ? d.lastPts + 1.0 / d.fps : ts * d.timeBase;
            pts = d.lastPts;
            return true;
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

bool Decoder::read(Frame& out, double& pts) {
    Impl& d = *d_;
    if (!d.dec) return false;
    if (!receiveFrame(d, pts)) return false;
    bool ok = d.convert(out);
    av_frame_unref(d.frame);
    return ok;
}

double Decoder::startTime() const {
    if (!d_->fmt || d_->stream < 0) return 0;
    AVStream* st = d_->fmt->streams[d_->stream];
    return st->start_time != AV_NOPTS_VALUE ? st->start_time * d_->timeBase : 0.0;
}

bool Decoder::seekTo(double t, Frame& out, double& pts) {
    Impl& d = *d_;
    if (!d.fmt || !d.dec) return false;
    const double start = startTime();
    if (t < 0) t = 0;
    int64_t ts = int64_t((start + t) / d.timeBase);
    if (av_seek_frame(d.fmt, d.stream, ts, AVSEEK_FLAG_BACKWARD) < 0) return false;
    avcodec_flush_buffers(d.dec);
    d.eofSent = false;
    d.lastPts = start + t;
    const double target = start + t - 0.5 / d.fps;
    AVFrame* keep = av_frame_alloc();
    double keepPts = 0, p = 0;
    bool have = false, hit = false;
    // decode forward from the keyframe without converting, until the wanted frame
    for (int i = 0; i < 4000 && receiveFrame(d, p); ++i) {
        av_frame_unref(keep);
        av_frame_move_ref(keep, d.frame);
        keepPts = p;
        have = true;
        if (p >= target) { hit = true; break; }
    }
    bool ok = false;
    if (have) {
        av_frame_move_ref(d.frame, keep);
        ok = d.convert(out);
        av_frame_unref(d.frame);
        pts = keepPts;
    }
    av_frame_free(&keep);
    if (!hit) d.eofSent = true;   // ran into the end: next read() reports EOF
    return ok;
}

bool Decoder::at(double t, Frame& out, bool& changed) {
    Impl& d = *d_;
    changed = false;
    if (!d.dec) return false;
    const double want = startTime() + std::max(0.0, t) + 0.25 / d.fps;
    if (!d.haveCur || want < d.curPts || want > d.curPts + 1.5) {
        const bool back = !d.haveCur || want < d.curPts;
        // going forward, a seek only helps if it lands past where we already are; keep it for real jumps
        if (back || want > d.curPts + 1.5) {
            int64_t ts = int64_t((want - 0.25 / d.fps) / d.timeBase);
            if (av_seek_frame(d.fmt, d.stream, ts, AVSEEK_FLAG_BACKWARD) < 0) av_seek_frame(d.fmt, d.stream, 0, AVSEEK_FLAG_BACKWARD);
            avcodec_flush_buffers(d.dec);
            d.eofSent = false;
            d.haveCur = d.havePend = false;
            d.lastPts = want;
        }
    }
    for (int guard = 0; guard < 20000; ++guard) {
        if (d.havePend) {
            if (d.haveCur && d.pendPts > want) break;
            av_frame_unref(d.cur);
            av_frame_move_ref(d.cur, d.pend);
            d.curPts = d.pendPts;
            d.haveCur = true; d.havePend = false;
        }
        double p = 0;
        if (!receiveFrame(d, p)) break;   // end of the file: the last frame stays up
        av_frame_unref(d.pend);
        av_frame_move_ref(d.pend, d.frame);
        d.pendPts = p; d.havePend = true;
    }
    if (!d.haveCur) return false;
    if (d.curPts != d.shownPts || out.empty()) {
        std::swap(d.frame, d.cur);
        const bool ok = d.convert(out);
        std::swap(d.frame, d.cur);
        if (!ok) return false;
        d.shownPts = d.curPts;
        changed = true;
    }
    return true;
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
