#include "project.h"
#include "phonetics.h"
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
    for (auto& t : tracks) if (t.kind == TrackKind::Video || t.kind == TrackKind::Audio) for (auto& c : t.clips) d = std::max(d, c.end());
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
    else if (k == TrackKind::Fx) while (at < tracks.size() && tracks[at].kind == TrackKind::Lyrics) ++at;
    else if (k == TrackKind::Video) while (at < tracks.size() && (tracks[at].kind == TrackKind::Fx || tracks[at].kind == TrackKind::Lyrics)) ++at;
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
            if (c.media) for (auto& q : tracks) for (auto& o : q.clips) if (o.caption() && o.owner == c.id && o.start >= t - 1e-6) o.owner = r.id;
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
            if (left) { double d = t - c.start; c.in += c.media || c.caption() ? d * c.speed : 0; c.start = t; c.dur -= d; }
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
                if (!(c.caption() && c.owner)) for (auto& v : mv) if (c.start >= v.a - 1e-6 && c.start < v.b - 1e-6) { c.start = std::max(0.0, c.start + v.d); break; }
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
                for (auto& o : t.clips) if (o.start >= n.start - 1e-6 && !(o.caption() && o.owner)) o.start += n.dur;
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
                for (auto& o : tracks[i].clips) if (o.start >= c.start - 1e-6 && o.start < c.end() - 1e-6 && !(o.caption() && o.owner)) riders.push_back({o.id, o.start - c.start});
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
    for (size_t i = 0; i < styles.size(); ++i) {
        std::snprintf(b, sizeof b, "style %d ", int(i));
        o += saveStyle(styles[i], b);
    }
    for (auto& m : media) {
        std::snprintf(b, sizeof b, "media %d %d %.6f %.4f %d %d %d ", m.id, int(m.kind), m.dur, m.fps, m.w, m.h, int(m.audio));
        o += b; o += m.path; o += "\n";
        if (!m.beats.empty()) {
            std::snprintf(b, sizeof b, "beats %d", m.id);
            o += b;
            for (float t : m.beats) { std::snprintf(b, sizeof b, " %.3f", t); o += b; }
            o += "\n";
        }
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
            if (!c.caption()) continue;
            std::snprintf(b, sizeof b, "cap %d %d %.6f\n", c.style, c.owner, c.anchor);
            o += b;
            for (auto& y : c.syl) {
                std::snprintf(b, sizeof b, "syl %.4f %.4f %d %d ", y.t, y.dur, int(y.word) | int(y.fixed) << 1 | int(y.key) << 2, y.rhyme);
                o += b; o += y.text; o += "\n";
            }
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
        } else if (!std::strncmp(l, "style ", 6)) {
            int i = 0;
            if (std::sscanf(l + 6, "%d%n", &i, &used) != 1 || i < 0 || i > 2000) return false;
            if (int(n.styles.size()) <= i) n.styles.resize(size_t(i) + 1);
            if (line.size() > size_t(6 + used + 1)) loadStyleLine(n.styles[size_t(i)], line.substr(6 + used + 1));
        } else if (!std::strncmp(l, "beats ", 6)) {
            char* e = nullptr;
            const int id = int(std::strtol(l + 6, &e, 10));
            for (auto& m : n.media) if (m.id == id)
                for (;;) { char* q = nullptr; const float v = std::strtof(e, &q); if (q == e) break; if (m.beats.empty() || v > m.beats.back()) m.beats.push_back(v); e = q; }
        } else if (!std::strncmp(l, "cap ", 4)) {
            if (n.tracks.empty() || n.tracks.back().clips.empty()) return false;
            Clip& c = n.tracks.back().clips.back();
            if (std::sscanf(l + 4, "%d %d %lf", &c.style, &c.owner, &c.anchor) != 3) return false;
        } else if (!std::strncmp(l, "syl ", 4)) {
            if (n.tracks.empty() || n.tracks.back().clips.empty()) return false;
            Syl y;
            int fl = 0;
            if (std::sscanf(l + 4, "%lf %lf %d %d%n", &y.t, &y.dur, &fl, &y.rhyme, &used) != 4) return false;
            y.word = fl & 1; y.fixed = fl & 2; y.key = fl & 4;
            y.text = line.size() > size_t(4 + used + 1) ? line.substr(4 + used + 1) : "";
            n.tracks.back().clips.back().syl.push_back(y);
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
            t.kind = TrackKind(std::clamp(k, 0, 3)); t.muted = a; t.hidden = h; t.locked = q;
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
            if (r != 27 || !(c.dur > 0) || !(c.start > -1e6) || !(c.speed > 0)) return false;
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
    for (auto& t : n.tracks) for (auto& c : t.clips) c.style = std::clamp(c.style, 0, int(n.styles.size()) - 1);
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
// Lyrics
std::string saveStyle(const LyricStyle& s, const std::string& prefix) {
    std::ostringstream o;
    visitStyle(s, [&](const char* n, auto& v) { o << prefix << n << " " << v << "\n"; });
    return o.str();
}
void loadStyleLine(LyricStyle& s, const std::string& nv) {
    const size_t k = nv.find(' ');
    if (k == std::string::npos) return;
    const std::string name = nv.substr(0, k), val = nv.substr(k + 1);
    visitStyle(s, [&](const char* n, auto& v) {
        if (name != n) return;
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::string>) v = val;
        else v = static_cast<T>(std::atof(val.c_str()));
    });
}
void loadStyle(const std::string& text, LyricStyle& s) {
    std::istringstream f(text);
    for (std::string l; std::getline(f, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.rfind("ly ", 0) == 0) loadStyleLine(s, l.substr(3));
    }
}

static double fileZero(const Clip& c) { return c.start - c.in / c.speed; }

int Project::addCaption(const Clip& in, int track) {
    Clip c = in;
    c.id = nextId++;
    if (const Clip* o = find(c.owner)) c.anchor = fileZero(*o);
    if (track >= 0 && tracks[track].kind != TrackKind::Lyrics) track = -1;
    place(c, TrackKind::Lyrics, track);
    return c.id;
}

void Project::followOwners(bool link, const std::set<int>& movedToo) {
    bool moved = false;
    if (link)   // words go when their song goes
        for (auto& tr : tracks)
            if (tr.kind == TrackKind::Lyrics && !tr.locked)
                tr.clips.erase(std::remove_if(tr.clips.begin(), tr.clips.end(), [&](const Clip& c) { return c.owner && !find(c.owner); }), tr.clips.end());
    for (auto& tr : tracks)
        for (auto& c : tr.clips) {
            if (!c.caption() || !c.owner) continue;
            const Clip* o = find(c.owner);
            if (!o) continue;
            const double z = fileZero(*o), d = z - c.anchor;
            if (std::fabs(d) < 1e-6) continue;
            if (link && !tr.locked && !movedToo.count(c.id)) { c.start += d; moved = true; }
            c.anchor = z;
        }
    if (moved) sortAll();
}

void Project::rescaleCaptions(int owner, double oldZero, double oldSpeed) {
    const Clip* o = find(owner);
    if (!o) return;
    const double z = fileZero(*o), k = oldSpeed / o->speed;
    for (auto& tr : tracks)
        for (auto& c : tr.clips) {
            if (!c.caption() || c.owner != owner) continue;
            c.start = z + (c.start - oldZero) * k;
            c.dur = std::max(frame(), c.dur * k);
            c.in *= k;
            for (auto& y : c.syl) { y.t *= k; y.dur *= k; }
            c.anchor = z;
        }
}

std::string Project::captionText(const Clip& c) const {
    std::string s;
    for (auto& y : c.syl) { if (y.word && !s.empty()) s += ' '; s += y.text; }
    return s;
}

void Project::findRhymes() {
    struct Ref { Syl* s; int line; std::string word, key; };
    std::vector<Clip*> caps;
    for (auto& t : tracks) for (auto& c : t.clips) if (c.caption()) caps.push_back(&c);
    std::sort(caps.begin(), caps.end(), [](Clip* a, Clip* b) { return a->start < b->start; });
    std::vector<Ref> r;
    for (size_t li = 0; li < caps.size(); ++li) {
        Clip& c = *caps[li];
        const bool loose = styles[size_t(c.style)].rhymeLoose;
        for (size_t i = 0; i < c.syl.size();) {
            size_t e = i + 1;
            std::string w = c.syl[i].text;
            while (e < c.syl.size() && !c.syl[e].word) w += (c.syl[e++].text);
            // cut again from the spelling: hand-edited syllables may not match the dictionary's
            std::string cut;
            for (size_t k = i; k < e; ++k) cut += (k > i ? "|" : "") + c.syl[k].text;
            std::vector<Phon> ph = syllabify(w);
            if (ph.size() != e - i) ph = syllabify(cut);
            for (size_t k = i; k < e; ++k) {
                std::string key;
                if (k - i < ph.size()) key = loose ? ph[k - i].loose : ph[k - i].tight;
                while (key.size() > 2 && key.back() == 's') key.pop_back();   // chain / chains
                if (!c.syl[k].fixed) c.syl[k].rhyme = -1;
                r.push_back({&c.syl[k], int(li), plainWord(w), key});
            }
            i = e;
        }
    }
    // Same sound again within two lines joins the group; a repeat of the same word alone is no rhyme.
    struct Run { std::vector<size_t> at; int line; };
    std::map<std::string, Run> open;
    std::vector<std::vector<size_t>> groups;
    auto close = [&](Run& g) {
        std::set<std::string> words;
        for (size_t i : g.at) words.insert(r[i].word);
        if (words.size() > 1) groups.push_back(g.at);
    };
    for (size_t i = 0; i < r.size(); ++i) {
        if (r[i].key.empty()) continue;
        Run& g = open[r[i].key];
        if (!g.at.empty() && r[i].line - g.line > 2) { close(g); g.at.clear(); }
        g.at.push_back(i);
        g.line = r[i].line;
    }
    for (auto& g : open) close(g.second);
    std::sort(groups.begin(), groups.end(), [](auto& a, auto& b) { return a[0] < b[0]; });
    int next = 0;
    for (auto& g : groups) { for (size_t i : g) if (!r[i].s->fixed) r[i].s->rhyme = next; next = (next + 1) % 8; }
}

void Project::retext(Clip& c, const std::string& line) {
    struct W { std::string plain, raw; double t, e; std::vector<Syl> syl; };
    std::vector<W> old;
    for (auto& y : c.syl) {
        if (y.word || old.empty()) old.push_back({"", "", y.t, y.t, {}});
        old.back().raw += y.text; old.back().e = y.t + y.dur; old.back().syl.push_back(y);
    }
    for (auto& w : old) w.plain = plainWord(w.raw);
    const std::vector<std::string> words = splitWords(line);
    if (words.empty()) return;
    // line the two versions up (edit distance with word likeness)
    const size_t n = words.size(), m = old.size();
    std::vector<std::vector<float>> d(n + 1, std::vector<float>(m + 1));
    std::vector<std::string> pl(n);
    for (size_t i = 0; i < n; ++i) { for (char ch : words[i]) if (ch != '|') pl[i] += ch; pl[i] = plainWord(pl[i]); }
    for (size_t i = 0; i <= n; ++i) for (size_t j = 0; j <= m; ++j) {
        if (!i || !j) { d[i][j] = float(i + j); continue; }
        d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + (1 - wordLikeness(pl[i - 1], old[j - 1].plain)) * 1.5f});
    }
    std::vector<int> hit(n, -1);
    for (size_t i = n, j = m; i > 0 && j > 0;) {
        if (d[i][j] >= d[i - 1][j] + 0.999f) --i;
        else if (d[i][j] >= d[i][j - 1] + 0.999f) --j;
        else { hit[--i] = int(--j); }
    }
    std::vector<Syl> out;
    const double from = old.front().t, to = std::max(from + 0.2, old.back().e);
    for (size_t i = 0; i < n;) {
        if (hit[i] >= 0) {
            const W& o = old[size_t(hit[i])];
            const bool same = o.plain == pl[i] && words[i].find('|') == std::string::npos;
            std::vector<Phon> ph = syllabify(words[i]);
            if (same && ph.size() != o.syl.size()) {   // only the spelling changed: keep hand-made cuts when possible
                if (o.raw == words[i]) { out.insert(out.end(), o.syl.begin(), o.syl.end()); ++i; continue; }
            }
            float sum = 0;
            for (auto& p : ph) sum += p.weight;
            double t = o.t;
            for (size_t k = 0; k < ph.size(); ++k) {
                Syl y;
                y.word = k == 0; y.text = ph[k].text; y.key = o.syl[0].key;
                if (ph.size() == o.syl.size()) { y.t = o.syl[k].t; y.dur = o.syl[k].dur; if (same) { y.rhyme = o.syl[k].rhyme; y.fixed = o.syl[k].fixed; } }
                else { y.dur = (o.e - o.t) * ph[k].weight / sum; y.t = t; t += y.dur; }
                out.push_back(y);
            }
            ++i;
            continue;
        }
        size_t e = i;   // new words: share the gap between their neighbours
        while (e < n && hit[e] < 0) ++e;
        double a = i ? out.back().t + out.back().dur : from, b = e < n ? old[size_t(hit[e])].t : to;
        std::vector<std::vector<Phon>> ph;
        float sum = 0;
        for (size_t k = i; k < e; ++k) { ph.push_back(syllabify(words[k])); for (auto& p : ph.back()) sum += p.weight; }
        if (b - a < 0.08 * sum && !out.empty()) {   // no room: borrow from the word before
            a = std::max(out.back().t + 0.08, b - 0.16 * sum);
            if (a < out.back().t + out.back().dur) out.back().dur = std::max(0.05, a - out.back().t);
        }
        size_t cnt = 0;
        for (auto& w : ph) cnt += w.size();
        b = std::max(b, a + 0.03 * double(cnt));   // never push a kept word off its time
        for (auto& w : ph) for (size_t k = 0; k < w.size(); ++k) {
            Syl y;
            y.word = k == 0; y.text = w[k].text; y.t = a; y.dur = (b - a) * w[k].weight / sum;
            sum -= w[k].weight; a += y.dur;
            out.push_back(y);
        }
        i = e;
    }
    for (size_t i = 1; i < out.size(); ++i) out[i].t = std::max(out[i].t, out[i - 1].t + 0.03);
    c.syl = out;
}

double Project::beatAt(const Clip& c, double t) const {
    const Clip* o = c.owner ? find(c.owner) : nullptr;
    const Media* m = o ? findMedia(o->media) : nullptr;
    if (!m || m->beats.size() < 2) return t * 2;
    const auto& b = m->beats;
    const double s = o->in + (t - o->start) * o->speed;
    const size_t k = std::clamp<size_t>(size_t(std::upper_bound(b.begin(), b.end(), float(s)) - b.begin()), 1, b.size() - 1);
    return double(k) - 1 + (s - b[k - 1]) / std::max(0.05, double(b[k] - b[k - 1]));   // runs on past both ends
}
double Project::beatTime(const Clip& c, double beat) const {
    const Clip* o = c.owner ? find(c.owner) : nullptr;
    const Media* m = o ? findMedia(o->media) : nullptr;
    if (!m || m->beats.size() < 2) return beat / 2;
    const auto& b = m->beats;
    const size_t k = std::clamp<int>(int(std::floor(beat)), 0, int(b.size()) - 2);
    const double s = b[k] + (beat - double(k)) * std::max(0.05, double(b[k + 1] - b[k]));
    return o->start + (s - o->in) / o->speed;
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
