#pragma once
// The edit: media, tracks, clips and timed effect blocks. Plain data + editing operations, no UI.
#include "common.h"
#include "lyric_style.h"
#include <set>
#include <string>
#include <vector>

namespace sm {

enum class TrackKind : int { Fx = 0, Video, Audio, Lyrics };
enum class MediaKind : int { Image = 0, Video, Audio };

enum class FxType : int {
    Melt = 0, Bloom, Smear, BlockGlitch,                 // datamosh
    Ascii, Dither,                                       // style
    Color, Hue, Threshold, Blur, Sharpen, Glow, Sparkle, Pulse, Stutter, Glitch, Noise, Invert,
    Count
};
struct FxParam { const char* name; float lo, hi, def; const char* fmt; const char* tip; };
struct FxDef {
    const char* name; const char* group; const char* tip;
    uint8_t rgb[3];
    int n; FxParam p[4];
};
const FxDef& fxDef(FxType t);
inline bool isMosh(FxType t) { return int(t) <= int(FxType::BlockGlitch); }

struct Media {
    int id = 0;
    MediaKind kind = MediaKind::Video;
    std::string path, name;
    double dur = 0, fps = 0;
    int w = 0, h = 0;
    bool audio = false;
    std::vector<float> beats;    // seconds into the file; found when lyrics are made
};

// One sung syllable. Times count from the caption's own zero, which is clip.start - clip.in.
struct Syl {
    double t = 0, dur = 0.2;
    bool word = true;            // first syllable of a word
    int rhyme = -1;              // color group, -1 = none
    bool fixed = false;          // rhyme color picked by hand
    bool key = false;            // key word: drawn larger
    std::string text;
};

struct Clip {
    int id = 0;
    int media = 0;               // 0 = effect block
    FxType fx = FxType::Melt;
    double start = 0, dur = 1;   // timeline seconds
    double in = 0;               // source offset, seconds
    float speed = 1, volume = 1;
    bool off = false, muted = false;
    float fadeIn = 0, fadeOut = 0;
    float scale = 1, x = 0, y = 0, opacity = 1;   // x/y: fraction of the canvas
    int blend = 0;               // 0 normal, 1 screen, 2 add, 3 multiply
    float p[4] = {0, 0, 0, 0};   // block settings, see fxDef()
    int mode = 0;                // ascii: charset  dither: pattern  pulse: shape
    int colorMode = 0;           // ascii / dither: 0 ink, 1 source
    float ink[3] = {0.94f, 0.71f, 1.0f};
    bool asTyped = false;
    std::string text;            // ascii: custom characters
    // captions
    std::vector<Syl> syl;
    int style = 0;               // index into Project::styles
    int owner = 0;               // the sound clip these words came from
    double anchor = 0;           // where that clip's file zero sat on the timeline when last checked
    bool caption() const { return !syl.empty(); }
    double end() const { return start + dur; }
    bool covers(double t) const { return t >= start - 1e-6 && t < start + dur - 1e-6; }
    float fade(double t) const;  // 0..1 envelope from fadeIn / fadeOut
};

struct Track {
    int id = 0;
    TrackKind kind = TrackKind::Video;
    bool muted = false, hidden = false, locked = false;
    std::vector<Clip> clips;     // kept sorted by start
};

// Character set choice that goes with a Params (kept apart: it is text, not a number).
struct Look { int charset = 0; bool asTyped = false; std::string custom = " .oO@"; };

struct Project {
    int fps = 30, nextId = 1;
    std::vector<Media> media;
    std::vector<double> markers;
    std::vector<LyricStyle> styles{1};   // [0] = shared by all captions
    std::vector<Track> tracks;   // top to bottom: lyrics, effects, overlays, main video, audio

    Project();
    bool empty() const;          // no clips at all
    double duration() const;
    double frame() const { return 1.0 / fps; }
    double snapT(double t) const { return std::floor(t * fps + 0.5) / fps; }
    int mainTrack() const;       // index of the last video track
    const Media* findMedia(int id) const;
    Clip* find(int id, int* track = nullptr);
    const Clip* find(int id, int* track = nullptr) const;
    double maxDur(const Clip& c) const;            // longest dur allowed from c.in
    int addTrack(TrackKind k);                     // returns index
    // Puts a clip on `track` if it fits there, else on the nearest free track of the kind, else a new one.
    int place(const Clip& c, TrackKind k, int track = -1);
    bool freeAt(int track, double a, double b, const std::set<int>& ignore) const;
    int addMediaClip(const Media& m, double at, int track = -1);  // at < 0 = end of the main track
    int addFx(FxType t, double at, double dur, int track = -1);
    void erase(const std::set<int>& ids);
    void split(double t, const std::set<int>& ids, bool all, std::set<int>* made = nullptr);
    void trimTo(double t, const std::set<int>& ids, bool left);   // Q / W
    // Closes gaps on the main track; blocks sitting on a moved clip follow it when `link` is on.
    void packMain(bool link);
    void insertMain(const Clip& c, double at, bool link);   // magnetic insert at the nearest cut
    void moveMain(int id, double at, bool link);            // magnetic reorder
    int addCaption(const Clip& c, int track = -1);
    // Captions stay on their song when it moves. link = false only updates the bookkeeping.
    void followOwners(bool link, const std::set<int>& movedToo = {});
    void rescaleCaptions(int owner, double oldZero, double oldSpeed);   // the song changed speed
    void findRhymes();           // colors rhyming syllables that sit close together
    std::string captionText(const Clip& c) const;
    void retext(Clip& c, const std::string& line);   // new words, keeping the timing of the ones that stayed
    // Beat position (whole number = on a beat) for a caption at time t; 120 BPM if the song has no beats.
    double beatAt(const Clip& c, double t) const;
    double beatTime(const Clip& c, double beat) const;
    void sortAll();
    void dropEmptyTracks();
    // text form (project files, undo, autosave)
    std::string save() const;
    bool load(const std::string& s);
};

std::string saveLook(const Params& p, const Look& l);
void loadLook(const std::string& s, Params& p, Look& l);

// Base sliders + every timed block active at t.
void evalLook(const Project& p, double t, Params& par, Look& look);
// Stutter as a time remap, so preview, scrubbing and export always agree.
double stutterTime(double t, float amount);
float stutterAt(const Project& p, double t, float base);

}  // namespace sm
