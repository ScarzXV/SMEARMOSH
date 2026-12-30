#include "platform.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <ctime>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "common.h"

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
static fs::path toPathEarly(const std::string& s);
static std::string narrow(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    s.resize(n - 1);
    return s;
}

// IFileOpenDialog for both files and folders (modern Explorer-style picker).
static std::vector<std::string> runDialog(bool folder, const std::string& start) {
    std::vector<std::string> result;
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog* dlg = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog, (void**)&dlg))) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | (folder ? DWORD(FOS_PICKFOLDERS) : DWORD(FOS_ALLOWMULTISELECT)));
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
            dlg->SetTitle(L"Import photos, videos, sounds or a project");
            COMDLG_FILTERSPEC types[] = {
                {L"Media and projects", L"*.mp4;*.mov;*.mkv;*.avi;*.webm;*.m4v;*.gif;*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.psd;*.mp3;*.wav;*.m4a;*.aac;*.flac;*.ogg;*.smosh"},
                {L"Videos", L"*.mp4;*.mov;*.mkv;*.avi;*.webm;*.m4v;*.gif"},
                {L"Photos", L"*.png;*.jpg;*.jpeg;*.bmp;*.tga;*.psd"},
                {L"Sounds", L"*.mp3;*.wav;*.m4a;*.aac;*.flac;*.ogg"},
                {L"All files", L"*.*"}};
            dlg->SetFileTypes(5, types);
        }
        if (SUCCEEDED(dlg->Show(nullptr))) {
            IShellItemArray* items = nullptr;
            if (SUCCEEDED(dlg->GetResults(&items)) && items) {
                DWORD n = 0;
                items->GetCount(&n);
                for (DWORD i = 0; i < n; ++i) {
                    IShellItem* item = nullptr;
                    if (FAILED(items->GetItemAt(i, &item))) continue;
                    PWSTR p = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                        result.push_back(narrow(p));
                        CoTaskMemFree(p);
                    }
                    item->Release();
                }
                items->Release();
            }
        }
        dlg->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}
std::vector<std::string> openMediaDialog() { return runDialog(false, ""); }
std::vector<std::string> openFontDialog() {
    wchar_t file[2048] = L"";
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.lpstrFilter = L"Fonts (ttf, otf)\0*.ttf;*.otf\0";
    o.lpstrFile = file;
    o.nMaxFile = 2048;
    o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    std::vector<std::string> r;
    if (GetOpenFileNameW(&o)) r.push_back(narrow(file));
    return r;
}
std::string pickFolderDialog(const std::string& start) { auto r = runDialog(true, start); return r.empty() ? "" : r[0]; }
std::string saveFileDialog(const std::string& name, const char* ext, const char* what) {
    wchar_t file[2048] = L"";
    wcsncpy(file, widen(name).c_str(), 2047);
    std::wstring e = widen(ext), f = widen(what);
    f += L'\0'; f += L"*." + e; f += L'\0'; f += L'\0';
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.lpstrFilter = f.c_str();
    o.lpstrFile = file;
    o.nMaxFile = 2048;
    o.lpstrDefExt = e.c_str();
    o.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
    return GetSaveFileNameW(&o) ? narrow(file) : std::string();
}
FILE* openFileUtf8(const std::string& path, const char* mode) { return _wfopen(widen(path).c_str(), widen(mode).c_str()); }
bool runInstaller(const std::string& setupExe, std::string& err) {
    const std::wstring f = widen(setupExe);
    SHELLEXECUTEINFOW x{};
    x.cbSize = sizeof x;
    x.fMask = SEE_MASK_NOASYNC;
    x.lpVerb = L"runas";
    x.lpFile = f.c_str();
    x.lpParameters = L"/S /UPDATE";
    x.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&x)) return true;
    err = GetLastError() == ERROR_CANCELLED ? "Update cancelled: Windows needs your OK to install it." : "Could not start the installer.";
    return false;
}
void revealFolder(const std::string& path) {
    ShellExecuteW(nullptr, L"open", widen(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
std::string exeDirPath() {
    wchar_t p[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::wstring s(p, n);
    size_t k = s.find_last_of(L"\\/");
    return narrow((k == std::wstring::npos ? std::wstring(L".") : s.substr(0, k)).c_str());
}
void openUrl(const std::string& url) {
    ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

static volatile const char* g_stage = "startup";
static wchar_t g_crashPath[MAX_PATH] = {0};
void setStage(const char* stage) { g_stage = stage; }

static void crashWrite(HANDLE f, const char* s) { DWORD w; WriteFile(f, s, DWORD(strlen(s)), &w, nullptr); }
static void crashAddr(HANDLE f, DWORD64 addr) {
    char line[MAX_PATH + 64];
    HMODULE mod = nullptr;
    wchar_t wpath[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(uintptr_t)addr, &mod) && mod)
        GetModuleFileNameW(mod, wpath, MAX_PATH);
    const wchar_t* base = wcsrchr(wpath, L'\\');
    base = base ? base + 1 : wpath;
    char nb[MAX_PATH];
    WideCharToMultiByte(CP_UTF8, 0, base, -1, nb, MAX_PATH, nullptr, nullptr);
    std::snprintf(line, sizeof line, "  %s+0x%llx\r\n", nb, (unsigned long long)(addr - (DWORD64)(uintptr_t)mod));
    crashWrite(f, line);
}
static LONG WINAPI onCrash(EXCEPTION_POINTERS* ep) {
    HANDLE f = CreateFileW(g_crashPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        char head[512];
        std::snprintf(head, sizeof head, "SMEARMOSH crash report\r\nversion: %s\r\nstage: %s\r\nexception: 0x%08lx at\r\n",
                      kAppVersion, (const char*)g_stage, (unsigned long)ep->ExceptionRecord->ExceptionCode);
        crashWrite(f, head);
#if defined(_M_X64) || defined(__x86_64__)
        CONTEXT ctx = *ep->ContextRecord;
        crashWrite(f, "stack:\r\n");
        for (int i = 0; i < 24 && ctx.Rip; ++i) {
            crashAddr(f, ctx.Rip);
            DWORD64 imageBase = 0;
            PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &imageBase, nullptr);
            if (!fn) {   // leaf function: return address is at the stack pointer
                if (!ctx.Rsp || IsBadReadPtr((void*)(uintptr_t)ctx.Rsp, 8)) break;
                ctx.Rip = *(DWORD64*)(uintptr_t)ctx.Rsp;
                ctx.Rsp += 8;
            } else {
                void* hd = nullptr;
                DWORD64 est = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, fn, &ctx, &hd, &est, nullptr);
            }
        }
#else
        crashAddr(f, (DWORD64)(uintptr_t)ep->ExceptionRecord->ExceptionAddress);
#endif
        CloseHandle(f);
    }
    std::wstring msg = std::wstring(L"SMEARMOSH crashed and has to close.\n\nA crash report was saved to:\n") + g_crashPath +
                       L"\n\nPlease send it to ScarzXV so it can be fixed.";
    MessageBoxW(nullptr, msg.c_str(), L"SMEARMOSH", MB_OK | MB_ICONERROR);
    return EXCEPTION_EXECUTE_HANDLER;
}
void installCrashHandler() {
    std::wstring p = widen(joinPath(configDir(), "crash.log"));
    wcsncpy(g_crashPath, p.c_str(), MAX_PATH - 1);
    SetUnhandledExceptionFilter(onCrash);
}
std::string takePreviousCrashNote() {
    std::string p = joinPath(configDir(), "crash.log");
    std::error_code ec;
    if (!fs::exists(toPathEarly(p), ec)) return {};
    std::string old = p + ".seen";
    fs::rename(toPathEarly(p), toPathEarly(old), ec);
    return "SMEARMOSH crashed last time. Report: " + old;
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
static fs::path toPathEarly(const std::string& s) { return toPath(s); }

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
std::vector<std::string> openFontDialog() {
    std::string r = runCapture("zenity --file-selection --title='Add a font' 2>/dev/null");
    return r.empty() ? std::vector<std::string>() : std::vector<std::string>{r};
}
std::vector<std::string> openMediaDialog() {
#if defined(__APPLE__)
    std::string r = runCapture("osascript -e 'POSIX path of (choose file with prompt \"Import\")' 2>/dev/null");
#else
    std::string r = runCapture("zenity --file-selection --multiple --separator='|' --title='Import photos, videos, sounds or a project' 2>/dev/null");
    if (r.empty()) r = runCapture("kdialog --getopenfilename . 2>/dev/null");
#endif
    std::vector<std::string> out;
    std::istringstream f(r);
    for (std::string l; std::getline(f, l, '|');) if (!l.empty()) out.push_back(l);
    return out;
}
std::string saveFileDialog(const std::string& name, const char* ext, const char*) {
    std::string r = runCapture("zenity --file-selection --save --confirm-overwrite --filename=" + shellQuote(name) + " 2>/dev/null");
    const std::string e = std::string(".") + ext;
    if (!r.empty() && (r.size() < e.size() || r.compare(r.size() - e.size(), e.size(), e))) r += e;
    return r;
}
FILE* openFileUtf8(const std::string& path, const char* mode) { return std::fopen(path.c_str(), mode); }
bool runInstaller(const std::string&, std::string& err) { err = "Automatic install is Windows only. Download it from the website."; return false; }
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
void openUrl(const std::string& url) { revealFolder(url); }
std::string exeDirPath() {
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? std::string(".") : p.parent_path().string();
}
void setStage(const char*) {}
void installCrashHandler() {}
std::string takePreviousCrashNote() { return {}; }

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

bool readTextFile(const std::string& path, std::string& out) {
    std::ifstream f(toPath(path), std::ios::binary);
    if (!f) return false;
    std::ostringstream o;
    o << f.rdbuf();
    out = o.str();
    return true;
}
bool writeTextFile(const std::string& path, const std::string& text) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(toPath(tmp), std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << text;
        f.flush();
        if (!f) return false;
    }
    std::error_code ec;
    fs::rename(toPath(tmp), toPath(path), ec);
    return !ec;
}
bool fileExists(const std::string& path) { std::error_code ec; return fs::is_regular_file(toPath(path), ec); }
bool renameFile(const std::string& a, const std::string& b) { std::error_code ec; fs::rename(toPath(a), toPath(b), ec); return !ec; }
bool copyFileTo(const std::string& a, const std::string& b) { std::error_code ec; fs::copy_file(toPath(a), toPath(b), fs::copy_options::overwrite_existing, ec); return !ec; }
void removeFile(const std::string& path) { std::error_code ec; fs::remove(toPath(path), ec); }
std::vector<std::string> listFiles(const std::string& dir, const char* ext) {
    std::vector<std::string> out;
    std::error_code ec;
    for (fs::directory_iterator it(toPath(dir), ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension().u8string() == std::string(".") + ext) out.push_back(it->path().stem().u8string());
    std::sort(out.begin(), out.end());
    return out;
}
std::string httpUserAgent() { return std::string(kAppName) + "/" + kAppVersion; }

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
        else if (k == "show_timeline") showTimeline = v == "1";
        else if (k == "timeline_h") timelineH = std::clamp(float(std::atof(v.c_str())), 150.0f, 900.0f);
        else if (k == "snap") snap = v == "1";
        else if (k == "magnet") magnet = v == "1";
        else if (k == "link") link = v == "1";
        else if (k == "skim") skim = v == "1";
        else if (k == "check_updates") checkUpdates = v == "1";
        else if (k == "volume") volume = std::clamp(float(std::atof(v.c_str())), 0.0f, 1.0f);
        else if (k == "theme") theme = v;
        else if (k == "theme_own") themeOwn = v;
        else if (k == "left_open") leftOpen = v == "1";
        else if (k == "export_quality") exportQuality = std::clamp(std::atoi(v.c_str()), 0, 2);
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
      << "clip_buffer=" << (clipBuffer ? 1 : 0) << "\n"
      << "show_timeline=" << (showTimeline ? 1 : 0) << "\n"
      << "timeline_h=" << timelineH << "\n"
      << "snap=" << snap << "\nmagnet=" << magnet << "\nlink=" << link << "\nskim=" << skim << "\n"
      << "check_updates=" << checkUpdates << "\nvolume=" << volume << "\nexport_quality=" << exportQuality << "\n"
      << "theme=" << theme << "\ntheme_own=" << themeOwn << "\nleft_open=" << leftOpen << "\n";
}

}  // namespace sm
