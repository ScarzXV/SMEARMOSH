#include "platform.h"
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace fs = std::filesystem;

namespace sm {

#if defined(_WIN32)
static std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    w.resize(n - 1);
    return w;
}
static std::string narrow(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    s.resize(n - 1);
    return s;
}

// IFileOpenDialog for both files and folders (modern Explorer-style picker).
static std::string runDialog(bool folder, const std::string& start) {
    std::string result;
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog, (void**)&dlg))) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | (folder ? DWORD(FOS_PICKFOLDERS) : DWORD(0)));
        if (folder) {
            dlg->SetTitle(L"Choose export folder");
            if (!start.empty()) {
                IShellItem* si = nullptr;
                if (SUCCEEDED(SHCreateItemFromParsingName(widen(start).c_str(), nullptr, IID_IShellItem, (void**)&si))) {
                    dlg->SetFolder(si);
                    si->Release();
                }
            }
        } else {
            dlg->SetTitle(L"Open photo or video");
            COMDLG_FILTERSPEC types[] = {
                {L"Media", L"*.mp4;*.mov;*.mkv;*.avi;*.webm;*.m4v;*.gif;*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.psd"},
                {L"Videos", L"*.mp4;*.mov;*.mkv;*.avi;*.webm;*.m4v;*.gif"},
                {L"Images", L"*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.psd"},
                {L"All files", L"*.*"}};
            dlg->SetFileTypes(4, types);
        }
        if (SUCCEEDED(dlg->Show(nullptr))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item))) {
                PWSTR p = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                    result = narrow(p);
                    CoTaskMemFree(p);
                }
                item->Release();
            }
        }
        dlg->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}
std::string openMediaDialog() { return runDialog(false, ""); }
std::string pickFolderDialog(const std::string& start) { return runDialog(true, start); }
void revealFolder(const std::string& path) {
    ShellExecuteW(nullptr, L"open", widen(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
std::string configDir() {
    const wchar_t* app = _wgetenv(L"APPDATA");
    std::string d = app ? joinPath(narrow(app), "SMEARMOSH") : "SMEARMOSH";
    ensureDir(d);
    return d;
}
std::string defaultExportDir() {
    // FOLDERID_Videos, spelled out so no extra GUID libraries are needed
    static const GUID kVideos = {0x18989B1D, 0x99B5, 0x455B, {0x84, 0x1C, 0xAB, 0x7C, 0x74, 0xE4, 0xDD, 0xFC}};
    PWSTR p = nullptr;
    std::string base;
    if (SUCCEEDED(SHGetKnownFolderPath(kVideos, 0, nullptr, &p))) base = narrow(p);
    if (p) CoTaskMemFree(p);
    if (base.empty()) { const wchar_t* u = _wgetenv(L"USERPROFILE"); base = u ? narrow(u) : "."; }
    return joinPath(base, "SMEARMOSH");
}
static fs::path toPath(const std::string& s) { return fs::path(widen(s)); }

#else   // ---------------- Linux / macOS ----------------

static std::string runCapture(const std::string& cmd) {
    std::string out;
    FILE* f = popen(cmd.c_str(), "r");
    if (!f) return out;
    char buf[4096];
    while (fgets(buf, sizeof buf, f)) out += buf;
    pclose(f);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}
static std::string shellQuote(const std::string& s) {
    std::string q = "'";
    for (char c : s) q += (c == '\'') ? std::string("'\\''") : std::string(1, c);
    return q + "'";
}
std::string openMediaDialog() {
#if defined(__APPLE__)
    return runCapture("osascript -e 'POSIX path of (choose file with prompt \"Open photo or video\")' 2>/dev/null");
#else
    std::string r = runCapture("zenity --file-selection --title='Open photo or video' "
        "--file-filter='Media | *.mp4 *.mov *.mkv *.avi *.webm *.m4v *.gif *.png *.jpg *.jpeg *.bmp *.tga' "
        "--file-filter='All files | *' 2>/dev/null");
    if (r.empty()) r = runCapture("kdialog --getopenfilename . 2>/dev/null");
    return r;
#endif
}
std::string pickFolderDialog(const std::string& start) {
#if defined(__APPLE__)
    (void)start;
    return runCapture("osascript -e 'POSIX path of (choose folder with prompt \"Choose export folder\")' 2>/dev/null");
#else
    std::string r = runCapture("zenity --file-selection --directory --title='Choose export folder' --filename=" +
                               shellQuote(start + "/") + " 2>/dev/null");
    if (r.empty()) r = runCapture("kdialog --getexistingdirectory " + shellQuote(start) + " 2>/dev/null");
    return r;
#endif
}
void revealFolder(const std::string& path) {
#if defined(__APPLE__)
    std::string cmd = "open " + shellQuote(path) + " &";
#else
    std::string cmd = "xdg-open " + shellQuote(path) + " >/dev/null 2>&1 &";
#endif
    int r = std::system(cmd.c_str());
    (void)r;
}
std::string configDir() {
    const char* home = std::getenv("HOME");
#if defined(__APPLE__)
    std::string d = std::string(home ? home : ".") + "/Library/Application Support/SMEARMOSH";
#else
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    std::string d = xdg ? std::string(xdg) + "/smearmosh" : std::string(home ? home : ".") + "/.config/smearmosh";
#endif
    ensureDir(d);
    return d;
}
std::string defaultExportDir() {
    const char* home = std::getenv("HOME");
    std::string h = home ? home : ".";
    return h + (fs::exists(h + "/Videos") ? "/Videos/SMEARMOSH" : "/SMEARMOSH");
}
static fs::path toPath(const std::string& s) { return fs::path(s); }
#endif

bool ensureDir(const std::string& path) {
    std::error_code ec;
    fs::create_directories(toPath(path), ec);
    return fs::is_directory(toPath(path), ec);
}

std::string joinPath(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    char last = a.back();
#if defined(_WIN32)
    const char sep = '\\';
#else
    const char sep = '/';
#endif
    return (last == '/' || last == '\\') ? a + b : a + sep + b;
}

std::string timestampName(const char* prefix, const char* ext) {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s_%04d%02d%02d_%02d%02d%02d.%s", prefix, tm.tm_year + 1900, tm.tm_mon + 1,
                  tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, ext);
    return buf;
}

// ---- settings.ini (key=value) ----
void Settings::load() {
    exportDir = defaultExportDir();
    std::ifstream f(toPath(joinPath(configDir(), "settings.ini")));
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "export_dir" && !v.empty()) exportDir = v;
        else if (k == "camera") cameraLabel = v;
        else if (k == "vcam_name" && !v.empty()) vcamName = v;
        else if (k == "vsync") vsync = v == "1";
        else if (k == "force_cpu") forceCpu = v == "1";
        else if (k == "record_fps") recordFps = std::atoi(v.c_str()) == 60 ? 60 : 30;
        else if (k == "clip_buffer") clipBuffer = v == "1";
    }
}

void Settings::save() const {
    std::ofstream f(toPath(joinPath(configDir(), "settings.ini")));
    f << "export_dir=" << exportDir << "\n"
      << "camera=" << cameraLabel << "\n"
      << "vcam_name=" << vcamName << "\n"
      << "vsync=" << (vsync ? 1 : 0) << "\n"
      << "force_cpu=" << (forceCpu ? 1 : 0) << "\n"
      << "record_fps=" << recordFps << "\n"
      << "clip_buffer=" << (clipBuffer ? 1 : 0) << "\n";
}

}  // namespace sm
