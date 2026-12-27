#pragma once
// Checks GitHub Releases for a newer SMEARMOSH, downloads its installer and verifies it.
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace sm {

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
