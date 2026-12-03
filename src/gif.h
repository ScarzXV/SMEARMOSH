#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace sm {

// Animated GIF writer. Frames go through FFmpeg's fps -> scale -> palettegen/paletteuse
// filters (a fresh palette per frame keeps colours accurate) and loop forever.
class GifWriter {
public:
    GifWriter();
    ~GifWriter();
    // srcFps: rate frames are pushed at. gifFps: output rate. maxW: 0 = keep width.
    bool open(const std::string& path, int w, int h, int srcFps, int gifFps, int maxW, std::string& err);
    bool push(const uint8_t* rgbaTopFirst);
    void close();
    bool isOpen() const;
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace sm
