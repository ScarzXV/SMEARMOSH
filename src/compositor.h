#pragma once
// Turns the edit into pictures: decodes the clips under time t, stacks the layers, runs the datamosh.
#include "decoder.h"
#include "mosh.h"
#include "project.h"
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>

namespace sm {

bool loadImage(const std::string& path, Frame& out);

class Compositor {
public:
    ~Compositor();
    struct Setup {
        int outW = 1280, outH = 720;
        bool fill = false;
        float stutter = 0;       // full-time slider
        bool exact = false;      // export: never approximate
    };
    // Picture at time t (RGBA, alpha 0 where there is nothing). `stop` can abandon a slow render.
    bool render(const Project& p, uint64_t version, double t, const Setup& s, Frame& out, const std::function<bool()>& stop = {});
    void prewarm(const Project& p, double from, double to);   // any thread
    void clear();
private:
    struct Reader { Decoder dec; std::string path; Frame frame; double last = -1e9; bool bad = false; std::mutex mu; uint64_t used = 0; SwsContext* sws = nullptr; int kw = 0, kh = 0, dw = 0, dh = 0; Frame scaled; ~Reader(); };
    std::shared_ptr<Reader> reader(const Project& p, const Clip& c, const Media& m, double srcT);
    bool layers(const Project& p, double t, const Setup& s, bool canvasOnly, Frame& out);
    std::map<int, std::shared_ptr<Reader>> readers_;
    std::mutex mu_;
    std::map<int, std::unique_ptr<MoshState>> mosh_;
    std::map<int, int64_t> moshN_;
    uint64_t version_ = ~0ull, tick_ = 0;
    int64_t lastN_ = -1;
    int lastW_ = 0, lastH_ = 0;
    std::string lastKey_;
    Frame lastOut_;
};

}  // namespace sm
