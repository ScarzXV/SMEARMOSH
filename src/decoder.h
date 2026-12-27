#pragma once
#include "common.h"
#include <memory>
#include <string>
#include <vector>

namespace sm {

struct CameraInfo {
    std::string id;      // what FFmpeg needs to open it
    std::string label;   // what the user sees
};
std::vector<CameraInfo> listCameras();

// Synchronous FFmpeg video decoder for files and cameras. Output RGBA, long side capped.
class Decoder {
public:
    Decoder();
    ~Decoder();
    bool openFile(const std::string& path, std::string& err);
    bool openCamera(const CameraInfo& cam, std::string& err);
    void close();
    bool isOpen() const;
    // Next frame; returns false at end of stream / error. pts in seconds.
    bool read(Frame& out, double& pts);
    bool rewind();
    // Seek so the next frame shown is at `t` seconds from the start (frame-accurate).
    bool seekTo(double t, Frame& out, double& pts);
    // Frame showing at `t` seconds from the start. Plays forward cheaply, seeks when it has to.
    // `changed` is false when `out` already holds that frame.
    bool at(double t, Frame& out, bool& changed);
    double startTime() const;   // pts of the first frame, seconds
    double fps() const;
    double duration() const;   // seconds, 0 if unknown
    struct Impl;
private:
    std::unique_ptr<Impl> d_;
};

}  // namespace sm
