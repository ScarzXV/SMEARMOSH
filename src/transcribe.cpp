#include "transcribe.h"
#include "audio.h"
#include "phonetics.h"
#include "platform.h"
#include "updater.h"
#include "whisper.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/sha.h>
}

namespace sm {

static const char* kModelUrl = "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin";
static const char* kModelSha = "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2";
static constexpr int64_t kModelBytes = 574041195;

static std::string modelPath() { return joinPath(joinPath(configDir(), "models"), "lyrics-large-v3-turbo-q5.bin"); }

static int64_t fileSize(const std::string& p) {
    FILE* f = openFileUtf8(p, "rb");
    if (!f) return -1;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fclose(f);
    return n;
}

bool Transcriber::modelReady() { return fileSize(modelPath()) == kModelBytes; }
Transcriber::~Transcriber() { cancel_ = true; if (th_.joinable()) th_.join(); }
std::string Transcriber::error() { std::lock_guard<std::mutex> lk(mu_); return err_; }
void Transcriber::fail(const std::string& e) { { std::lock_guard<std::mutex> lk(mu_); err_ = e; } st_ = State::Failed; }

void Transcriber::start(const Job& j) {
    if (busy()) return;
    if (th_.joinable()) th_.join();
    job_ = j;
    cancel_ = false;
    prog_ = 0;
    st_ = modelReady() ? State::Listening : State::Downloading;
    th_ = std::thread(&Transcriber::run, this);
}

bool Transcriber::take(Result& r) {
    if (st_ != State::Done) return false;
    if (th_.joinable()) th_.join();
    r = std::move(res_);
    st_ = State::Idle;
    return true;
}

bool Transcriber::getModel() {
    if (modelReady()) return true;
    ensureDir(joinPath(configDir(), "models"));
    const std::string part = modelPath() + ".part";
    int stalls = 0;
    while (!cancel_) {   // picks up where it stopped, also after a restart
        int64_t have = std::max<int64_t>(0, fileSize(part));
        if (have > kModelBytes) { removeFile(part); have = 0; }
        if (have == kModelBytes) break;
        FILE* f = openFileUtf8(part, have ? "ab" : "wb");
        if (!f) { fail("Could not save the lyrics model. Is the disk full?"); return false; }
        bool wrote = true;
        const int64_t before = have;
        const int st = httpGet(kModelUrl, [&](const void* d, size_t n, double) {
            wrote = std::fwrite(d, 1, n, f) == n;
            have += int64_t(n);
            prog_ = float(double(have) / double(kModelBytes));
            return wrote && !cancel_ && have <= kModelBytes;
        }, have);
        wrote = std::fclose(f) == 0 && wrote;
        if (cancel_) break;
        if (!wrote) { fail("Could not save the lyrics model. Is the disk full?"); return false; }
        if (before && st == 200) { removeFile(part); continue; }   // server ignored the resume point
        stalls = have > before ? 0 : stalls + 1;
        if (stalls >= 3) { fail("Could not download the lyrics model. Check your internet connection. It will carry on where it stopped."); return false; }
    }
    if (cancel_) return false;
    FILE* f = openFileUtf8(part, "rb");
    AVSHA* sha = av_sha_alloc();
    av_sha_init(sha, 256);
    std::vector<uint8_t> b(1 << 20);
    if (f) { for (size_t n; (n = std::fread(b.data(), 1, b.size(), f)) > 0;) av_sha_update(sha, b.data(), n); std::fclose(f); }
    uint8_t dg[32];
    av_sha_final(sha, dg);
    av_free(sha);
    char hex[65];
    for (int i = 0; i < 32; ++i) std::snprintf(hex + i * 2, 3, "%02x", dg[i]);
    if (std::strcmp(hex, kModelSha)) { removeFile(part); fail("The lyrics model was damaged on the way, so it was deleted. Try again."); return false; }
    if (!renameFile(part, modelPath())) { fail("Could not save the lyrics model."); return false; }
    return true;
}

// ---------------------------------------------------------------------------
std::vector<float> readMono16k(const std::string& path, double from, double to, const std::atomic<bool>& stop) {
    std::vector<float> out;
    AudioReader r;
    if (!r.open(path)) return out;
    // 48 kHz -> 16 kHz with a windowed-sinc low-pass
    constexpr int T = 48;
    float h[T + 1];
    float sum = 0;
    for (int i = 0; i <= T; ++i) {
        const double x = i - T / 2, w = 0.5 + 0.5 * std::cos(6.283185307 * x / (T + 2));
        h[i] = float((x == 0 ? 1.0 : std::sin(3.14159265 * x * 0.31) / (3.14159265 * x * 0.31)) * w);
        sum += h[i];
    }
    for (float& v : h) v /= sum;
    const int64_t a = int64_t(from * kRate), b = int64_t(to * kRate);
    constexpr int N = 48000;
    std::vector<float> st(size_t(N) * 2), m(T, 0.0f);
    out.reserve(size_t((b - a) / 3 + 16));
    for (int64_t s = a; s < b + T / 2 && !stop; s += N) {
        r.read(s, st.data(), N);
        const size_t old = m.size();
        m.resize(old + N);
        for (int i = 0; i < N; ++i) m[old + size_t(i)] = 0.5f * (st[size_t(i) * 2] + st[size_t(i) * 2 + 1]);
        for (size_t i = 0; i + T < m.size() && i < size_t(N); i += 3) {
            float v = 0;
            for (int k = 0; k <= T; ++k) v += h[k] * m[i + size_t(k)];
            out.push_back(v);
        }
        m.erase(m.begin(), m.begin() + N);
    }
    // the filter starts T samples early: drop its half-length so times line up
    const size_t lag = T / 2 / 3;
    if (out.size() > lag) out.erase(out.begin(), out.begin() + long(lag));
    out.resize(std::min(out.size(), size_t((b - a) / 3)));
    return out;
}

static void fft(std::vector<std::complex<float>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const float ang = -6.2831853f / float(len);
        const std::complex<float> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w(1);
            for (size_t k = 0; k < len / 2; ++k, w *= wl) {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v;
            }
        }
    }
}

Onsets findOnsets(const std::vector<float>& x) {
    constexpr int N = 512, H = 160;
    Onsets o;
    std::vector<float> win(N), prev(N / 2, 0.0f);
    for (int i = 0; i < N; ++i) win[size_t(i)] = 0.5f - 0.5f * std::cos(6.2831853f * float(i) / N);
    std::vector<std::complex<float>> f(N);
    for (size_t c = 0; c * H < x.size(); ++c) {
        for (int i = 0; i < N; ++i) {
            const int64_t k = int64_t(c) * H + i - N / 2;
            f[size_t(i)] = k >= 0 && k < int64_t(x.size()) ? x[size_t(k)] * win[size_t(i)] : 0.0f;
        }
        fft(f);
        float all = 0, voice = 0;
        for (int i = 1; i < N / 2; ++i) {
            const float m = std::log1p(40.0f * std::abs(f[size_t(i)])), d = std::max(0.0f, m - prev[size_t(i)]);
            prev[size_t(i)] = m;
            all += d;
            if (i >= 8 && i < 112) voice += d;   // 250 - 3500 Hz
        }
        o.all.push_back(c ? all : 0);
        o.voice.push_back(c ? voice : 0);
    }
    for (auto* v : {&o.all, &o.voice}) {   // compare with the local average so quiet parts count too
        std::vector<float> s(v->size());
        double run = 0;
        const int W = 60;
        for (int i = -W; i < int(v->size()); ++i) {
            if (i + W < int(v->size())) run += (*v)[size_t(i + W)];
            if (i - W - 1 >= 0) run -= (*v)[size_t(i - W - 1)];
            if (i >= 0) s[size_t(i)] = std::max(0.0f, (*v)[size_t(i)] - 1.1f * float(run / (2 * W + 1)));
        }
        float mx = 1e-6f;
        for (float q : s) mx += q * q;
        mx = std::sqrt(mx / float(std::max<size_t>(1, s.size())));
        for (float& q : s) q /= mx;
        *v = s;
    }
    return o;
}

// Tempo from the autocorrelation, then the best chain of beats through the onsets (Ellis 2007).
std::vector<float> findBeats(const std::vector<float>& on) {
    std::vector<float> out;
    const int n = int(on.size());
    if (n < 400) return out;
    auto ac = [&](int lag) { double s = 0; for (int i = lag; i < n; ++i) s += double(on[size_t(i)]) * on[size_t(i - lag)]; return s / (n - lag); };
    double best = -1, bestLag = 50;
    std::vector<double> a(260);
    for (int l = 15; l < 260; ++l) a[size_t(l)] = ac(l);
    for (double lag = 30; lag <= 100; lag += 0.25) {   // 60 - 200 BPM
        auto at = [&](double q) { const int k = int(q); return k + 1 < 260 ? a[size_t(k)] + (a[size_t(k) + 1] - a[size_t(k)]) * (q - k) : 0.0; };
        double s = at(lag) + 0.5 * at(lag * 2) + 0.25 * at(lag * 0.5);
        const double oct = std::log2(lag / 60.0);   // people hear beats near 100 BPM
        s *= std::exp(-0.5 * oct * oct / (0.55 * 0.55));
        if (s > best) { best = s; bestLag = lag; }
    }
    if (best <= 0) return out;
    std::vector<float> score(on), sm(on.size());
    for (int i = 0; i < n; ++i) { float v = 0; for (int k = -3; k <= 3; ++k) if (i + k >= 0 && i + k < n) v += on[size_t(i + k)] * std::exp(-0.25f * float(k * k)); sm[size_t(i)] = v; }
    std::vector<int> from(size_t(n), -1);
    double mean = 0;
    for (float v : sm) mean += v;
    mean /= n;
    for (int i = 0; i < n; ++i) {
        double b = 0;
        for (int p = i - int(bestLag * 1.6); p <= i - int(bestLag * 0.6); ++p) {
            if (p < 0) continue;
            const double r = std::log((i - p) / bestLag), s = score[size_t(p)] - 60.0 * mean * r * r;
            if (from[size_t(i)] < 0 || s > b) { b = s; from[size_t(i)] = p; }
        }
        score[size_t(i)] = float(sm[size_t(i)] + (from[size_t(i)] >= 0 ? b : 0));
    }
    int e = n - 1;
    for (int i = std::max(0, n - int(bestLag * 1.5)); i < n; ++i) if (score[size_t(i)] > score[size_t(e)]) e = i;
    for (int i = e; i >= 0; i = from[size_t(i)]) out.push_back(float(i) / 100.0f);
    std::reverse(out.begin(), out.end());
    // smooth out single-frame jitter
    std::vector<float> r(out);
    for (size_t i = 2; i + 2 < out.size(); ++i) r[i] = (out[i - 2] + out[i - 1] + 2 * out[i] + out[i + 1] + out[i + 2]) / 6.0f;
    return r;
}

// ---------------------------------------------------------------------------
std::vector<SungWord> alignLyrics(const std::string& lyrics, const std::vector<SungWord>& heard) {
    std::vector<SungWord> w;
    std::string ln;
    for (char ch : lyrics + "\n") {
        if (ch != '\n') { ln += ch; continue; }
        while (!ln.empty() && (ln.back() == '\r' || ln.back() == ' ')) ln.pop_back();
        const bool tag = ln.size() > 1 && ln[0] == '[' && ln.back() == ']';   // [Chorus]
        bool first = true;
        if (!tag) for (auto& s : splitWords(ln)) if (!plainWord(s).empty()) { w.push_back({s, -1, -1, first}); first = false; }
        ln.clear();
    }
    const size_t n = w.size(), m = heard.size();
    if (!n || !m || n > 6000 || m > 6000) return {};
    std::vector<std::string> a(n), b(m);
    for (size_t i = 0; i < n; ++i) a[i] = plainWord(w[i].text);
    for (size_t j = 0; j < m; ++j) b[j] = plainWord(heard[j].text);
    std::vector<float> d((n + 1) * (m + 1));
    auto D = [&](size_t i, size_t j) -> float& { return d[i * (m + 1) + j]; };
    for (size_t i = 0; i <= n; ++i) for (size_t j = 0; j <= m; ++j) {
        if (!i || !j) { D(i, j) = 0.7f * float(i + j); continue; }
        D(i, j) = std::min({D(i - 1, j) + 0.7f, D(i, j - 1) + 0.7f, D(i - 1, j - 1) + 1.4f * (1 - wordLikeness(a[i - 1], b[j - 1]))});
    }
    size_t good = 0;
    for (size_t i = n, j = m; i > 0 && j > 0;) {
        if (D(i, j) >= D(i - 1, j) + 0.699f) --i;
        else if (D(i, j) >= D(i, j - 1) + 0.699f) --j;
        else { --i; --j; w[i].t0 = heard[j].t0; w[i].t1 = heard[j].t1; good += wordLikeness(a[i], b[j]) > 0.6f; }
    }
    if (!good) return {};
    for (size_t i = 0; i < n;) {   // words the model missed share the space around them
        if (w[i].t0 >= 0) { ++i; continue; }
        size_t e = i;
        while (e < n && w[e].t0 < 0) ++e;
        const double len = 0.28 * double(e - i);
        double p = i ? w[i - 1].t1 : std::max(0.0, w[e].t0 - len), q = e < n ? w[e].t0 : p + len;
        if (q - p < 0.1 * double(e - i)) { p = std::max(i ? w[i - 1].t0 + 0.05 : 0.0, q - 0.16 * double(e - i)); if (i) w[i - 1].t1 = std::min(w[i - 1].t1, p); }
        q = std::min(q, p + 2 * len);
        for (size_t k = i; k < e; ++k) { w[k].t0 = p + (q - p) * double(k - i) / double(e - i); w[k].t1 = p + (q - p) * double(k - i + 1) / double(e - i); }
        i = e;
    }
    return w;
}

std::vector<Clip> makeCaptions(const std::vector<SungWord>& words, const Clip& owner, int fps) {
    std::vector<std::vector<const SungWord*>> lines;
    size_t chars = 0;
    for (size_t i = 0; i < words.size(); ++i) {
        const SungWord& w = words[i];
        bool cut = lines.empty();
        if (!cut) {
            const SungWord& p = *lines.back().back();
            const size_t n = lines.back().size();
            const char last = p.text.empty() ? ' ' : p.text.back();
            cut = w.line || w.t0 - p.t1 > 0.7 || n >= 9 || chars > 42 || (n >= 4 && (last == ',' || last == '.' || last == '?' || last == '!' || last == ';'));
        }
        if (cut) { lines.emplace_back(); chars = 0; }
        lines.back().push_back(&w);
        chars += w.text.size() + 1;
    }
    const double z = owner.start - owner.in / owner.speed;
    auto T = [&](double s) { return z + s / owner.speed; };
    std::vector<Clip> out;
    for (auto& l : lines) {
        Clip c;
        c.owner = owner.id;
        const double a = std::max(owner.start, std::floor((T(l[0]->t0) - 0.04) * fps) / fps);
        c.start = std::max(0.0, a);
        for (auto* w : l) {
            const std::vector<Phon> ph = syllabify(w->text);
            float sum = 0;
            for (auto& p : ph) sum += p.weight;
            double t = T(w->t0) - c.start;
            const double len = std::max(0.06 * double(ph.size()), T(w->t1) - T(w->t0));
            for (size_t k = 0; k < ph.size(); ++k) {
                Syl y;
                y.word = k == 0; y.text = ph[k].text; y.t = t; y.dur = len * ph[k].weight / sum;
                t += y.dur;
                c.syl.push_back(y);
            }
        }
        c.dur = c.syl.back().t + c.syl.back().dur + 0.6;
        if (!out.empty()) {
            Clip& p = out.back();
            if (c.start <= p.start) c.start = p.start + 1.0 / fps;
            p.dur = std::max(1.0 / fps, std::min(p.dur, c.start - p.start));
        }
        c.dur = std::max(1.0 / fps, std::ceil(c.dur * fps) / fps);
        out.push_back(c);
    }
    if (!out.empty()) out.back().dur = std::max(1.0 / fps, std::min(out.back().dur, owner.end() - out.back().start));
    // key words: the longest-held word of each caption, if it really stands out
    for (auto& c : out) {
        std::vector<std::pair<double, size_t>> h;
        double mean = 0;
        for (size_t i = 0; i < c.syl.size(); ++i) { if (c.syl[i].word) h.push_back({0, i}); h.back().first += c.syl[i].dur; }
        for (auto& q : h) mean += q.first / double(h.size());
        const auto best = std::max_element(h.begin(), h.end());
        if (h.size() > 2 && best->first > mean * 1.35) for (size_t i = best->second; i < c.syl.size() && (i == best->second || !c.syl[i].word); ++i) c.syl[i].key = true;
    }
    return out;
}

// ---------------------------------------------------------------------------
void Transcriber::run() {
#if defined(__x86_64__) && defined(__GNUC__)
    if (!__builtin_cpu_supports("avx2") || !__builtin_cpu_supports("fma")) return fail("Auto lyrics needs a processor from about 2014 or newer (AVX2).");
#endif
    if (!getModel()) { if (cancel_) st_ = State::Idle; return; }
    st_ = State::Listening;
    prog_ = 0;
    const std::vector<float> pcm = readMono16k(job_.path, job_.from, job_.to, cancel_);
    if (cancel_) { st_ = State::Idle; return; }
    if (pcm.size() < 8000) return fail("That clip has no sound to listen to.");
    const Onsets on = findOnsets(pcm);
    res_ = Result();
    res_.job = job_;
    res_.beats = findBeats(on.all);
    for (float& b : res_.beats) b += float(job_.from);

    st_ = State::Writing;
    whisper_log_set([](ggml_log_level, const char*, void*) {}, nullptr);
    whisper_context_params cp = whisper_context_default_params();
    cp.use_gpu = false;
    cp.flash_attn = false;   // word timing needs the plain attention path
    cp.dtw_token_timestamps = true;
    cp.dtw_aheads_preset = WHISPER_AHEADS_LARGE_V3_TURBO;
    FILE* mf = openFileUtf8(modelPath(), "rb");
    if (!mf) return fail("The lyrics model could not be opened.");
    whisper_model_loader ld{};
    ld.context = mf;
    ld.read = [](void* c, void* o, size_t n) { return std::fread(o, 1, n, static_cast<FILE*>(c)); };
    ld.eof = [](void* c) { return std::feof(static_cast<FILE*>(c)) != 0; };
    ld.close = [](void* c) { std::fclose(static_cast<FILE*>(c)); };
    whisper_context* ctx = whisper_init_with_params(&ld, cp);
    if (!ctx) return fail("The lyrics model could not be loaded. It needs about 1.5 GB of free memory.");

    whisper_full_params wp = whisper_full_default_params(WHISPER_SAMPLING_BEAM_SEARCH);
    const int hc = std::max(1, int(std::thread::hardware_concurrency()));
    wp.n_threads = std::min(8, hc > 4 ? hc - 2 : hc);
    wp.beam_search.beam_size = 5;
    wp.language = job_.language.c_str();
    wp.no_context = true;        // songs repeat; feeding old lines back makes the model loop
    wp.suppress_nst = true;
    wp.token_timestamps = true;
    wp.print_progress = wp.print_realtime = wp.print_timestamps = wp.print_special = false;
    std::string hint = job_.lyrics.substr(0, 700);
    if (!hint.empty()) { wp.initial_prompt = hint.c_str(); wp.carry_initial_prompt = false; }
    wp.progress_callback = [](whisper_context*, whisper_state*, int p, void* u) { static_cast<Transcriber*>(u)->prog_ = float(p) / 100.0f; };
    wp.progress_callback_user_data = this;
    wp.abort_callback = [](void* u) { return static_cast<Transcriber*>(u)->cancel_.load(); };
    wp.abort_callback_user_data = this;
    const int rc = whisper_full(ctx, wp, pcm.data(), int(pcm.size()));
    if (cancel_ || rc != 0) { whisper_free(ctx); if (cancel_) st_ = State::Idle; else fail("Listening stopped with an error."); return; }

    struct Raw { std::string text; double t; bool line; };
    std::vector<Raw> raw;
    const whisper_token eot = whisper_token_eot(ctx);
    std::string lastSeg;
    int repeats = 0;
    for (int s = 0; s < whisper_full_n_segments(ctx); ++s) {
        const std::string seg = whisper_full_get_segment_text(ctx, s);
        repeats = seg == lastSeg ? repeats + 1 : 0;
        lastSeg = seg;
        const std::string pl = plainWord(seg);
        // sound descriptions and stuck loops are not lyrics
        if (pl.empty() || seg.find('[') != std::string::npos || seg.find("\xE2\x99\xAA") != std::string::npos || repeats > 6) continue;
        bool first = true, paren = false;
        for (int k = 0; k < whisper_full_n_tokens(ctx, s); ++k) {
            const whisper_token_data d = whisper_full_get_token_data(ctx, s, k);
            if (d.id >= eot) continue;
            const std::string t = whisper_full_get_token_text(ctx, s, k);
            (void)paren;
            const double at = d.t_dtw >= 0 ? d.t_dtw / 100.0 : d.t0 / 100.0 + 0.3;
            if (raw.empty() || first || (!t.empty() && t[0] == ' ')) { raw.push_back({t.substr(!t.empty() && t[0] == ' '), at, first}); first = false; }
            else raw.back().text += t;
        }
    }
    whisper_free(ctx);
    raw.erase(std::remove_if(raw.begin(), raw.end(), [](const Raw& r) { return plainWord(r.text).empty(); }), raw.end());
    if (raw.empty()) return fail("No words were heard in this part. Try a section with vocals.");

    // The model marks a word near its middle, about 0.29 s after it starts. Move to the vocal attack there.
    std::vector<SungWord> w;
    for (auto& r : raw) {
        const double guess = r.t - 0.29, floor_ = w.empty() ? 0 : w.back().t0 + 0.07;
        double best = -1, at = std::max(floor_, guess);
        for (int i = std::max(0, int(std::max(floor_, guess - 0.16) * 100)); i < std::min(int(on.voice.size()), int((guess + 0.16) * 100)); ++i) {
            const double x = (i / 100.0 - guess) / 0.075, s = (0.35 + on.voice[size_t(i)]) * std::exp(-0.5 * x * x);
            if (s > best) { best = s; at = i / 100.0; }
        }
        w.push_back({r.text, std::max(at, floor_) , 0, r.line});
    }
    // a word lasts until the next one, unless the voice stops first
    for (size_t i = 0; i < w.size(); ++i) {
        size_t syl = syllabify(w[i].text).size();
        const double next = i + 1 < w.size() ? w[i + 1].t0 : double(pcm.size()) / 16000, longest = 0.5 + 0.35 * double(syl);
        w[i].t1 = std::min(next, w[i].t0 + longest);
    }
    for (auto& q : w) { q.t0 += job_.from; q.t1 += job_.from; }
    if (!job_.lyrics.empty()) {
        std::vector<SungWord> a = alignLyrics(job_.lyrics, w);
        if (a.empty()) return fail("Those lyrics don't seem to match this song.");
        w = a;
    }
    res_.words = w;
    prog_ = 1;
    st_ = State::Done;
}

}  // namespace sm
