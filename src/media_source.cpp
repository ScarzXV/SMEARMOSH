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
    atEnd_ = false;
    pos_ = 0.0;
    seekReq_ = -1.0;
    stepReq_ = 0;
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

void MediaSource::setPaused(bool p) {
    if (!p && atEnd_) { atEnd_ = false; seek(0.0); }   // play at the end: start over
    paused_ = p;
}

void MediaSource::seek(double seconds) {
    std::lock_guard<std::mutex> lk(mu_);
    seekReq_ = seconds < 0 ? 0 : (duration_ > 0 && seconds > duration_ ? duration_ : seconds);
    atEnd_ = false;
}

void MediaSource::step(int frames) {
    std::lock_guard<std::mutex> lk(mu_);
    stepReq_ += frames;
}

void MediaSource::worker() {
    using clock = std::chrono::steady_clock;
    const bool camera = kind_ == SourceKind::Camera;
    const double start0 = camera ? 0.0 : dec_->startTime();
    Frame f;
    double pts = 0, firstPts = 0;
    clock::time_point start = clock::now();
    bool needSync = true;   // set at start, after seeks, pauses and loops
    auto elapsed = [&] { return std::chrono::duration<double>(clock::now() - start).count(); };
    auto publish = [&](double p) {
        std::lock_guard<std::mutex> lk(mu_);
        std::swap(latest_, f);
        fresh_ = true;
        pos_ = camera ? 0.0 : p - start0;
    };
    while (!quit_) {
        if (!camera) {
            double seekT = -1.0;
            int step = 0;
            {
                std::lock_guard<std::mutex> lk(mu_);
                seekT = seekReq_; seekReq_ = -1.0;
                step = stepReq_; stepReq_ = 0;
            }
            if (seekT >= 0) {
                if (dec_->seekTo(seekT, f, pts)) publish(pts);
                needSync = true;
                continue;
            }
            if (step != 0 && paused_) {
                if (step > 0) { if (dec_->read(f, pts)) publish(pts); }
                else {
                    double t = pos_ + step / (fps_ > 0 ? fps_ : 30.0);
                    if (dec_->seekTo(t < 0 ? 0 : t, f, pts)) publish(pts);
                }
                continue;
            }
            if (paused_) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                needSync = true;
                continue;
            }
        }
        if (!dec_->read(f, pts)) {
            if (camera) {
                std::lock_guard<std::mutex> lk(mu_);
                err_ = "Camera stopped sending frames";
                return;
            }
            if (!loop_) {   // stop on the last frame
                atEnd_ = true;
                paused_ = true;
                continue;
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
                std::lock_guard<std::mutex> lk(mu_);
                if (seekReq_ >= 0) break;   // user scrubbed: drop this frame
            }
            if (elapsed() - due > 0.25) { start = clock::now(); firstPts = pts; }   // fell far behind: resync
        }
        publish(pts);
    }
}

}  // namespace sm
