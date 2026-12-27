#pragma once
#include "common.h"
#include "decoder.h"
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace sm {

// Live camera input. Decodes on a worker thread and hands over the newest frame.
class CameraSource {
public:
    ~CameraSource() { close(); }
    bool open(const CameraInfo& cam, std::string& err);
    void close();
    bool running() const { return dec_ != nullptr; }
    const std::string& name() const { return name_; }
    bool poll(Frame& out);          // true if a new frame was swapped into `out`
    std::string lastError();
private:
    void worker();
    std::string name_, err_;
    std::unique_ptr<Decoder> dec_;
    std::thread thread_;
    std::atomic<bool> quit_{false};
    std::mutex mu_;
    Frame latest_;
    bool fresh_ = false;
};

}  // namespace sm
