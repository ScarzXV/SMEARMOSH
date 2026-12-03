#include "gif.h"

#include <cstdio>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
}

namespace sm {

struct GifWriter::Impl {
    AVFilterGraph* graph = nullptr;
    AVFilterContext* src = nullptr;
    AVFilterContext* sink = nullptr;
    AVCodecContext* enc = nullptr;
    AVFormatContext* fmt = nullptr;
    AVStream* st = nullptr;
    AVFrame* in = nullptr;
    AVFrame* out = nullptr;
    AVPacket* pkt = nullptr;
    int w = 0, h = 0;
    int64_t pts = 0;
    bool open = false, headerDone = false;
    std::string path, err;

    void writePackets() {
        while (avcodec_receive_packet(enc, pkt) == 0) {
            av_packet_rescale_ts(pkt, enc->time_base, st->time_base);
            pkt->stream_index = 0;
            av_interleaved_write_frame(fmt, pkt);
        }
    }
    // Pull filtered (palettized) frames, open the encoder on the first one, encode.
    bool drain() {
        while (true) {
            int r = av_buffersink_get_frame(sink, out);
            if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return true;
            if (r < 0) return false;
            if (!enc && !openEncoder()) { av_frame_unref(out); return false; }
            out->pict_type = AV_PICTURE_TYPE_NONE;
            if (avcodec_send_frame(enc, out) == 0) writePackets();
            av_frame_unref(out);
        }
    }
    bool openEncoder() {
        const AVCodec* c = avcodec_find_encoder(AV_CODEC_ID_GIF);
        if (!c) { err = "No GIF encoder"; return false; }
        enc = avcodec_alloc_context3(c);
        enc->width = av_buffersink_get_w(sink);
        enc->height = av_buffersink_get_h(sink);
        enc->time_base = av_buffersink_get_time_base(sink);
        enc->pix_fmt = AV_PIX_FMT_PAL8;
        if (fmt->oformat->flags & AVFMT_GLOBALHEADER) enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        if (avcodec_open2(enc, c, nullptr) < 0) { err = "Could not open GIF encoder"; return false; }
        st = avformat_new_stream(fmt, nullptr);
        avcodec_parameters_from_context(st->codecpar, enc);
        st->time_base = enc->time_base;
        if (avio_open(&fmt->pb, path.c_str(), AVIO_FLAG_WRITE) < 0) { err = "Could not write " + path; return false; }
        AVDictionary* o = nullptr;
        av_dict_set(&o, "loop", "0", 0);   // loop forever
        int r = avformat_write_header(fmt, &o);
        av_dict_free(&o);
        if (r < 0) { err = "Could not write GIF header"; return false; }
        headerDone = true;
        return true;
    }
    void cleanup() {
        if (graph) avfilter_graph_free(&graph);
        if (enc) avcodec_free_context(&enc);
        if (fmt) {
            if (fmt->pb) avio_closep(&fmt->pb);
            avformat_free_context(fmt);
        }
        if (in) av_frame_free(&in);
        if (out) av_frame_free(&out);
        if (pkt) av_packet_free(&pkt);
        fmt = nullptr; st = nullptr; src = sink = nullptr;
        open = headerDone = false;
    }
};

GifWriter::GifWriter() : d_(new Impl) {}
GifWriter::~GifWriter() { close(); }
bool GifWriter::isOpen() const { return d_->open; }

bool GifWriter::open(const std::string& path, int w, int h, int srcFps, int gifFps, int maxW, std::string& err) {
    close();
    Impl& d = *d_;
    d.w = w; d.h = h; d.pts = 0; d.path = path;
    if (avformat_alloc_output_context2(&d.fmt, nullptr, "gif", path.c_str()) < 0 || !d.fmt) { err = "Could not create GIF"; return false; }
    d.graph = avfilter_graph_alloc();
    char args[256];
    std::snprintf(args, sizeof args, "video_size=%dx%d:pix_fmt=%d:time_base=1/%d:pixel_aspect=1/1", w, h,
                  int(AV_PIX_FMT_RGBA), srcFps);
    if (avfilter_graph_create_filter(&d.src, avfilter_get_by_name("buffer"), "in", args, nullptr, d.graph) < 0 ||
        avfilter_graph_create_filter(&d.sink, avfilter_get_by_name("buffersink"), "out", nullptr, nullptr, d.graph) < 0) {
        err = "Could not set up GIF filters";
        d.cleanup();
        return false;
    }
    char chain[512];
    std::string scale = (maxW > 0 && maxW < w) ? ",scale=" + std::to_string(maxW) + ":-2:flags=lanczos" : "";
    std::snprintf(chain, sizeof chain,
                  "fps=%d%s,split[a][b];[a]palettegen=stats_mode=single:max_colors=256[p];[b][p]paletteuse=new=1:dither=sierra2_4a",
                  gifFps, scale.c_str());
    AVFilterInOut* outputs = avfilter_inout_alloc();
    AVFilterInOut* inputs = avfilter_inout_alloc();
    outputs->name = av_strdup("in"); outputs->filter_ctx = d.src; outputs->pad_idx = 0; outputs->next = nullptr;
    inputs->name = av_strdup("out"); inputs->filter_ctx = d.sink; inputs->pad_idx = 0; inputs->next = nullptr;
    int r = avfilter_graph_parse_ptr(d.graph, chain, &inputs, &outputs, nullptr);
    avfilter_inout_free(&inputs);
    avfilter_inout_free(&outputs);
    if (r < 0 || avfilter_graph_config(d.graph, nullptr) < 0) { err = "Could not build GIF filter graph"; d.cleanup(); return false; }
    d.in = av_frame_alloc();
    d.out = av_frame_alloc();
    d.pkt = av_packet_alloc();
    d.open = true;
    return true;
}

bool GifWriter::push(const uint8_t* rgba) {
    Impl& d = *d_;
    if (!d.open) return false;
    av_frame_unref(d.in);
    d.in->format = AV_PIX_FMT_RGBA;
    d.in->width = d.w;
    d.in->height = d.h;
    if (av_frame_get_buffer(d.in, 0) < 0) return false;
    for (int y = 0; y < d.h; ++y) std::memcpy(d.in->data[0] + size_t(y) * d.in->linesize[0], rgba + size_t(y) * d.w * 4, size_t(d.w) * 4);
    d.in->pts = d.pts++;
    if (av_buffersrc_add_frame_flags(d.src, d.in, 0) < 0) return false;
    return d.drain();
}

void GifWriter::close() {
    Impl& d = *d_;
    if (!d.open) return;
    if (av_buffersrc_add_frame_flags(d.src, nullptr, 0) < 0) {}   // EOF: flush the fps filter
    d.drain();
    if (d.enc) {
        avcodec_send_frame(d.enc, nullptr);
        d.writePackets();
    }
    if (d.headerDone) av_write_trailer(d.fmt);
    d.cleanup();
}

}  // namespace sm
