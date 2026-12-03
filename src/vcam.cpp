#include "vcam.h"
#include <vector>

#if defined(__linux__)
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace sm {

#if defined(__linux__)

class V4l2Cam : public VirtualCam {
public:
    ~V4l2Cam() override { stop(); }

    bool start(int w, int h, int, const std::string& camName, std::string& err) override {
        stop();
        // Prefer a loopback device whose label matches the chosen name, else any loopback device.
        std::string best, any;
        for (int i = 0; i < 64; ++i) {
            char path[32];
            snprintf(path, sizeof path, "/dev/video%d", i);
            int fd = ::open(path, O_RDWR);
            if (fd < 0) continue;
            v4l2_capability cap{};
            if (ioctl(fd, VIDIOC_QUERYCAP, &cap) == 0) {
                bool loop = strstr((const char*)cap.driver, "loopback") != nullptr;
                if (loop && strstr((const char*)cap.card, camName.c_str())) best = path;
                else if (loop && any.empty()) any = path;
            }
            ::close(fd);
        }
        std::string pick = !best.empty() ? best : any;
        if (pick.empty()) {
            err = "No v4l2loopback device found. Create one with:\n"
                  "sudo modprobe v4l2loopback card_label=\"" + camName + "\" exclusive_caps=1";
            return false;
        }
        fd_ = ::open(pick.c_str(), O_RDWR);
        if (fd_ < 0) { err = "Cannot open " + pick; return false; }
        v4l2_format f{};
        f.type = V4L2_BUF_TYPE_VIDEO_OUTPUT;
        f.fmt.pix.width = w;
        f.fmt.pix.height = h;
        f.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;   // most widely accepted by apps
        f.fmt.pix.field = V4L2_FIELD_NONE;
        f.fmt.pix.bytesperline = w * 2;
        f.fmt.pix.sizeimage = w * h * 2;
        f.fmt.pix.colorspace = V4L2_COLORSPACE_SRGB;
        if (ioctl(fd_, VIDIOC_S_FMT, &f) < 0) {
            err = "Device rejected format (is it already in use?)";
            ::close(fd_); fd_ = -1;
            return false;
        }
        w_ = w; h_ = h; name_ = pick;
        yuyv_.resize(size_t(w) * h * 2);
        return true;
    }

    void send(const uint8_t* rgba) override {
        if (fd_ < 0) return;
        // RGBA -> YUYV (BT.601 limited range), 2 pixels per 4 bytes.
        for (int y = 0; y < h_; ++y) {
            const uint8_t* s = rgba + size_t(y) * w_ * 4;
            uint8_t* d = &yuyv_[size_t(y) * w_ * 2];
            for (int x = 0; x < w_; x += 2, s += 8, d += 4) {
                int r0 = s[0], g0 = s[1], b0 = s[2], r1 = s[4], g1 = s[5], b1 = s[6];
                int y0 = ((66 * r0 + 129 * g0 + 25 * b0 + 128) >> 8) + 16;
                int y1 = ((66 * r1 + 129 * g1 + 25 * b1 + 128) >> 8) + 16;
                int r = (r0 + r1) >> 1, g = (g0 + g1) >> 1, b = (b0 + b1) >> 1;
                int u = ((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128;
                int v = ((112 * r - 94 * g - 18 * b + 128) >> 8) + 128;
                d[0] = uint8_t(y0); d[1] = uint8_t(u); d[2] = uint8_t(y1); d[3] = uint8_t(v);
            }
        }
        ssize_t n = ::write(fd_, yuyv_.data(), yuyv_.size());
        (void)n;
    }

    void stop() override { if (fd_ >= 0) { ::close(fd_); fd_ = -1; } }
    bool running() const override { return fd_ >= 0; }
    std::string deviceName() const override { return name_; }
private:
    int fd_ = -1, w_ = 0, h_ = 0;
    std::string name_;
    std::vector<uint8_t> yuyv_;
};

std::unique_ptr<VirtualCam> createVirtualCam() { return std::make_unique<V4l2Cam>(); }
VcamSetup vcamSetupState(std::string*) { return VcamSetup::NotNeeded; }
bool vcamInstall(std::string& err) { err = "Not needed on Linux"; return false; }
bool vcamUninstall(std::string& err) { err = "Not needed on Linux"; return false; }
int vcamHandleCommandLine(int, char**) { return -1; }

#elif !defined(_WIN32)   // Windows lives in vcam_win.cpp

class UnsupportedCam : public VirtualCam {
public:
    bool start(int, int, int, const std::string&, std::string& err) override {
        err = "macOS virtual camera isn't built yet (planned: CoreMediaIO camera extension).";
        return false;
    }
    void send(const uint8_t*) override {}
    void stop() override {}
    bool running() const override { return false; }
    std::string deviceName() const override { return {}; }
};

std::unique_ptr<VirtualCam> createVirtualCam() { return std::make_unique<UnsupportedCam>(); }
VcamSetup vcamSetupState(std::string*) { return VcamSetup::Unsupported; }
bool vcamInstall(std::string& err) { err = "Not available on this OS yet"; return false; }
bool vcamUninstall(std::string& err) { err = "Not available on this OS yet"; return false; }
int vcamHandleCommandLine(int, char**) { return -1; }

#endif

}  // namespace sm
