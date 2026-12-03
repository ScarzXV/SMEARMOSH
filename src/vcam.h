#pragma once
#include <cstdint>
#include <memory>
#include <string>

namespace sm {

// SMEARMOSH's own virtual camera output. One implementation per OS:
//   Linux   : v4l2loopback device (implemented)
//   Windows : Media Foundation virtual camera, Win11 22H2+ (TODO)
//   macOS   : CoreMediaIO camera extension (TODO)
class VirtualCam {
public:
    virtual ~VirtualCam() = default;
    // `name` is how the camera should appear in OBS / Discord.
    virtual bool start(int w, int h, int fps, const std::string& name, std::string& err) = 0;
    // `rgba` is w*h*4, TOP row first.
    virtual void send(const uint8_t* rgba) = 0;
    virtual void stop() = 0;
    virtual bool running() const = 0;
    virtual std::string deviceName() const = 0;
};

std::unique_ptr<VirtualCam> createVirtualCam();

}  // namespace sm
