#include "project.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>

namespace sm {

static const FxDef kFx[] = {
    {"Melt", "DATAMOSH", "The next clip's motion smears the last clip's picture.\nPlace it over a cut.", {255, 70, 150}, 4,
     {{"Strength", 0, 3, 1, "%.2f", "How far the picture is pushed"}, {"Bleed", 0, 1, 0.35f, "%.2f", "How much of the new clip shows through"},
      {"Block size", 8, 64, 16, "%.0f px", "Size of the compression blocks"}, {"Recover", 0, 1, 0, "%.2f", "How fast the real picture comes back"}}},
    {"Bloom", "DATAMOSH", "Repeats one moment of motion so the picture stretches and drips.\nStart it on a movement.", {255, 110, 90}, 4,
     {{"Strength", 0, 4, 1.5f, "%.2f", "How fast it stretches"}, {"Bleed", 0, 1, 0, "%.2f", "How much of the live video shows through"},
      {"Block size", 8, 64, 16, "%.0f px", "Size of the compression blocks"}, {"Restart", 0, 4, 0, "%.1f s", "Grab a new moment this often (0 = never)"}}},
    {"Motion smear", "DATAMOSH", "Anything that moves drags its pixels behind it.", {255, 80, 220}, 4,
     {{"Strength", 0, 3, 1.2f, "%.2f", "How far pixels are dragged"}, {"Trail", 0, 1, 0.85f, "%.2f", "How long the smear stays"},
      {"Block size", 8, 64, 16, "%.0f px", "Size of the compression blocks"}, {"Sensitivity", 0, 1, 0.6f, "%.2f", "How little movement sets it off"}}},
    {"Block glitch", "DATAMOSH", "Chunks of the picture freeze, drift and break up.", {255, 60, 80}, 4,
     {{"Amount", 0, 1, 0.4f, "%.2f", "How many blocks break"}, {"Block size", 8, 160, 48, "%.0f px", "Size of the chunks"},
      {"Drift", 0, 1, 0.5f, "%.2f", "How far chunks slide"}, {"Color break", 0, 1, 0.4f, "%.2f", "Wrong colors inside chunks"}}},
    {"ASCII", "STYLE", "Draw this section with characters.", {190, 110, 255}, 2,
     {{"Detail", 0, 1, 0.6f, "%.2f", "Size of each character"}, {"Ignore black", 0, 0.6f, 0.12f, "%.2f", "Darker than this gets no characters"}}},
    {"Dither", "STYLE", "Draw this section with dither dots.", {150, 100, 255}, 2,
     {{"Dot size", 1, 8, 2, "%.0f px", nullptr}, {"Tones", 2, 8, 2, "%.0f", nullptr}}},
    {"Color", "LOOK", "Brightness, contrast, saturation and gamma.", {90, 190, 255}, 4,
     {{"Brightness", -1, 1, 0.1f, "%.2f", nullptr}, {"Contrast", 0, 3, 1.3f, "%.2f", nullptr}, {"Saturation", 0, 3, 1.3f, "%.2f", nullptr}, {"Gamma", 0.2f, 3, 1, "%.2f", nullptr}}},
    {"Hue shift", "LOOK", "Turns every color.", {90, 160, 255}, 2,
     {{"Hue", -180, 180, 90, "%.0f deg", nullptr}, {"Spin", -720, 720, 0, "%.0f deg/s", "Keeps turning while the block plays"}}},
    {"Threshold", "LOOK", "Everything darker turns black.", {80, 140, 220}, 1, {{"Threshold", 0, 1, 0.4f, "%.2f", nullptr}}},
    {"Blur", "LOOK", "Softens the picture.", {80, 200, 220}, 1, {{"Blur", 0, 1, 0.4f, "%.2f", nullptr}}},
    {"Sharpen", "LOOK", "Crisper edges.", {80, 210, 190}, 1, {{"Sharpen", 0, 2, 1, "%.2f", nullptr}}},
    {"Glow", "LOOK", "Neon glow on the subject.", {255, 190, 90}, 2,
     {{"Glow", 0, 2, 0.9f, "%.2f", nullptr}, {"Radius", 0, 1, 0.5f, "%.2f", nullptr}}},
    {"Sparkle", "LOOK", "Little stars on bright spots.", {255, 215, 100}, 2,
     {{"Sparkle", 0, 1, 0.5f, "%.2f", nullptr}, {"Size", 0, 1, 0.5f, "%.2f", nullptr}}},
    {"Pulse", "MOTION", "Brightness beats in time.", {110, 230, 150}, 2,
     {{"Pulse", 0, 1, 0.6f, "%.2f", nullptr}, {"BPM", 40, 200, 120, "%.0f", nullptr}}},
    {"Stutter", "MOTION", "Freezes and jumps.", {130, 220, 110}, 1, {{"Stutter", 0, 1, 0.6f, "%.2f", nullptr}}},
    {"Glitch", "MOTION", "Slice offsets and RGB split.", {100, 230, 200}, 1, {{"Glitch", 0, 1, 0.6f, "%.2f", nullptr}}},
    {"Noise", "MOTION", "Film grain.", {150, 170, 180}, 1, {{"Noise", 0, 1, 0.4f, "%.2f", nullptr}}},
    {"Invert", "LOOK", "Swaps dark and bright in ASCII and dither.", {200, 200, 215}, 0, {}},
};
static_assert(sizeof(kFx) / sizeof(kFx[0]) == size_t(FxType::Count), "one definition per effect");
const FxDef& fxDef(FxType t) { return kFx[std::clamp(int(t), 0, int(FxType::Count) - 1)]; }

float Clip::fade(double t) const {
    double a = 1, l = t - start, r = end() - t;
    if (fadeIn > 0) a = std::min(a, l / fadeIn);
    if (fadeOut > 0) a = std::min(a, r / fadeOut);
    return float(std::clamp(a, 0.0, 1.0));
}

Project::Project() { addTrack(TrackKind::Video); }

bool Project::empty() const {
    for (auto& t : tracks) if (!t.clips.empty()) return false;
    return true;
}
double Project::duration() const {
    // Effect blocks don't make the video longer; media does.
    double d = 0;
    for (auto& t : tracks) if (t.kind != TrackKind::Fx) for (auto& c : t.clips) d = std::max(d, c.end());
    return d;
}
int Project::mainTrack() const {
    for (int i = int(tracks.size()) - 1; i >= 0; --i) if (tracks[i].kind == TrackKind::Video) return i;
    return 0;
}
const Media* Project::findMedia(int id) const {
    for (auto& m : media) if (m.id == id) return &m;
    return nullptr;
}
Clip* Project::find(int id, int* track) {
    for (size_t i = 0; i < tracks.size(); ++i)
        for (auto& c : tracks[i].clips) if (c.id == id) { if (track) *track = int(i); return &c; }
    return nullptr;
}
const Clip* Project::find(int id, int* track) const { return const_cast<Project*>(this)->find(id, track); }

double Project::maxDur(const Clip& c) const {
    const Media* m = c.media ? findMedia(c.media) : nullptr;
    if (!m || m->kind == MediaKind::Image || m->dur <= 0) return 36000;
    return std::max(frame(), (m->dur - c.in) / std::max(0.05f, c.speed));
}

int Project::addTrack(TrackKind k) {
    Track t;
    t.id = nextId++;
    t.kind = k;
    size_t at = 0;
    if (k == TrackKind::Audio) at = tracks.size();
    else if (k == TrackKind::Video) while (at < tracks.size() && tracks[at].kind == TrackKind::Fx) ++at;
    tracks.insert(tracks.begin() + at, t);
    return int(at);
}

bool Project::freeAt(int track, double a, double b, const std::set<int>& ignore) const {
    for (auto& c : tracks[track].clips)
        if (!ignore.count(c.id) && c.start < b - 1e-4 && c.end() > a + 1e-4) return false;
    return true;
}

int Project::place(const Clip& c, TrackKind k, int track) {
    int best = -1, bestD = 1 << 20;
    const int mt = mainTrack();
    for (int i = 0; i < int(tracks.size()); ++i) {
        if (tracks[i].kind != k || tracks[i].locked || !freeAt(i, c.start, c.end(), {c.id})) continue;
        if (track < 0 && k == TrackKind::Video && i == mt) continue;   // main only when asked for
        int d = track < 0 ? int(tracks.size()) - i : std::abs(i - track);
        if (track >= 0 && i != track && i == mt) continue;
        if (d < bestD) { bestD = d; best = i; }
    }
    if (best < 0) best = addTrack(k);
    tracks[best].clips.push_back(c);
    sortAll();
    return best;
}

int Project::addMediaClip(const Media& m, double at, int track) {
    Clip c;
    c.id = nextId++;
    c.media = m.id;
    c.dur = m.kind == MediaKind::Image ? 5.0 : std::max(frame(), std::floor(m.dur * fps + 1e-3) / fps);
    if (m.kind == MediaKind::Audio) {
        c.start = std::max(0.0, snapT(at));
        place(c, TrackKind::Audio, track);
        return c.id;
    }
    const int mt = mainTrack();
    if (at < 0) {
        c.start = tracks[mt].clips.empty() ? 0 : tracks[mt].clips.back().end();
        tracks[mt].clips.push_back(c);
        return c.id;
    }
    c.start = snapT(at);
    place(c, TrackKind::Video, track);
    return c.id;
}

int Project::addFx(FxType t, double at, double dur, int track) {
    const FxDef& d = fxDef(t);
    Clip c;
    c.id = nextId++;
    c.fx = t;
    c.start = std::max(0.0, snapT(at));
    c.dur = std::max(frame(), snapT(dur));
    for (int i = 0; i < d.n; ++i) c.p[i] = d.p[i].def;
    if (t == FxType::Dither) { c.mode = int(DitherType::Bayer8); c.ink[0] = 0.55f; c.ink[1] = 0.25f; c.ink[2] = 0.70f; }
    if (track >= 0 && tracks[track].kind != TrackKind::Fx) track = -1;
    place(c, TrackKind::Fx, track);
    return c.id;
}

void Project::erase(const std::set<int>& ids) {
    for (auto& t : tracks) {
        if (t.locked) continue;
        t.clips.erase(std::remove_if(t.clips.begin(), t.clips.end(), [&](const Clip& c) { return ids.count(c.id) > 0; }), t.clips.end());
    }
}

void Project::split(double t, const std::set<int>& ids, bool all, std::set<int>* made) {
    t = snapT(t);
    for (auto& tr : tracks) {
        if (tr.locked) continue;
        for (size_t i = 0; i < tr.clips.size(); ++i) {
            Clip& c = tr.clips[i];
            if (!all && !ids.count(c.id)) continue;
            if (t <= c.start + frame() * 0.5 || t >= c.end() - frame() * 0.5) continue;
            Clip r = c;
            r.id = nextId++;
            r.start = t;
            r.dur = c.end() - t;
            r.in = c.in + (t - c.start) * c.speed;
            r.fadeIn = 0;
            c.dur = t - c.start;
            c.fadeOut = 0;
            if (made) made->insert(r.id);
            tr.clips.insert(tr.clips.begin() + i + 1, r);
            ++i;
        }
    }
}

void Project::trimTo(double t, const std::set<int>& ids, bool left) {
    t = snapT(t);
    for (auto& tr : tracks) {
        if (tr.locked) continue;
        for (auto& c : tr.clips) {
            if (!ids.count(c.id) || t <= c.start + 1e-6 || t >= c.end() - 1e-6) continue;
            if (left) { double d = t - c.start; c.in += c.media ? d * c.speed : 0; c.start = t; c.dur -= d; }
            else c.dur = t - c.start;
        }
    }
}

void Project::packMain(bool link) {
    Track& m = tracks[mainTrack()];
    if (m.locked) return;
    std::stable_sort(m.clips.begin(), m.clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
    struct Mv { double a, b, d; };
    std::vector<Mv> mv;
    double at = 0;
    for (auto& c : m.clips) {
        if (std::fabs(c.start - at) > 1e-6) mv.push_back({c.start, c.end(), at - c.start});
        c.start = at;
        at += c.dur;
    }
    if (link && !mv.empty())
        for (auto& t : tracks) {
            if (&t == &m || t.locked) continue;
            for (auto& c : t.clips)
                for (auto& v : mv) if (c.start >= v.a - 1e-6 && c.start < v.b - 1e-6) { c.start = std::max(0.0, c.start + v.d); break; }
            std::stable_sort(t.clips.begin(), t.clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
            for (size_t i = 1; i < t.clips.size(); ++i) t.clips[i].start = std::max(t.clips[i].start, t.clips[i - 1].end());
        }
}

void Project::insertMain(const Clip& c, double at, bool link) {
    auto& v = tracks[mainTrack()].clips;
    size_t i = 0;
    while (i < v.size() && at > v[i].start + v[i].dur * 0.5) ++i;
    Clip n = c;
    n.start = i < v.size() ? v[i].start : (v.empty() ? 0 : v.back().end());
    if (link && i < v.size())
        for (auto& t : tracks)
            if (&t.clips != &v && !t.locked)
                for (auto& o : t.clips) if (o.start >= n.start - 1e-6) o.start += n.dur;
    for (size_t k = i; k < v.size(); ++k) v[k].start += n.dur;
    v.insert(v.begin() + i, n);
}

void Project::moveMain(int id, double at, bool link) {
    int ti = 0;
    Clip* p = find(id, &ti);
    if (!p || ti != mainTrack()) return;
    const Clip c = *p;
    // things sitting on this clip travel with it
    std::vector<std::pair<int, double>> riders;
    if (link)
        for (int i = 0; i < int(tracks.size()); ++i)
            if (i != ti && !tracks[i].locked)
                for (auto& o : tracks[i].clips) if (o.start >= c.start - 1e-6 && o.start < c.end() - 1e-6) riders.push_back({o.id, o.start - c.start});
    erase({id});
    packMain(link);
    insertMain(c, at, link);
    const double now = find(id)->start;
    for (auto& r : riders) find(r.first)->start = now + r.second;
    sortAll();
}

void Project::sortAll() {
    for (auto& t : tracks)
        std::stable_sort(t.clips.begin(), t.clips.end(), [](const Clip& a, const Clip& b) { return a.start < b.start; });
}

void Project::dropEmptyTracks() {
    const int keep = tracks[mainTrack()].id;
    tracks.erase(std::remove_if(tracks.begin(), tracks.end(), [&](const Track& t) { return t.clips.empty() && t.id != keep; }), tracks.end());
}

// ---------------------------------------------------------------------------
std::string Project::save() const {
    std::string o;
    char b[640];
    std::snprintf(b, sizeof b, "SMEARMOSH-PROJECT 1\nproject %d %d\n", fps, nextId);
    o += b;
    for (double t : markers) { std::snprintf(b, sizeof b, "marker %.6f\n", t); o += b; }
    for (auto& m : media) {
        std::snprintf(b, sizeof b, "media %d %d %.6f %.4f %d %d %d ", m.id, int(m.kind), m.dur, m.fps, m.w, m.h, int(m.audio));
        o += b; o += m.path; o += "\n";
    }
    for (auto& t : tracks) {
        std::snprintf(b, sizeof b, "track %d %d %d %d %d\n", t.id, int(t.kind), int(t.muted), int(t.hidden), int(t.locked));
        o += b;
        for (auto& c : t.clips) {
            std::snprintf(b, sizeof b,
                "clip %d %d %d %.6f %.6f %.6f %g %g %d %d %g %g %g %g %g %g %d %g %g %g %g %d %d %g %g %g %d ",
                c.id, c.media, int(c.fx), c.start, c.dur, c.in, c.speed, c.volume, int(c.off), int(c.muted), c.fadeIn, c.fadeOut,
                c.scale, c.x, c.y, c.opacity, c.blend, c.p[0], c.p[1], c.p[2], c.p[3], c.mode, c.colorMode,
                c.ink[0], c.ink[1], c.ink[2], int(c.asTyped));
            o += b; o += c.text; o += "\n";
        }
    }
    return o;
}

static std::string fileName(const std::string& p) {
    size_t k = p.find_last_of("/\\");
    return k == std::string::npos ? p : p.substr(k + 1);
}

bool Project::load(const std::string& s) {
    if (s.rfind("SMEARMOSH-PROJECT", 0) != 0) return false;
    Project n;
    n.tracks.clear();
    std::istringstream f(s);
    std::string line;
    int maxId = 0;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const char* l = line.c_str();
        int used = 0;
        if (!std::strncmp(l, "project ", 8)) {
            if (std::sscanf(l + 8, "%d %d", &n.fps, &n.nextId) != 2) return false;
            n.fps = std::clamp(n.fps, 1, 60);
        } else if (!std::strncmp(l, "marker ", 7)) {
            n.markers.push_back(std::max(0.0, std::atof(l + 7)));
        } else if (!std::strncmp(l, "media ", 6)) {
            Media m;
            int k = 0, a = 0;
            if (std::sscanf(l + 6, "%d %d %lf %lf %d %d %d%n", &m.id, &k, &m.dur, &m.fps, &m.w, &m.h, &a, &used) != 7) return false;
            m.kind = MediaKind(std::clamp(k, 0, 2));
            m.audio = a != 0;
            m.path = line.size() > size_t(6 + used + 1) ? line.substr(6 + used + 1) : "";
            m.name = fileName(m.path);
            maxId = std::max(maxId, m.id);
            n.media.push_back(m);
        } else if (!std::strncmp(l, "track ", 6)) {
            Track t;
            int k = 0, a = 0, h = 0, q = 0;
            if (std::sscanf(l + 6, "%d %d %d %d %d", &t.id, &k, &a, &h, &q) != 5) return false;
            t.kind = TrackKind(std::clamp(k, 0, 2)); t.muted = a; t.hidden = h; t.locked = q;
            maxId = std::max(maxId, t.id);
            n.tracks.push_back(t);
        } else if (!std::strncmp(l, "clip ", 5)) {
            if (n.tracks.empty()) return false;
            Clip c;
            int fx = 0, off = 0, mu = 0, ty = 0;
            int r = std::sscanf(l + 5, "%d %d %d %lf %lf %lf %f %f %d %d %f %f %f %f %f %f %d %f %f %f %f %d %d %f %f %f %d%n",
                &c.id, &c.media, &fx, &c.start, &c.dur, &c.in, &c.speed, &c.volume, &off, &mu, &c.fadeIn, &c.fadeOut,
                &c.scale, &c.x, &c.y, &c.opacity, &c.blend, &c.p[0], &c.p[1], &c.p[2], &c.p[3], &c.mode, &c.colorMode,
                &c.ink[0], &c.ink[1], &c.ink[2], &ty, &used);
            if (r != 27 || !(c.dur > 0) || !(c.start >= 0) || !(c.speed > 0)) return false;
            c.fx = FxType(std::clamp(fx, 0, int(FxType::Count) - 1));
            c.off = off; c.muted = mu; c.asTyped = ty;
            c.text = line.size() > size_t(5 + used + 1) ? line.substr(5 + used + 1) : "";
            maxId = std::max(maxId, c.id);
            n.tracks.back().clips.push_back(c);
        }
    }
    bool video = false;
    for (auto& t : n.tracks) video |= t.kind == TrackKind::Video;
    if (!video) n.addTrack(TrackKind::Video);
    n.nextId = std::max(n.nextId, maxId + 1);
    *this = n;
    return true;
}

std::string saveLook(const Params& p, const Look& l) {
    std::ostringstream o;
    visitParams(p, [&](const char* n, auto& v) { o << "param " << n << " " << v << "\n"; });
    o << "charset " << l.charset << " " << int(l.asTyped) << " " << l.custom << "\n";
    return o.str();
}

void loadLook(const std::string& s, Params& p, Look& l) {
    std::map<std::string, double> v;
    std::istringstream f(s);
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        char n[64];
        double d;
        int a, b, used = 0;
        if (std::sscanf(line.c_str(), "param %63s %lf", n, &d) == 2) v[n] = d;
        else if (std::sscanf(line.c_str(), "charset %d %d%n", &a, &b, &used) == 2) {
            l.charset = a; l.asTyped = b != 0;
            l.custom = line.size() > size_t(used + 1) ? line.substr(used + 1) : "";
        }
    }
    visitParams(p, [&](const char* n, auto& x) {
        auto it = v.find(n);
        if (it != v.end()) x = static_cast<std::decay_t<decltype(x)>>(it->second);
    });
}

// ---------------------------------------------------------------------------
double stutterTime(double t, float amount) {
    if (amount <= 0) return t;
    const int64_t f = int64_t(std::floor(t * 30.0 + 1e-4));
    const int64_t len = 3 + int64_t(amount * 9), w = f / len;
    return hash3(uint32_t(w), 7u, 3u) < amount * 0.75f ? double(w * len) / 30.0 : t;
}

float stutterAt(const Project& p, double t, float base) {
    for (auto& tr : p.tracks)
        if (tr.kind == TrackKind::Fx && !tr.hidden)
            for (auto& c : tr.clips)
                if (c.fx == FxType::Stutter && !c.off && c.covers(t)) return c.p[0] * c.fade(t);
    return base;
}

void evalLook(const Project& pr, double t, Params& p, Look& look) {
    auto mix = [](float& a, float b, float w) { a += (b - a) * w; };
    for (int i = int(pr.tracks.size()) - 1; i >= 0; --i) {
        const Track& tr = pr.tracks[i];
        if (tr.kind != TrackKind::Fx || tr.hidden) continue;
        for (auto& c : tr.clips) {
            if (c.off || isMosh(c.fx) || !c.covers(t)) continue;
            const float w = c.fade(t);
            switch (c.fx) {
                case FxType::Ascii:
                    p.asciiOn = true; p.detail = c.p[0]; p.asciiBlack = c.p[1]; p.asciiColor = c.colorMode;
                    std::copy_n(c.ink, 3, p.asciiInk);
                    look.charset = c.mode; look.asTyped = c.asTyped; look.custom = c.text;
                    break;
                case FxType::Dither:
                    p.ditherOn = true; p.ditherScale = int(c.p[0] + 0.5f); p.ditherLevels = int(c.p[1] + 0.5f);
                    p.ditherType = c.mode; p.ditherColor = c.colorMode;
                    std::copy_n(c.ink, 3, p.ditherInk);
                    break;
                case FxType::Color: mix(p.brightness, c.p[0], w); mix(p.contrast, c.p[1], w); mix(p.saturation, c.p[2], w); mix(p.gamma, c.p[3], w); break;
                case FxType::Hue: p.hueShift = std::remainder(p.hueShift + (c.p[0] + c.p[1] * float(t - c.start)) * w, 360.0f); break;
                case FxType::Threshold: mix(p.threshold, c.p[0], w); break;
                case FxType::Blur: mix(p.blur, c.p[0], w); break;
                case FxType::Sharpen: mix(p.sharpen, c.p[0], w); break;
                case FxType::Glow: mix(p.glow, c.p[0], w); p.glowRadius = c.p[1]; break;
                case FxType::Sparkle: mix(p.sparkle, c.p[0], w); p.sparkleSize = c.p[1]; break;
                case FxType::Pulse: mix(p.pulse, c.p[0], w); p.pulseBpm = c.p[1]; p.pulseShape = c.mode; break;
                case FxType::Glitch: mix(p.glitch, c.p[0], w); break;
                case FxType::Noise: mix(p.noise, c.p[0], w); break;
                case FxType::Invert: p.invert = !p.invert; break;
                default: break;   // stutter is a time remap, handled by the compositor
            }
        }
    }
}

}  // namespace sm
