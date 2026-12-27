#include "phonetics.h"
#include "embed_lyrics.h"
#include "stb_image.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace sm {

// Dictionary (CMUdict): u32 size, then zlib of lines "K suffix \t phonemes \n". K-1 letters are
// shared with the word before. Phonemes are one byte: consonants 'a'.., vowels 0x80 + index, +16 if stressed.
enum { AA, AE, AH, AO, AW, AY, EH, ER, EY, IH, IY, OW, OY, UH, UW };
static const char* kCons[] = {"B", "CH", "D", "DH", "F", "G", "HH", "JH", "K", "L", "M", "N", "NG", "P", "R", "S", "SH", "T", "TH", "V", "W", "Y", "Z", "ZH"};
// ending sounds that sound alike share a class
static const char kClass[] = {'p', 's', 't', 's', 'f', 'k', 'h', 's', 'k', 'l', 'n', 'n', 'n', 'p', 'r', 's', 's', 't', 's', 'f', 'w', 'y', 's', 's'};

struct Dict {
    struct E { uint32_t w; uint32_t p; };
    std::vector<char> pool;
    std::vector<E> e;
    Dict() {
        const unsigned char* d = g_lyricDict;
        const int size = int(d[0] | d[1] << 8 | d[2] << 16 | d[3] << 24);
        std::vector<char> raw(static_cast<size_t>(size));
        if (stbi_zlib_decode_buffer(raw.data(), size, reinterpret_cast<const char*>(d + 4), int(g_lyricDictEnd - d - 4)) != size) return;
        pool.reserve(size_t(size) * 2);
        e.reserve(125000);
        std::string w;
        for (const char *p = raw.data(), *end = p + size; p < end;) {
            const char* tab = static_cast<const char*>(std::memchr(p + 1, '\t', size_t(end - p - 1)));
            const char* nl = tab ? static_cast<const char*>(std::memchr(tab, '\n', size_t(end - tab))) : nullptr;
            if (!nl) break;
            w.resize(size_t(*p) - 1);
            w.append(p + 1, tab);
            E x;
            x.w = uint32_t(pool.size()); pool.insert(pool.end(), w.begin(), w.end()); pool.push_back(0);
            x.p = uint32_t(pool.size()); pool.insert(pool.end(), tab + 1, nl); pool.push_back(0);
            e.push_back(x);
            p = nl + 1;
        }
    }
    const char* find(const std::string& w) const {
        auto it = std::lower_bound(e.begin(), e.end(), w, [&](const E& a, const std::string& b) { return std::strcmp(&pool[a.w], b.c_str()) < 0; });
        return it != e.end() && w == &pool[it->w] ? &pool[it->p] : nullptr;
    }
};
static const Dict& dict() { static Dict d; return d; }

static bool isPunct(unsigned char c) { return c < 0x80 && !std::isalnum(c) && c != '\''; }

std::string plainWord(const std::string& w) {
    std::string o;
    for (size_t i = 0; i < w.size(); ++i) {
        const unsigned char c = uint8_t(w[i]);
        if (c == 0xE2 && i + 2 < w.size() && uint8_t(w[i + 1]) == 0x80) {   // curly quotes, dashes
            if (uint8_t(w[i + 2]) == 0x99 || uint8_t(w[i + 2]) == 0x98) o += '\'';
            i += 2;
        } else if (!isPunct(c)) o += char(c < 0x80 ? std::tolower(c) : c);
    }
    while (!o.empty() && o.front() == '\'') o.erase(0, 1);
    return o;
}

std::vector<std::string> splitWords(const std::string& s) {
    std::vector<std::string> o;
    std::string w;
    for (char c : s + " ") {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { if (!w.empty()) o.push_back(w); w.clear(); }
        else w += c;
    }
    return o;
}

float wordLikeness(const std::string& a, const std::string& b) {
    if (a == b) return 1;
    if (a.empty() || b.empty()) return 0;
    std::vector<int> d(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j) d[j] = int(j);
    for (size_t i = 1; i <= a.size(); ++i) {
        int diag = d[0];
        d[0] = int(i);
        for (size_t j = 1; j <= b.size(); ++j) {
            const int up = d[j];
            d[j] = std::min({up + 1, d[j - 1] + 1, diag + (a[i - 1] != b[j - 1])});
            diag = up;
        }
    }
    return 1.0f - float(d[b.size()]) / float(std::max(a.size(), b.size()));
}

struct Sound { int vowel; bool stress; std::string onset, coda; };   // coda: raw consonant bytes

static bool legalOnset(const std::string& c) {
    if (c.size() <= 1) return c != std::string(1, char('a' + 12));   // NG never starts a syllable
    static const char* ok[] = {"B L", "B R", "D R", "F L", "F R", "G L", "G R", "K L", "K R", "K W", "P L", "P R", "S K", "S L", "S M", "S N", "S P", "S T", "S W", "SH R", "T R", "T W", "TH R", "HH Y", "K Y", "M Y", "P Y", "F Y", "B Y", "S K R", "S P R", "S T R", "S P L", "S K W"};
    std::string n;
    for (char x : c) { if (!n.empty()) n += ' '; n += kCons[x - 'a']; }
    for (auto o : ok) if (n == o) return true;
    return false;
}

static std::vector<Sound> soundsOf(const char* ph) {
    std::vector<Sound> o;
    std::string run;
    for (const char* p = ph; *p; ++p) {
        const uint8_t c = uint8_t(*p);
        if (c < 0x80) { run += *p; continue; }
        Sound s{int(c & 15), (c & 16) != 0, "", ""};
        if (o.empty()) s.onset = run;
        else {   // as many consonants as can start a syllable go to the next one
            size_t k = 0;
            while (k < run.size() && !legalOnset(run.substr(k))) ++k;
            if (o.back().stress && k == 0 && run.size() > 1) k = 1;
            o.back().coda = run.substr(0, k);
            s.onset = run.substr(k);
        }
        run.clear();
        o.push_back(s);
    }
    if (!o.empty()) o.back().coda = run;
    return o;
}

static bool lookup(const std::string& w, std::vector<Sound>& out) {
    if (w.empty()) return false;
    if (const char* p = dict().find(w)) { out = soundsOf(p); return !out.empty(); }
    auto tail = [&](const char* s) { const size_t n = std::strlen(s); return w.size() > n + 1 && !w.compare(w.size() - n, n, s); };
    if (tail("in'")) return lookup(w.substr(0, w.size() - 1) + "g", out);                          // runnin' -> running
    if (tail("'s") && lookup(w.substr(0, w.size() - 2), out)) { out.back().coda += 'p'; return true; }
    if (tail("s") && lookup(w.substr(0, w.size() - 1), out)) { out.back().coda += 'p'; return true; }
    std::string sq;                                                                                 // yeahhh -> yeah
    for (char c : w) if (sq.size() < 1 || c != sq.back()) sq += c;
    return sq != w && sq.size() > 1 && lookup(sq, out);
}

static bool vowelAt(const std::string& s, size_t i) {
    const uint8_t c = uint8_t(s[i]) | 32;
    if (uint8_t(s[i]) >= 0xC3) return true;                    // accented letters are nearly always vowels
    if (uint8_t(s[i]) >= 0x80) return false;                   // continuation byte
    return std::strchr("aeiou", c) || (c == 'y' && i > 0 && !(i + 1 < s.size() && std::strchr("aeiou", uint8_t(s[i + 1]) | 32)));
}

// Cuts the spelling into `want` pieces (0 = guess the number).
static std::vector<std::string> cutLetters(const std::string& w, int want) {
    struct G { size_t a, b; };
    std::vector<G> g;
    for (size_t i = 0; i < w.size(); ++i)
        if (vowelAt(w, i)) {
            size_t j = i + 1;
            while (j < w.size() && (vowelAt(w, j) || (uint8_t(w[j]) & 0xC0) == 0x80)) ++j;
            g.push_back({i, j});
            i = j - 1;
        }
    auto low = [&](size_t i) { return i < w.size() ? char(uint8_t(w[i]) | 32) : ' '; };
    size_t letters = w.size();
    while (letters > 0 && isPunct(uint8_t(w[letters - 1]))) --letters;
    auto silent = [&](size_t k) {   // -e, -es, -ed endings that are not pronounced
        const G& x = g[k];
        if (k == 0 || x.b - x.a != 1 || low(x.a) != 'e') return false;
        if (x.b == letters) return !(low(x.a - 1) == 'l' && x.a >= 2 && !vowelAt(w, x.a - 2));
        if (x.b + 1 == letters && low(x.b) == 'd') return low(x.a - 1) != 't' && low(x.a - 1) != 'd';
        if (x.b + 1 == letters && low(x.b) == 's') return !std::strchr("szxcgh", low(x.a - 1));
        return false;
    };
    for (size_t k = g.size(); k-- > 1;) if ((want == 0 || int(g.size()) > want) && silent(k)) g.erase(g.begin() + long(k));
    if (want == 0) want = std::max<int>(1, int(g.size()));
    while (int(g.size()) > want) {   // silent letter inside: drop the lone e, else the last one
        size_t k = g.size() - 1;
        for (size_t i = 1; i < g.size(); ++i) if (g[i].b - g[i].a == 1 && low(g[i].a) == 'e') k = i;
        g.erase(g.begin() + long(k));
    }
    while (int(g.size()) < want) {   // "ia", "eo", "ying": split the longest vowel run
        size_t k = 0;
        for (size_t i = 0; i < g.size(); ++i) if (g[i].b - g[i].a > g[k].b - g[k].a) k = i;
        if (g.empty() || g[k].b - g[k].a < 2) break;
        const size_t m = g[k].a + (g[k].b - g[k].a) / 2 + ((g[k].b - g[k].a) % 2 && g[k].b - g[k].a > 2 ? 1 : 0);
        const G r{m, g[k].b};
        g[k].b = m;
        g.insert(g.begin() + long(k) + 1, r);
    }
    std::vector<std::string> out;
    size_t at = 0;
    for (size_t k = 0; k + 1 < g.size(); ++k) {
        const size_t a = g[k].b, b = g[k + 1].a, n = b - a;
        size_t cut = a;
        if (n >= 2) {
            static const char* keep[] = {"th", "sh", "ch", "ph", "wh", "bl", "br", "cl", "cr", "dr", "fl", "fr", "gl", "gr", "pl", "pr", "tr", "st"};
            cut = b - 1;
            const char two[3] = {low(b - 2), low(b - 1), 0};
            for (auto s : keep) if (!std::strcmp(two, s)) cut = b - 2;
            if (low(a) == 'c' && low(a + 1) == 'k' && n == 2) cut = b;
            if (low(b - 1) == low(b - 2)) cut = b - 1;
            if (low(b - 2) == 'n' && low(b - 1) == 'g') cut = b;
        }
        while (cut < w.size() && (uint8_t(w[cut]) & 0xC0) == 0x80) ++cut;
        if (cut <= at) cut = at + 1;
        out.push_back(w.substr(at, cut - at));
        at = cut;
    }
    out.push_back(w.substr(at));
    return out;
}

std::vector<Phon> syllabify(const std::string& word) {
    std::vector<std::string> parts;
    std::string clean;
    if (word.find('|') != std::string::npos) {
        std::string p;
        for (char c : word + "|") { if (c == '|') { if (!p.empty()) parts.push_back(p); p.clear(); } else { p += c; clean += c; } }
        if (!clean.empty()) while (clean.back() == '|') clean.pop_back();
    } else clean = word;
    // "neon-light": each half on its own
    const size_t dash = parts.empty() ? clean.find('-', 1) : std::string::npos;
    if (dash != std::string::npos && dash + 1 < clean.size() && std::isalnum(uint8_t(clean[dash + 1])) && std::isalnum(uint8_t(clean[dash - 1]))) {
        auto a = syllabify(clean.substr(0, dash + 1)), b = syllabify(clean.substr(dash + 1));
        a.insert(a.end(), b.begin(), b.end());
        return a;
    }
    std::vector<Sound> s;
    const bool known = lookup(plainWord(clean), s);
    if (parts.empty()) parts = cutLetters(clean, known ? int(s.size()) : 0);
    std::vector<Phon> o(parts.size());
    for (size_t i = 0; i < parts.size(); ++i) {
        Phon& p = o[i];
        p.text = parts[i];
        if (known && parts.size() == s.size()) {
            const Sound& x = s[i];
            p.stress = x.stress;
            const int v = x.vowel == AO ? AA : x.vowel;
            const bool weak = !x.stress && (x.vowel == AH || x.vowel == IH || x.vowel == EH || x.vowel == UH);
            if (!weak) {
                p.loose = std::string(1, char('A' + v));
                p.tight = p.loose;
                for (char c : x.coda) { const char k = kClass[c - 'a']; if (p.tight.back() != k || p.tight.size() == 1) p.tight += k; }
            }
            static const float len[] = {1.1f, 1.1f, 0.8f, 1.15f, 1.3f, 1.3f, 0.9f, 1.05f, 1.2f, 0.8f, 1.05f, 1.2f, 1.35f, 0.85f, 1.1f};
            p.weight = len[x.vowel] * (x.stress ? 1.25f : 0.8f) + 0.12f * float(x.coda.size() + x.onset.size());
        } else {   // not in the dictionary: go by spelling
            const std::string l = plainWord(p.text);
            size_t a = 0;
            while (a < l.size() && !vowelAt(l, a)) ++a;
            size_t b = a;
            while (b < l.size() && (vowelAt(l, b) || (uint8_t(l[b]) & 0xC0) == 0x80)) ++b;
            p.stress = i == 0 || parts.size() == 1;
            if (a < l.size()) {
                p.loose = "~" + l.substr(a, b - a);
                p.tight = p.loose + l.substr(b);
                while (p.tight.size() > 2 && (p.tight.back() == 's' || p.tight.back() == 'e' || p.tight.back() == '\'')) p.tight.pop_back();
            }
            p.weight = 0.8f + 0.1f * float(l.size());
        }
    }
    return o;
}

}  // namespace sm
