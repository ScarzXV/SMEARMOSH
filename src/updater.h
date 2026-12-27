#pragma once
// Checks GitHub Releases for a newer SMEARMOSH, downloads its installer and verifies it.
#include <atomic>
#include <functional>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

namespace sm {

// Streams an https URL into `sink` (data, size, total or 0). Returns the HTTP status, 0 if it broke off.
// from > 0 resumes there (status 206).
using HttpSink = std::function<bool(const void*, size_t, double)>;
int httpGet(const std::string& url, const HttpSink& sink, int64_t from = 0);

int compareVersions(const std::string& a, const std::string& b);   // <0, 0, >0

struct ReleaseInfo { std::string version, notes, page, setupUrl, setupName, sha256, sumsUrl; };
bool parseRelease(const std::string& json, ReleaseInfo& out);      // separate so it can be tested

class Updater {
public:
    enum class State { Idle, Checking, UpToDate, Available, Downloading, Ready, Failed };
    ~Updater();
    void check();
    void download();
    void cancel() { cancel_ = true; }
    State state() const { return st_; }
    float progress() const { return prog_; }
    ReleaseInfo info();
    std::string error();
    std::string setupPath();     // valid when Ready
private:
    void run(void (Updater::*job)());
    void doCheck();
    void doDownload();
    void fail(const std::string& e);
    std::atomic<State> st_{State::Idle};
    std::atomic<float> prog_{0};
    std::atomic<bool> cancel_{false};
    std::mutex mu_;
    std::thread th_;
    ReleaseInfo info_;
    std::string err_, file_;
};

}  // namespace sm
