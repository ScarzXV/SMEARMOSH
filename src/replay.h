#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace sm {

// Rolling "instant replay" buffer. Frames are encoded to H.264 as they arrive and the
// compressed packets for the last `maxSeconds` are kept in memory (~100 MB for 2 min at 720p).
// saveClip() writes the last N seconds to an MP4 on a background thread.
class ReplayBuffer {
public:
    ReplayBuffer();
    ~ReplayBuffer();
    bool start(int w, int h, int fps, int maxSeconds, std::string& err);
    void stop();
    bool running() const;
    int fps() const;
    // rgba: w*h*4, TOP row first. Never blocks; drops the frame if the encoder is busy.
    void push(const uint8_t* rgba, int64_t index);
    void pushAudio(const float* stereo, int n);   // 48 kHz, in step with the pictures
    double bufferedSeconds() const;
    // Starts writing the clip. Clip starts on a keyframe, so it can be up to 1 s longer.
    bool saveClip(double seconds, const std::string& path, std::string& err);
    bool saving() const;
    // Returns "" while nothing new; otherwise a one-shot status message for the UI.
    std::string takeResult();
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace sm
