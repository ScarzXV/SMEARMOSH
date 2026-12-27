#pragma once
// Sound: reading clips, mixing the timeline, and playing it.
#include "project.h"
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace sm {

constexpr int kRate = 48000;   // everything is mixed as 48 kHz stereo float

class AudioReader {
public:
    AudioReader();
    ~AudioReader();
    bool open(const std::string& path);
    // n stereo frames starting at source sample s; silence outside the file.
    void read(int64_t s, float* out, int n);
    bool ended() const;
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

class Mixer {
public:
    // Overwrites out with n stereo frames of the timeline starting at time t.
    void mix(const Project& p, double t, float* out, int n);
    void clear() { readers_.clear(); }
private:
    struct R { std::unique_ptr<AudioReader> r; std::string path; uint64_t used = 0; bool ok = false; };
    std::map<int, R> readers_;
    uint64_t tick_ = 0;
    std::vector<float> tmp_;
};

// Default output device. `fill` runs on the audio thread and must always write n stereo frames.
class AudioOut {
public:
    AudioOut();
    ~AudioOut();
    bool start(std::function<void(float*, int)> fill);
    void stop();
    bool running() const { return on_; }
    double latency() const { return latency_; }
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
    bool on_ = false;
    double latency_ = 0.02;
};

// Loudness of the whole file, 100 values per second, 0..255. Slow: call from a worker.
std::vector<uint8_t> audioPeaks(const std::string& path, double dur, const std::atomic<bool>& quit);

}  // namespace sm
