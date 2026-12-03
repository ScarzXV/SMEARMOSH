#include "media_source.h"

#define STB_IMAGE_IMPLEMENTATION
#ifdef _WIN32
#define STBI_WINDOWS_UTF8
#endif
#include "stb_image.h"

#include <chrono>

namespace sm {

static std::string baseName(const std::string& p) {
    size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}

bool loadImage(const std::string& path, Frame& out) {
    int w, h, n;
    stbi_uc* px = stbi_load(path.c_str(), &w, &h, &n, 4);
    if (!px) return false;
    out.w = w; out.h = h;
    out.rgba.assign(px, px + size_t(w) * h * 4);
    stbi_image_free(px);
    return true;
}

MediaSource::~MediaSource() { close(); }

void MediaSource::close() {
    quit_ = true;
    if (thread_.joinable()) thread_.join();
    quit_ = false;
    dec_.reset();
    kind_ = SourceKind::None;
    image_ = Frame();
    latest_ = Frame();
    fresh_ = imageSent_ = false;
    paused_ = false;
    name_.clear(); path_.clear();
    fps_ = duration_ = 0;
}

bool MediaSource::openFile(const std::string& path, std::string& err) {
    close();
    Frame img;
    if (loadImage(path, img)) {
        image_ = std::move(img);
        kind_ = SourceKind::Image;
    } else {
        dec_.reset(new Decoder);
        if (!dec_->openFile(path, err)) {
            dec_.reset();
            err = "Not a supported image or video";
            return false;
        }
        kind_ = SourceKind::Video;
        fps_ = dec_->fps();
        duration_ = dec_->duration();
        thread_ = std::thread(&MediaSource::worker, this);
    }
    path_ = path;
    name_ = baseName(path);
    return true;
}

bool MediaSource::openCamera(const CameraInfo& cam, std::string& err) {
    close();
    dec_.reset(new Decoder);
    if (!dec_->openCamera(cam, err)) { dec_.reset(); return false; }
    kind_ = SourceKind::Camera;
    fps_ = dec_->fps();
    name_ = cam.label;
    thread_ = std::thread(&MediaSource::worker, this);
    return true;
}

bool MediaSource::poll(Frame& out) {
    if (kind_ == SourceKind::Image) {
        if (imageSent_) return false;
        imageSent_ = true;
        out = image_;
        return true;
    }
    std::lock_guard<std::mutex> lk(mu_);
    if (!fresh_) return false;
    std::swap(out, latest_);
    fresh_ = false;
    return true;
}

std::string MediaSource::lastError() {
    std::lock_guard<std::mutex> lk(mu_);
    std::string e;
    std::swap(e, err_);
    return e;
}

void MediaSource::worker() {
    using clock = std::chrono::steady_clock;
    const bool camera = kind_ == SourceKind::Camera;
    Frame f;
    double pts = 0, firstPts = 0;
    clock::time_point start = clock::now();
    bool needSync = true;   // set at start and after each loop
    auto elapsed = [&] { return std::chrono::duration<double>(clock::now() - start).count(); };
    while (!quit_) {
        if (paused_ && !camera) {
            double e = elapsed();
            while (paused_ && !quit_) std::this_thread::sleep_for(std::chrono::milliseconds(10));
            start = clock::now() - std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(e));
            continue;
        }
        if (!dec_->read(f, pts)) {
            if (camera) {
                std::lock_guard<std::mutex> lk(mu_);
                err_ = "Camera stopped sending frames";
                return;
            }
            if (!dec_->rewind()) return;
            needSync = true;
            continue;
        }
        if (!camera) {
            if (needSync) { firstPts = pts; start = clock::now(); needSync = false; }
            double due = pts - firstPts;
            while (!quit_ && !paused_) {
                double now = elapsed();
                if (now >= due) break;
                double wait = due - now;
                std::this_thread::sleep_for(std::chrono::microseconds(int64_t((wait > 0.01 ? 0.01 : wait) * 1e6)));
            }
            if (elapsed() - due > 0.25) { start = clock::now(); firstPts = pts; }   // fell far behind: resync
        }
        std::lock_guard<std::mutex> lk(mu_);
        std::swap(latest_, f);
        fresh_ = true;
    }
}

}  // namespace sm
