#include "updater.h"
#include "common.h"
#include "platform.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <vector>

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/sha.h>
}

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace sm {

int compareVersions(const std::string& a, const std::string& b) {
    int x[3] = {0, 0, 0}, y[3] = {0, 0, 0};
    std::sscanf(a.c_str() + (a[0] == 'v' || a[0] == 'V'), "%d.%d.%d", &x[0], &x[1], &x[2]);
    std::sscanf(b.c_str() + (b[0] == 'v' || b[0] == 'V'), "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; ++i) if (x[i] != y[i]) return x[i] - y[i];
    return 0;
}

// ---- just enough JSON for one release object ----
namespace {
struct Js {
    const char* p; const char* e;
    void ws() { while (p < e && std::strchr(" \t\r\n", *p)) ++p; }
    bool eat(char c) { ws(); if (p < e && *p == c) { ++p; return true; } return false; }
    static void utf8(std::string& o, unsigned c) {
        if (c < 0x80) o += char(c);
        else if (c < 0x800) { o += char(0xC0 | c >> 6); o += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += char(0xE0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
        else { o += char(0xF0 | c >> 18); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
    }
    unsigned hex4() { unsigned v = 0; for (int i = 0; i < 4 && p < e; ++i, ++p) v = v * 16 + unsigned(*p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10); return v; }
    bool str(std::string& o) {
        if (!eat('"')) return false;
        o.clear();
        while (p < e && *p != '"') {
            if (*p != '\\') { o += *p++; continue; }
            if (++p >= e) return false;
            const char c = *p++;
            if (c == 'n') o += '\n'; else if (c == 't') o += '\t'; else if (c == 'r') {} else if (c == 'b' || c == 'f') {}
            else if (c == 'u') {
                unsigned v = hex4();
                if (v >= 0xD800 && v < 0xDC00 && e - p > 6 && p[0] == '\\' && p[1] == 'u') { p += 2; v = 0x10000 + ((v - 0xD800) << 10) + (hex4() - 0xDC00); }
                utf8(o, v);
            } else o += c;
        }
        return p < e && *p++ == '"';
    }
    // Calls f(key) with the parser on each value; f must consume it.
    template <class F> bool object(F f) {
        if (!eat('{')) return false;
        if (eat('}')) return true;
        do { std::string k; if (!str(k) || !eat(':') || !f(k)) return false; } while (eat(','));
        return eat('}');
    }
    bool skip(int depth = 0) {
        ws();
        if (p >= e || depth > 40) return false;
        if (*p == '"') { std::string s; return str(s); }
        if (*p == '{') return object([&](const std::string&) { return skip(depth + 1); });
        if (*p == '[') { ++p; if (eat(']')) return true; do { if (!skip(depth + 1)) return false; } while (eat(',')); return eat(']'); }
        while (p < e && !std::strchr(",]} \t\r\n", *p)) ++p;
        return true;
    }
    bool strOrNull(std::string& o) { ws(); if (p < e && *p == '"') return str(o); return skip(); }
};
bool endsWith(const std::string& s, const char* t) { const size_t n = std::strlen(t); return s.size() >= n && !s.compare(s.size() - n, n, t); }
}  // namespace

bool parseRelease(const std::string& json, ReleaseInfo& r) {
    Js j{json.data(), json.data() + json.size()};
    r = ReleaseInfo();
    const bool ok = j.object([&](const std::string& k) {
        if (k == "tag_name") return j.strOrNull(r.version);
        if (k == "body") return j.strOrNull(r.notes);
        if (k == "html_url") return j.strOrNull(r.page);
        if (k != "assets") return j.skip();
        if (!j.eat('[')) return false;
        if (j.eat(']')) return true;
        do {
            std::string name, url, digest;
            if (!j.object([&](const std::string& a) {
                    if (a == "name") return j.strOrNull(name);
                    if (a == "browser_download_url") return j.strOrNull(url);
                    if (a == "digest") return j.strOrNull(digest);
                    return j.skip();
                })) return false;
            if (endsWith(name, "-setup.exe")) {
                r.setupName = name; r.setupUrl = url;
                if (!digest.compare(0, 7, "sha256:")) r.sha256 = digest.substr(7);
            } else if (name == "SHA256SUMS.txt") r.sumsUrl = url;
        } while (j.eat(','));
        return j.eat(']');
    });
    if (!r.version.empty() && (r.version[0] == 'v' || r.version[0] == 'V')) r.version.erase(0, 1);
    return ok && !r.version.empty();
}

#if defined(_WIN32)
int httpGet(const std::string& url, const HttpSink& sink, int64_t from) {
    auto wide = [](const std::string& s) { return std::wstring(s.begin(), s.end()); };   // URLs are ASCII
    const std::wstring u = wide(url);
    URL_COMPONENTS c{};
    wchar_t host[256], path[4096];
    c.dwStructSize = sizeof c;
    c.lpszHostName = host; c.dwHostNameLength = 256;
    c.lpszUrlPath = path; c.dwUrlPathLength = 4096;
    if (!WinHttpCrackUrl(u.c_str(), 0, 0, &c) || c.nScheme != INTERNET_SCHEME_HTTPS) return 0;
    int status = 0;
    std::wstring head = L"Accept: application/vnd.github+json, */*\r\n";
    if (from > 0) head += L"Range: bytes=" + std::to_wstring(from) + L"-\r\n";
    HINTERNET s = WinHttpOpen(wide(httpUserAgent()).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!s) s = WinHttpOpen(wide(httpUserAgent()).c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    HINTERNET n = s ? WinHttpConnect(s, host, c.nPort, 0) : nullptr;
    HINTERNET r = n ? WinHttpOpenRequest(n, L"GET", path, nullptr, nullptr, nullptr, WINHTTP_FLAG_SECURE) : nullptr;
    if (r && WinHttpSendRequest(r, head.c_str(), DWORD(-1), nullptr, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        DWORD v = 0, sz = sizeof v;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &v, &sz, nullptr);
        status = int(v);
        DWORD len = 0;
        sz = sizeof len;
        if (!WinHttpQueryHeaders(r, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &len, &sz, nullptr)) len = 0;
        std::string b(65536, 0);
        for (;;) {
            DWORD got = 0;
            if (!WinHttpReadData(r, &b[0], DWORD(b.size()), &got)) { status = 0; break; }
            if (!got) break;
            if ((status == 200 || status == 206) && !sink(b.data(), got, len)) { status = 0; break; }
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (n) WinHttpCloseHandle(n);
    if (s) WinHttpCloseHandle(s);
    return status;
}
#else
int httpGet(const std::string& url, const HttpSink& sink, int64_t from) {
    if (url.find('\'') != std::string::npos) return 0;
    FILE* f = popen(("curl -sL --fail --proto '=https' --max-time 7200 -A '" + httpUserAgent() + "' " +
                     (from > 0 ? "-H 'Range: bytes=" + std::to_string(from) + "-' " : "") + "-w '%{http_code}' '" + url + "' 2>/dev/null").c_str(), "r");
    if (!f) return 0;
    std::string tail;   // the last 3 bytes are the status, not data
    std::vector<char> b(65536);
    bool ok = true;
    for (size_t n; ok && (n = fread(b.data(), 1, b.size(), f)) > 0;) {
        tail.append(b.data(), n);
        if (tail.size() > 3) { ok = sink(tail.data(), tail.size() - 3, 0); tail.erase(0, tail.size() - 3); }
    }
    const int rc = pclose(f);
    const int st = std::atoi(tail.c_str());
    return ok && (rc == 0 || st >= 400) ? st : 0;
}
#endif

Updater::~Updater() { cancel_ = true; if (th_.joinable()) th_.join(); }
ReleaseInfo Updater::info() { std::lock_guard<std::mutex> lk(mu_); return info_; }
std::string Updater::error() { std::lock_guard<std::mutex> lk(mu_); return err_; }
std::string Updater::setupPath() { std::lock_guard<std::mutex> lk(mu_); return file_; }
void Updater::fail(const std::string& e) { { std::lock_guard<std::mutex> lk(mu_); err_ = e; } st_ = State::Failed; }

void Updater::run(void (Updater::*job)()) {
    if (th_.joinable()) th_.join();
    cancel_ = false;
    th_ = std::thread(job, this);
}
void Updater::check() {
    if (st_ == State::Checking || st_ == State::Downloading) return;
    st_ = State::Checking;
    run(&Updater::doCheck);
}
void Updater::download() {
    if (st_ == State::Checking || st_ == State::Downloading) return;
    st_ = State::Downloading;
    prog_ = 0;
    run(&Updater::doDownload);
}

void Updater::doCheck() {
    std::string body;
    const int st = httpGet(std::string("https://api.github.com/repos/") + kUpdateRepo + "/releases/latest",
                           [&](const void* d, size_t n, double) { body.append(static_cast<const char*>(d), n); return body.size() < (8u << 20); });
    if (st == 404) return fail("No public release found yet.");
    if (st == 403 || st == 429) return fail("GitHub is busy. Try again in a few minutes.");
    if (st != 200) return fail("Could not reach GitHub. Check your internet connection.");
    ReleaseInfo r;
    if (!parseRelease(body, r)) return fail("GitHub sent an answer SMEARMOSH could not read.");
    { std::lock_guard<std::mutex> lk(mu_); info_ = r; }
    st_ = compareVersions(r.version, kAppVersion) > 0 ? State::Available : State::UpToDate;
}

void Updater::doDownload() {
    ReleaseInfo r = info();
    if (r.setupUrl.empty()) return fail("This release has no installer attached.");
    if (r.sha256.empty() && !r.sumsUrl.empty()) {
        std::string sums;
        if (httpGet(r.sumsUrl, [&](const void* d, size_t n, double) { sums.append(static_cast<const char*>(d), n); return sums.size() < 65536; }) == 200) {
            const size_t k = sums.find(r.setupName);
            const size_t l = k == std::string::npos ? k : sums.rfind('\n', k);
            if (k != std::string::npos) r.sha256 = sums.substr(l == std::string::npos ? 0 : l + 1, 64);
        }
    }
    if (r.sha256.size() != 64) return fail("This release has no checksum, so it can't be installed safely.");

    const std::string dir = joinPath(configDir(), "update");
    ensureDir(dir);
    const std::string path = joinPath(dir, "SMEARMOSH-setup.exe");
    FILE* f = openFileUtf8(path, "wb");
    if (!f) return fail("Could not save the download.");
    AVSHA* sha = av_sha_alloc();
    av_sha_init(sha, 256);
    double done = 0;
    bool wrote = true;
    const int st = httpGet(r.setupUrl, [&](const void* d, size_t n, double total) {
        wrote = std::fwrite(d, 1, n, f) == n;
        av_sha_update(sha, static_cast<const uint8_t*>(d), n);
        done += double(n);
        if (total > 0) prog_ = float(done / total);
        return wrote && !cancel_;
    });
    wrote = std::fclose(f) == 0 && wrote;
    uint8_t dg[32];
    av_sha_final(sha, dg);
    av_free(sha);
    char hex[65];
    for (int i = 0; i < 32; ++i) std::snprintf(hex + i * 2, 3, "%02x", dg[i]);
    for (char& c : r.sha256) if (c >= 'A' && c <= 'F') c = char(c + 32);
    if (cancel_) { removeFile(path); st_ = State::Available; return; }
    if (!wrote) { removeFile(path); return fail("Could not save the download. Is the disk full?"); }
    if (st != 200) { removeFile(path); return fail("The download stopped early. Try again."); }
    if (r.sha256 != hex) { removeFile(path); return fail("The download was damaged, so it was deleted. Try again."); }
    { std::lock_guard<std::mutex> lk(mu_); file_ = path; }
    st_ = State::Ready;
}

}  // namespace sm
