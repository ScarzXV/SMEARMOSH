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
    double fps() const;
    double duration() const;   // seconds, 0 if unknown
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace sm
