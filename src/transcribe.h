#pragma once
// Turns a song into timed words: beat tracking plus a local speech model (whisper.cpp).
#include "project.h"
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace sm {

struct SungWord { std::string text; double t0 = 0, t1 = 0; bool line = false; };   // seconds into the file; line = starts a new line

class Transcriber {
public:
    enum class State { Idle, Downloading, Listening, Writing, Done, Failed };
    struct Job {
        int clip = 0, media = 0;
        std::string path, name, language = "auto";
        double from = 0, to = 0;     // part of the file to read
        std::string lyrics;          // pasted words, optional
    };
    struct Result { Job job; std::vector<SungWord> words; std::vector<float> beats; };
    ~Transcriber();
    static bool modelReady();
    static constexpr double kModelMB = 574;
    void start(const Job& j);
    void cancel() { cancel_ = true; }
    bool busy() const { const State s = st_; return s == State::Downloading || s == State::Listening || s == State::Writing; }
    State state() const { return st_; }
    float progress() const { return prog_; }
    std::string error();
    bool take(Result& r);            // once, when Done
private:
    void run();
    bool getModel();
    void fail(const std::string& e);
    std::atomic<State> st_{State::Idle};
    std::atomic<float> prog_{0};
    std::atomic<bool> cancel_{false};
    std::mutex mu_;
    std::thread th_;
    Job job_;
    Result res_;
    std::string err_;
};

// ---- separate so they can be tested ----
std::vector<float> readMono16k(const std::string& path, double from, double to, const std::atomic<bool>& stop);
struct Onsets { std::vector<float> all, voice; };              // strength, 100 per second
Onsets findOnsets(const std::vector<float>& pcm16k);
std::vector<float> findBeats(const std::vector<float>& onset);  // seconds
// Puts pasted lyrics onto the heard timing.
std::vector<SungWord> alignLyrics(const std::string& lyrics, const std::vector<SungWord>& heard);
// Breaks words into captions with timed syllables (times are file seconds; owner decides the timeline position).
std::vector<Clip> makeCaptions(const std::vector<SungWord>& words, const Clip& owner, int fps);

}  // namespace sm
