#pragma once
// Plays the edit: one clock, one picture thread, one sound thread.
#include "audio.h"
#include "compositor.h"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <thread>

namespace sm {

using ProjectPtr = std::shared_ptr<const Project>;

class Player {
public:
    Player();
    ~Player();
    void setProject(ProjectPtr p, const Compositor::Setup& s);   // call whenever anything changed
    void play(double rate = 1);
    void pause();
    bool playing() const { return playing_; }
    double rate() const { return rate_; }
    void seek(double t);
    double position() const;
    // Loops or stops at the end of [a, b). Call once per UI frame.
    void tick(double a, double b, bool loop);
    // Newest picture and the time it belongs to.
    bool poll(Frame& out, double& t);
    bool hasSound() const { return out_.running(); }
    void setVolume(float v) { vol_ = v; }
    float level() const { return level_; }        // meter, 0..1
    // Everything sent to the speakers (silence included), for recording and clips.
    void tap(bool on);
    std::vector<float> takeTap();
    void stopThreads();
private:
    using Clock = std::chrono::steady_clock;
    void picture();
    void sound();
    void fill(float* o, int n);
    mutable std::mutex mu_;
    std::condition_variable cv_, acv_;
    ProjectPtr proj_;
    Compositor::Setup setup_;
    uint64_t version_ = 0;       // project or setup changed
    std::atomic<uint64_t> want_{0};   // anything that makes a paused picture stale
    std::atomic<bool> playing_{false}, quit_{false};
    std::atomic<double> rate_{1};
    double base_ = 0;            // position at anchor
    Clock::time_point anchor_;
    bool audioClock_ = false;
    // sound ring
    mutable std::mutex amu_;
    std::deque<float> ring_;
    double mixT_ = 0;
    uint64_t gen_ = 0;
    // results
    std::mutex rmu_;
    Frame ready_;
    double readyT_ = 0;
    bool fresh_ = false;
    // tap
    std::mutex tmu_;
    std::vector<float> tap_;
    bool tapOn_ = false;
    std::atomic<float> vol_{1}, level_{0};
    Compositor comp_;
    Mixer mixer_;
    AudioOut out_;
    std::thread pt_, at_, wt_;
    void warm();
};

}  // namespace sm
