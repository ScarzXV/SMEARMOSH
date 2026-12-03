#pragma once
#include "common.h"
#include "decoder.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace sm {

enum class SourceKind { None, Image, Video, Camera };

// Live source for the preview. Images load once; videos/cameras decode on a worker thread
// (videos paced to their timestamps and looped) and hand over the newest frame.
class MediaSource {
public:
    ~MediaSource();
    bool openFile(const std::string& path, std::string& err);
    bool openCamera(const CameraInfo& cam, std::string& err);
    void close();
    SourceKind kind() const { return kind_; }
    const std::string& name() const { return name_; }
    const std::string& path() const { return path_; }
    double fps() const { return fps_; }
    double duration() const { return duration_; }
    bool paused() const { return paused_; }
    void setPaused(bool p);
    // Timeline (videos): position in seconds from the start of the file.
    double position() const { return pos_; }
    void seek(double seconds);
    void step(int frames);          // +1 / -1 while paused
    bool loop() const { return loop_; }
    void setLoop(bool l) { loop_ = l; }
    // True if a new frame was copied into `out`.
    bool poll(Frame& out);
    std::string lastError();
private:
    void worker();
    SourceKind kind_ = SourceKind::None;
    std::string name_, path_;
    double fps_ = 0, duration_ = 0;
    Frame image_;
    bool imageSent_ = false;
    std::unique_ptr<Decoder> dec_;
    std::thread thread_;
    std::atomic<bool> quit_{false}, paused_{false}, loop_{true}, atEnd_{false};
    std::atomic<double> pos_{0.0};
    double seekReq_ = -1.0;   // guarded by mu_
    int stepReq_ = 0;
    std::mutex mu_;
    Frame latest_;
    bool fresh_ = false;
    std::string err_;
};

}  // namespace sm
