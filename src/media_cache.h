#pragma once
// Reads files in the background: details, filmstrip pictures and waveforms.
#include "project.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace sm {

bool probeMedia(const std::string& path, Media& m, std::string& err);

class MediaCache {
public:
    struct Item {
        // filmstrip: grid of cols x rows cells; cell i shows time i * step
        Frame strip;
        int cw = 0, ch = 0, cols = 0, count = 0;
        double step = 1;
        std::vector<uint8_t> peaks;   // 100 per second
        std::atomic<bool> stripReady{false}, peaksReady{false};
        unsigned tex = 0;             // made on the UI thread
    };
    ~MediaCache();
    std::shared_ptr<Item> get(const Media& m);   // starts loading on first use
private:
    void worker();
    std::map<std::string, std::shared_ptr<Item>> items_;
    std::deque<Media> queue_;
    std::mutex mu_;
    std::condition_variable cv_;
    std::atomic<bool> quit_{false};
    std::thread th_[2];
};

}  // namespace sm
