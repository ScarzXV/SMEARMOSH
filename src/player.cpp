#include "player.h"
#include <algorithm>
#include <cmath>

namespace sm {

static constexpr int kChunk = 1024;
static constexpr size_t kAhead = kRate / 5;   // 200 ms mixed in advance

Player::Player() : proj_(std::make_shared<Project>()), anchor_(Clock::now()) {
    out_.start([this](float* o, int n) { fill(o, n); });
    pt_ = std::thread(&Player::picture, this);
    at_ = std::thread(&Player::sound, this);
    wt_ = std::thread(&Player::warm, this);
}
Player::~Player() { stopThreads(); }
void Player::stopThreads() {
    if (quit_.exchange(true)) return;
    cv_.notify_all(); acv_.notify_all();
    if (pt_.joinable()) pt_.join();
    if (at_.joinable()) at_.join();
    if (wt_.joinable()) wt_.join();
    out_.stop();
}

void Player::setProject(ProjectPtr p, const Compositor::Setup& s) {
    { std::lock_guard<std::mutex> lk(mu_); proj_ = std::move(p); setup_ = s; ++version_; ++want_; }
    cv_.notify_all();
}

// The speakers are the clock at normal speed: base_ moves with the samples actually played, and
// time in between is filled in from the system clock.
double Player::position() const {
    std::lock_guard<std::mutex> lk(amu_);
    if (!playing_) return base_;
    double dt = std::chrono::duration<double>(Clock::now() - anchor_).count();
    if (audioClock_) return std::max(0.0, base_ + std::min(dt, 0.1) - out_.latency());
    return std::max(0.0, base_ + dt * rate_);
}

void Player::seek(double t) {
    t = std::max(0.0, t);
    { std::lock_guard<std::mutex> lk(amu_); base_ = t; anchor_ = Clock::now(); mixT_ = t; ring_.clear(); ++gen_; ++want_;
      if (audioClock_) base_ += out_.latency(); }
    cv_.notify_all(); acv_.notify_all();
}

void Player::play(double rate) {
    const double t = position();
    {
        std::lock_guard<std::mutex> lk(amu_);
        rate_ = rate;
        audioClock_ = out_.running() && rate == 1;
        base_ = t + (audioClock_ ? out_.latency() : 0);
        anchor_ = Clock::now();
        mixT_ = t;
        ring_.clear();
        ++gen_;
        playing_ = true;
    }
    cv_.notify_all(); acv_.notify_all();
}

void Player::pause() {
    const double t = position();
    { std::lock_guard<std::mutex> lk(amu_); playing_ = false; audioClock_ = false; base_ = t; ring_.clear(); ++gen_; ++want_; }
    cv_.notify_all();
}

void Player::tick(double a, double b, bool loop) {
    if (!playing_) return;
    const double t = position();
    if (rate_ > 0 && t >= b) {
        if (loop && b > a) seek(a);
        else {   // rest on the last picture, not on the emptiness after it
            double f;
            { std::lock_guard<std::mutex> lk(mu_); f = proj_->frame(); }
            pause(); seek(std::max(a, b - f));
        }
    } else if (rate_ < 0 && t <= 0) { pause(); seek(0); }
}

bool Player::poll(Frame& out, double& t) {
    std::lock_guard<std::mutex> lk(rmu_);
    if (!fresh_) return false;
    std::swap(out, ready_);
    t = readyT_;
    fresh_ = false;
    return true;
}

void Player::picture() {
    Frame f;
    int64_t lastN = -1;
    uint64_t lastWant = ~0ull;
    while (!quit_) {
        const uint64_t w = want_;
        ProjectPtr p; Compositor::Setup s; uint64_t v;
        { std::lock_guard<std::mutex> lk(mu_); p = proj_; s = setup_; v = version_; }
        const double t = position();
        const int64_t n = int64_t(std::floor(t * p->fps + 0.01));
        const bool run = playing_;
        if (w == lastWant && n == lastN) {
            std::unique_lock<std::mutex> lk(mu_);
            cv_.wait_for(lk, std::chrono::milliseconds(run ? 3 : 50));
            continue;
        }
        const double ft = (double(n) + 0.01) / p->fps;
        // a paused, slow datamosh replay gives up as soon as something newer is wanted
        const bool ok = comp_.render(*p, v, ft, s, f, [&] { return quit_ || (!playing_ && want_ != w); });
        if (!ok) { lastWant = ~0ull; continue; }
        lastWant = w; lastN = n;
        std::lock_guard<std::mutex> lk(rmu_);
        std::swap(ready_, f);
        readyT_ = ft;
        fresh_ = true;
    }
}

void Player::warm() {   // opens upcoming clips before the playhead reaches them
    while (!quit_) {
        if (playing_) {
            ProjectPtr p;
            { std::lock_guard<std::mutex> lk(mu_); p = proj_; }
            const double t = position();
            comp_.prewarm(*p, t, t + 1.5);
        }
        std::unique_lock<std::mutex> lk(mu_);
        cv_.wait_for(lk, std::chrono::milliseconds(150));
    }
}

void Player::sound() {
    std::vector<float> b(size_t(kChunk) * 2);
    while (!quit_) {
        double t; uint64_t g;
        {
            std::unique_lock<std::mutex> lk(amu_);
            if (!audioClock_ || ring_.size() / 2 >= kAhead) { acv_.wait_for(lk, std::chrono::milliseconds(audioClock_ ? 10 : 50)); continue; }
            t = mixT_; g = gen_;
        }
        ProjectPtr p;
        { std::lock_guard<std::mutex> lk(mu_); p = proj_; }
        mixer_.mix(*p, t, b.data(), kChunk);
        std::lock_guard<std::mutex> lk(amu_);
        if (g != gen_) continue;   // seeked meanwhile
        ring_.insert(ring_.end(), b.begin(), b.end());
        mixT_ = t + double(kChunk) / kRate;
    }
}

void Player::fill(float* o, int n) {
    int got = 0;
    {
        std::lock_guard<std::mutex> lk(amu_);
        if (audioClock_) {
            got = int(std::min<size_t>(ring_.size() / 2, size_t(n)));
            std::copy_n(ring_.begin(), size_t(got) * 2, o);
            ring_.erase(ring_.begin(), ring_.begin() + size_t(got) * 2);
            // the clock only runs while there is sound to play, so a slow start never skips picture
            base_ += double(got) / kRate;
            anchor_ = Clock::now();
        }
    }
    std::fill(o + size_t(got) * 2, o + size_t(n) * 2, 0.0f);
    float peak = 0;
    for (int i = 0; i < got * 2; ++i) peak = std::max(peak, std::fabs(o[i]));
    level_ = std::max(peak, level_ * 0.85f);
    {
        std::lock_guard<std::mutex> lk(tmu_);
        if (tapOn_ && tap_.size() < size_t(kRate) * 2 * 10) tap_.insert(tap_.end(), o, o + size_t(n) * 2);
    }
    const float v = vol_;
    if (v != 1) for (int i = 0; i < n * 2; ++i) o[i] *= v;
}

void Player::tap(bool on) { std::lock_guard<std::mutex> lk(tmu_); if (on != tapOn_) tap_.clear(); tapOn_ = on; }
std::vector<float> Player::takeTap() { std::lock_guard<std::mutex> lk(tmu_); std::vector<float> r; r.swap(tap_); return r; }

}  // namespace sm
