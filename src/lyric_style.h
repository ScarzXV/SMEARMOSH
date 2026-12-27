#pragma once
// How lyrics look and move. One shared style per project; single captions can carry their own.
#include <string>

namespace sm {

enum class LyLayout : int { Stack = 0, Word, Line, Scatter };
enum class LyIn : int { None = 0, Pop, Slam, Drop, Rise, Spin, Whip, Flicker, Random, Count };
enum class LyOut : int { Cut = 0, Fade, Explode, Fall, Melt, Unwrite, Count };
enum class LyFill : int { Solid = 0, Gradient, Fire, Chrome };

struct LyricStyle {
    // layout
    int layout = int(LyLayout::Stack);
    float x = 0, y = 0, size = 1, width = 0.84f, spacing = 1, angle = 0, key = 0.5f, scatter = 0.6f;
    bool upper = false, under = false;       // under: part of the picture, so ASCII / dither / effects hit it
    // calligraphy
    std::string font = "Kaushan Script", swaps = "Unifraktur Cook|Great Vibes|Permanent Marker|Pirata One|Mr Dafoe";
    bool swap = true;
    int swapUnit = 0, swapRate = 2;          // syllable / word;  sung syllable, 1/2 beat, beat, 2 beats
    float swapAmount = 0.45f, morph = 0.3f;
    bool write = true;
    float penSpeed = 1.4f, penGlow = 0.6f;
    bool ink = true;
    float weight = 0, swell = 0.4f, nib = 0.35f, nibAngle = 40, wobble = 0.12f, drip = 0.35f;
    // color
    int fill = int(LyFill::Solid);
    float col[3] = {1, 1, 1}, col2[3] = {1, 0.35f, 0.85f};
    float outline = 0.25f, outCol[3] = {0.03f, 0.01f, 0.05f};
    float glow = 0.25f, glowRadius = 0.5f, glowCol[3] = {0.85f, 0.4f, 1.0f};
    // rhymes
    float rhyme = 1, rhymeTint = 0.75f, rhymeHold = 0.6f;
    bool rhymeLoose = false, rhymeEcho = true;
    int palette = 0;
    // motion
    int in = int(LyIn::Pop), out = int(LyOut::Fade);
    float inTime = 0.18f, outTime = 0.25f, bounce = 0.35f, shake = 0.25f, split = 0.2f, wave = 0, tilt = 0.2f;
    float beatLock = 0.5f;
    int grid = 2;                            // 1/8, 1/8 triplet, 1/16
};

template <class S, class F> void visitStyle(S& s, F&& f) {
    f("layout", s.layout); f("x", s.x); f("y", s.y); f("size", s.size); f("width", s.width); f("spacing", s.spacing);
    f("angle", s.angle); f("key", s.key); f("scatter", s.scatter); f("upper", s.upper); f("under", s.under);
    f("font", s.font); f("swaps", s.swaps); f("swap", s.swap); f("swapUnit", s.swapUnit); f("swapRate", s.swapRate);
    f("swapAmount", s.swapAmount); f("morph", s.morph); f("write", s.write); f("penSpeed", s.penSpeed); f("penGlow", s.penGlow);
    f("ink", s.ink); f("weight", s.weight); f("swell", s.swell); f("nib", s.nib); f("nibAngle", s.nibAngle); f("wobble", s.wobble); f("drip", s.drip);
    f("fill", s.fill); f("colR", s.col[0]); f("colG", s.col[1]); f("colB", s.col[2]); f("col2R", s.col2[0]); f("col2G", s.col2[1]); f("col2B", s.col2[2]);
    f("outline", s.outline); f("outR", s.outCol[0]); f("outG", s.outCol[1]); f("outB", s.outCol[2]);
    f("glow", s.glow); f("glowRadius", s.glowRadius); f("glowR", s.glowCol[0]); f("glowG", s.glowCol[1]); f("glowB", s.glowCol[2]);
    f("rhyme", s.rhyme); f("rhymeTint", s.rhymeTint); f("rhymeHold", s.rhymeHold); f("rhymeLoose", s.rhymeLoose); f("rhymeEcho", s.rhymeEcho); f("palette", s.palette);
    f("in", s.in); f("out", s.out); f("inTime", s.inTime); f("outTime", s.outTime); f("bounce", s.bounce); f("shake", s.shake);
    f("split", s.split); f("wave", s.wave); f("tilt", s.tilt); f("beatLock", s.beatLock); f("grid", s.grid);
}

std::string saveStyle(const LyricStyle& s, const std::string& prefix = "ly ");
// One "name value" line; unknown names are ignored so older and newer files both open.
void loadStyleLine(LyricStyle& s, const std::string& nameValue);
void loadStyle(const std::string& text, LyricStyle& s);

}  // namespace sm
