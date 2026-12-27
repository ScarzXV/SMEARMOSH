#include "media_source.h"

namespace sm {

void CameraSource::close() {
    quit_ = true;
    if (thread_.joinable()) thread_.join();
    quit_ = false;
    dec_.reset();
    latest_ = Frame();
    fresh_ = false;
    name_.clear();
}

bool CameraSource::open(const CameraInfo& cam, std::string& err) {
    close();
    dec_.reset(new Decoder);
    if (!dec_->openCamera(cam, err)) { dec_.reset(); return false; }
    name_ = cam.label;
    thread_ = std::thread(&CameraSource::worker, this);
    return true;
}

bool CameraSource::poll(Frame& out) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!fresh_) return false;
    std::swap(out, latest_);
    fresh_ = false;
    return true;
}

std::string CameraSource::lastError() {
    std::lock_guard<std::mutex> lk(mu_);
    std::string e;
    std::swap(e, err_);
    return e;
}

void CameraSource::worker() {
    Frame f;
    double pts = 0;
    while (!quit_) {
        const bool ok = dec_->read(f, pts);
        std::lock_guard<std::mutex> lk(mu_);
        if (!ok) { err_ = "Camera stopped sending frames"; return; }
        std::swap(latest_, f);
        fresh_ = true;
    }
}

}  // namespace sm
