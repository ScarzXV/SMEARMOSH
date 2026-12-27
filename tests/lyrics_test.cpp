// Transcribes a file and prints what it heard. Usage: lyricstest <sound file> [lyrics.txt]
#include "platform.h"
#include "transcribe.h"
#include <chrono>
#include <cstdio>
using namespace sm;
int main(int argc, char** argv) {
    if (argc < 2) return 2;
    Transcriber t;
    Transcriber::Job j;
    j.path = argv[1]; j.from = 0; j.to = argc > 3 ? std::atof(argv[3]) : 26; j.clip = 1;
    if (argc > 2) readTextFile(argv[2], j.lyrics);
    t.start(j);
    while (t.busy()) { std::fprintf(stderr, "\r%d %.0f%%  ", int(t.state()), t.progress() * 100); std::this_thread::sleep_for(std::chrono::milliseconds(500)); }
    Transcriber::Result r;
    if (!t.take(r)) { std::printf("failed: %s\n", t.error().c_str()); return 1; }
    std::printf("\nbeats:");
    for (float b : r.beats) std::printf(" %.2f", b);
    std::printf("\n");
    for (auto& w : r.words) std::printf("%s%-12s %6.2f - %6.2f\n", w.line ? "\n" : "", w.text.c_str(), w.t0, w.t1);
    Project p;
    Clip o;
    o.id = 1; o.dur = j.to;
    for (auto& c : makeCaptions(r.words, o, 30)) p.addCaption(c);
    p.findRhymes();
    for (auto& tr : p.tracks) for (auto& c : tr.clips) {
        std::printf("%6.2f +%.2f ", c.start, c.dur);
        for (auto& y : c.syl) std::printf("%s%s%s", y.word ? " " : "-", y.text.c_str(), y.rhyme >= 0 ? std::to_string(y.rhyme).c_str() : "");
        std::printf("\n");
    }
}
