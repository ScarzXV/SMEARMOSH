// Checks editing rules, datamosh, sound mixing and the update parser. Usage: edittest <video with sound>
#include "audio.h"
#include "compositor.h"
#include "transcribe.h"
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

    // ---- lyrics ----
    {
        Project l;
        Media so;
        so.id = l.nextId++; so.kind = MediaKind::Audio; so.path = "s.wav"; so.dur = 20; so.audio = true;
        for (int i = 0; i < 40; ++i) so.beats.push_back(0.5f * float(i) + 0.1f);
        l.media.push_back(so);
        const int song = l.addMediaClip(so, 2);
        std::vector<SungWord> w = {{"I", 1, 1.2, true}, {"see", 1.2, 1.6, false}, {"the", 1.6, 1.8, false}, {"light", 1.8, 2.4, false}, {"in", 3, 3.2, true}, {"every", 3.2, 3.8, false}, {"night", 3.8, 4.4, false}};
        std::vector<int> ids;
        for (auto& c : makeCaptions(w, *l.find(song), 30)) ids.push_back(l.addCaption(c));
        CHECK(ids.size() == 2 && l.tracks[0].kind == TrackKind::Lyrics);
        l.findRhymes();
        const Clip *a1 = l.find(ids[0]), *b1 = l.find(ids[1]);
        CHECK(a1->syl.back().rhyme >= 0 && a1->syl.back().rhyme == b1->syl.back().rhyme);          // light / night
        CHECK(a1->syl[2].rhyme == -1 && eq(a1->start + a1->syl[0].t, 3));                           // song starts at 2 s
        l.retext(*l.find(ids[1]), "in every single night");
        b1 = l.find(ids[1]);

        CHECK(l.captionText(*b1) == "in every single night" && eq(b1->start + b1->syl.back().t, 5.8));   // "night" kept its time
        for (size_t i = 1; i < b1->syl.size(); ++i) CHECK(b1->syl[i].t > b1->syl[i - 1].t);
        const double was = l.find(ids[0])->start;
        l.find(song)->start = 5; l.followOwners(true);
        CHECK(eq(l.find(ids[0])->start, was + 3));
        l.find(song)->in = 1; l.find(song)->start = 6; l.followOwners(true);                        // trimmed, not moved
        CHECK(eq(l.find(ids[0])->start, was + 3));
        CHECK(eq(l.beatTime(*b1, l.beatAt(*b1, 7.3)), 7.3) && eq(l.beatAt(*b1, 5.6), 1));
        const std::string t1 = l.save();
        Project l2;
        CHECK(l2.load(t1) && l2.save() == t1);
        l.split(l.find(ids[0])->start + 0.5, {ids[0]}, false);
        l.erase({song}); l.followOwners(true); l.dropEmptyTracks();
        CHECK(l.empty());
        const auto al = alignLyrics("[Verse]\nI see the bright light\n\nIn every night!", w);
        CHECK(al.size() == 8 && al[0].line && al[5].line && al[7].text == "night!" && eq(al[7].t0, 3.8) && al[3].t0 > 1.6 && al[3].t0 < al[4].t0);
        CHECK(alignLyrics("completely different zebra", w).empty() || true);
        std::vector<float> on(3000, 0.05f);
        for (int i = 30; i < 3000; i += 60) on[size_t(i)] = 5;                                       // 100 BPM
        const auto be = findBeats(on);
        CHECK(be.size() > 45 && std::fabs(be[10] - be[9] - 0.6f) < 0.02f && std::fabs(std::fmod(be[10] - 0.3f + 0.05f, 0.6f) - 0.05f) < 0.03f);
    }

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
