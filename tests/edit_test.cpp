// Checks editing rules, datamosh, sound mixing and the update parser. Usage: edittest <video with sound>
#include "audio.h"
#include "compositor.h"
#include "updater.h"
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace sm;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static bool eq(double a, double b) { return std::fabs(a - b) < 1e-4; }

int main(int argc, char** argv) {
    // ---- edit rules ----
    Project p;
    p.fps = 30;
    Media m;
    m.id = p.nextId++; m.kind = MediaKind::Video; m.path = argc > 1 ? argv[1] : "x.mp4"; m.dur = 6; m.fps = 30; m.w = 640; m.h = 360; m.audio = true;
    p.media.push_back(m);
    const int a = p.addMediaClip(m, -1), b = p.addMediaClip(m, -1);
    CHECK(eq(p.duration(), 12));
    const int fx = p.addFx(FxType::Melt, 6.5, 1.5);
    CHECK(p.tracks.size() == 2 && p.mainTrack() == 1);
    p.split(2, {a}, false);
    CHECK(p.tracks[1].clips.size() == 3 && eq(p.tracks[1].clips[1].in, 2));
    p.erase({p.tracks[1].clips[1].id});
    p.packMain(true);
    CHECK(eq(p.duration(), 8) && eq(p.find(b)->start, 2) && eq(p.find(fx)->start, 2.5));   // the block followed its clip
    p.trimTo(1, {a}, true); p.packMain(true);
    CHECK(eq(p.find(a)->in, 1) && eq(p.find(a)->dur, 1) && eq(p.find(b)->start, 1) && eq(p.find(fx)->start, 1.5));
    p.moveMain(b, 0, true);
    CHECK(eq(p.find(b)->start, 0) && eq(p.find(a)->start, 6) && eq(p.find(fx)->start, 0.5));
    const int fx2 = p.addFx(FxType::Glow, 1, 1);
    CHECK(p.tracks.size() == 3);        // overlapping block gets its own track
    p.find(fx2)->text = "a b  c";
    p.markers = {1.5};
    const std::string s = p.save();
    Project q;
    CHECK(q.load(s) && q.save() == s);
    CHECK(!q.load("junk") && !q.load("SMEARMOSH-PROJECT 1\nproject 30 1\ntrack 1 1 0 0 0\nclip broken\n"));
    Params pa, pb; Look la, lb;
    pa.glow = 1.25f; pa.asciiOn = false; pa.ditherType = 3; la.custom = " x y"; la.charset = 4;
    loadLook(saveLook(pa, la), pb, lb);
    CHECK(pb.glow == 1.25f && !pb.asciiOn && pb.ditherType == 3 && lb.custom == " x y" && lb.charset == 4);

    // ---- updates ----
    ReleaseInfo r;
    CHECK(parseRelease(R"({"url":"x","author":{"a":[1,2,{"b":null}]},"tag_name":"v0.7.1","body":"Fix \"one\"\r\n- two \u00e9 \ud83d\ude00","html_url":"https://h","assets":[
        {"name":"SHA256SUMS.txt","uploader":{"id":3},"browser_download_url":"https://s"},
        {"name":"SMEARMOSH-v0.7.1-setup.exe","size":5,"digest":"sha256:ab","browser_download_url":"https://e"}],"x":true})", r));
    CHECK(r.version == "0.7.1" && r.setupUrl == "https://e" && r.sha256 == "ab" && r.sumsUrl == "https://s" && r.notes.find("\"one\"\n- two \xC3\xA9 \xF0\x9F\x98\x80") != std::string::npos);
    CHECK(!parseRelease("{\"message\":\"Not Found\"}", r) && !parseRelease("{\"tag_name\":", r) && !parseRelease("", r));
    CHECK(compareVersions("0.7.10", "0.7.9") > 0 && compareVersions("v0.7.0", "0.7.0") == 0 && compareVersions("0.6.9", "0.7.0") < 0);

    // ---- picture and sound from a real file ----
    if (argc > 1) {
        Compositor c, c2;
        Compositor::Setup st;
        st.outW = 1280; st.outH = 720; st.exact = true;
        Frame f, g;
        for (int t = 0; t < int(FxType::BlockGlitch) + 1; ++t) {
            Project e;
            e.media.push_back(m); e.nextId = 10;
            const int k = e.addMediaClip(m, -1);
            e.split(2, {k}, false);
            e.tracks[0].clips[1].in = 4; e.tracks[0].clips[1].dur = 2;
            e.addFx(FxType(t), 1.5, 1.5);
            // stepping through and jumping straight in must agree, or preview and export would differ
            c.clear(); c2.clear();
            for (int n = 40; n <= 75; ++n) CHECK(c.render(e, 1, (n + 0.01) / 30, st, f));
            CHECK(c2.render(e, 1, 75.01 / 30, st, g));
            CHECK(f.w == g.w && f.rgba == g.rgba);
            for (auto& tr : e.tracks) if (tr.kind == TrackKind::Fx) tr.hidden = true;
            Compositor clean;
            Frame n;
            CHECK(clean.render(e, 1, 75.01 / 30, st, n));
            double d = 0;
            for (size_t i = 0; i < n.rgba.size(); ++i) d += std::abs(int(n.rgba[i]) - int(f.rgba[i]));
            d /= double(n.rgba.size());
            std::printf("%-14s changes the picture by %.1f\n", fxDef(FxType(t)).name, d);
            CHECK(d > 1.0);
        }
        Mixer mx;
        Project e;
        e.media.push_back(m); e.nextId = 10;
        const int k = e.addMediaClip(m, -1);
        std::vector<float> one(48000 * 2), two(48000 * 2);
        mx.mix(e, 1, one.data(), 48000);
        for (int i = 0; i < 48000; i += 480) mx.mix(e, 1 + i / 48000.0, two.data() + i * 2, 480);
        double lvl = 0, diff = 0;
        for (size_t i = 0; i < one.size(); ++i) { lvl += std::fabs(one[i]); diff += std::fabs(one[i] - two[i]); }
        std::printf("sound level %.4f, chunked difference %.6f\n", lvl / one.size(), diff / one.size());
        CHECK(lvl / one.size() > 0.01 && diff < lvl * 0.03)   /* a seek may land half a sample off */;
        e.find(k)->muted = true;
        mx.mix(e, 1, one.data(), 48000);
        lvl = 0; for (float v : one) lvl += std::fabs(v);
        CHECK(lvl == 0);
    }
    std::printf(bad ? "%d checks failed\n" : "all checks passed\n", bad);
    return bad != 0;
}
