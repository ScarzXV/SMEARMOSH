#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct AVCodecContext;

namespace sm {

// Opens the best available H.264 encoder (falls back to MPEG-4). nullptr if none.
AVCodecContext* openVideoEncoder(int w, int h, int fps, bool globalHeader, bool noBFrames, std::string& name);

// MP4 (H.264 if available) writer. push() copies the frame and encodes on a worker thread.
class Encoder {
public:
    Encoder();
    ~Encoder();
    bool open(const std::string& path, int w, int h, int fps, std::string& err);
    // rgba: w*h*4, TOP row first. block=true waits for queue space (offline export),
    // otherwise frames are dropped when the encoder falls behind (live recording).
    bool push(const uint8_t* rgba, bool block);
    void close();   // flushes and finalizes the file
    bool isOpen() const;
    int framesWritten() const;
    const std::string& codecName() const;
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace sm
