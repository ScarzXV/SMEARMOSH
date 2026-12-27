#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct AVCodecContext;
struct AVFormatContext;
struct AVStream;
struct AVFrame;
struct AVPacket;

namespace sm {

// Opens the best available H.264 encoder (falls back to MPEG-4). nullptr if none.
AVCodecContext* openVideoEncoder(int w, int h, int fps, bool globalHeader, bool noBFrames, std::string& name, int quality = 1);

// AAC track fed with 48 kHz stereo float. Shared by exports, recordings and clips.
class AacTrack {
public:
    ~AacTrack() { close(); }
    bool add(AVFormatContext* fmt);                  // before the header is written
    void write(const float* stereo, int n);          // after the header
    void finish();
    void close();
    bool active() const { return enc_ != nullptr; }
private:
    void send(int n);
    AVFormatContext* fmt_ = nullptr;
    AVCodecContext* enc_ = nullptr;
    AVStream* st_ = nullptr;
    AVFrame* fr_ = nullptr;
    AVPacket* pkt_ = nullptr;
    std::vector<float> fifo_;
    int64_t pts_ = 0;
};

// MP4 (H.264 if available) writer. push() copies the frame and encodes on a worker thread.
class Encoder {
public:
    Encoder();
    ~Encoder();
    bool open(const std::string& path, int w, int h, int fps, bool sound, int quality, std::string& err);
    // rgba: w*h*4, TOP row first. block=true waits for queue space (offline export),
    // otherwise frames are dropped when the encoder falls behind (live recording).
    // index: frame number, so a dropped frame leaves a gap instead of shifting the sound. -1 = next.
    bool push(const uint8_t* rgba, bool block, int64_t index = -1);
    void pushAudio(const float* stereo, int n);   // 48 kHz, copied
    void close();   // flushes and finalizes the file
    bool isOpen() const;
    int framesWritten() const;
    const std::string& codecName() const;
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace sm
