// Windows virtual camera: registers a Media Foundation virtual camera (Windows 11) backed by
// smearmosh_vcam.dll and streams frames to it through a memory-mapped file.
#if defined(_WIN32)
#include "vcam.h"
#include "vcam_shared.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace sm {

// IMFVirtualCamera (mfvirtualcamera.h, Windows SDK 22000+), declared here in vtable order.
struct SmVirtualCamera : public IMFAttributes {
    virtual HRESULT STDMETHODCALLTYPE AddDeviceSourceInfo(LPCWSTR info) = 0;
    virtual HRESULT STDMETHODCALLTYPE AddProperty(const void* key, ULONG type, const BYTE* data, ULONG cb) = 0;
    virtual HRESULT STDMETHODCALLTYPE AddRegistryEntry(LPCWSTR name, LPCWSTR subkey, DWORD type, const BYTE* data, ULONG cb) = 0;
    virtual HRESULT STDMETHODCALLTYPE Start(IMFAsyncCallback* cb) = 0;
    virtual HRESULT STDMETHODCALLTYPE Stop() = 0;
    virtual HRESULT STDMETHODCALLTYPE Remove() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMediaSource(IMFMediaSource** src) = 0;
    virtual HRESULT STDMETHODCALLTYPE SendCameraProperty(REFGUID set, ULONG id, ULONG flags, void* payload, ULONG payloadLen,
                                                         void* data, ULONG dataLen, ULONG* written) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateSyncEvent(REFGUID set, ULONG id, ULONG flags, HANDLE ev, IUnknown** obj) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateSyncSemaphore(REFGUID set, ULONG id, ULONG flags, HANDLE sem, LONG adj, IUnknown** obj) = 0;
    virtual HRESULT STDMETHODCALLTYPE Shutdown() = 0;
};
// MFCreateVirtualCamera(type=SoftwareCameraSource, lifetime, access, name, sourceId, categories, count, out)
typedef HRESULT(WINAPI* PFN_MFCreateVirtualCamera)(int, int, int, LPCWSTR, LPCWSTR, const GUID*, ULONG, SmVirtualCamera**);

static std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    w.resize(n - 1);
    return w;
}
static std::string hrText(HRESULT hr) {
    char b[32];
    std::snprintf(b, sizeof b, "0x%08lX", (unsigned long)hr);
    return b;
}
static std::wstring exeDir() {
    wchar_t p[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::wstring s(p, n);
    size_t k = s.find_last_of(L"\\/");
    return k == std::wstring::npos ? L"." : s.substr(0, k);
}
static std::wstring installedDll() { return std::wstring(SM_VCAM_DIR) + L"\\" + SM_VCAM_DLL_NAME; }

static DWORD windowsBuild() {
    typedef LONG(WINAPI * RtlGetVersionFn)(OSVERSIONINFOW*);
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    RtlGetVersionFn fn = nt ? (RtlGetVersionFn)(void*)GetProcAddress(nt, "RtlGetVersion") : nullptr;
    OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof v;
    if (fn && fn(&v) == 0) return v.dwBuildNumber;
    return 0;
}
// Media Foundation is loaded on demand so SMEARMOSH still starts on Windows "N" editions.
typedef HRESULT(WINAPI* PFN_MFStartup)(ULONG, DWORD);
typedef HRESULT(WINAPI* PFN_MFShutdown)();
static HMODULE mfplat() { static HMODULE m = LoadLibraryW(L"mfplat.dll"); return m; }
static HRESULT mfStartup() {
    PFN_MFStartup f = mfplat() ? (PFN_MFStartup)(void*)GetProcAddress(mfplat(), "MFStartup") : nullptr;
    return f ? f(MF_VERSION, MFSTARTUP_LITE) : E_NOTIMPL;
}
static void mfShutdown() {
    PFN_MFShutdown f = mfplat() ? (PFN_MFShutdown)(void*)GetProcAddress(mfplat(), "MFShutdown") : nullptr;
    if (f) f();
}

static PFN_MFCreateVirtualCamera loadCreateFn() {
    HMODULE m = LoadLibraryW(L"mfsensorgroup.dll");
    return m ? (PFN_MFCreateVirtualCamera)(void*)GetProcAddress(m, "MFCreateVirtualCamera") : nullptr;
}

VcamSetup vcamSetupState(std::string* detail) {
    if (windowsBuild() < 22000 || !loadCreateFn()) {
        if (detail) *detail = "Needs Windows 11 (Windows 10 has no built-in virtual camera API).";
        return VcamSetup::Unsupported;
    }
    HKEY k = nullptr;
    std::wstring key = std::wstring(L"Software\\Classes\\CLSID\\") + SM_VCAM_CLSID_STR + L"\\InprocServer32";
    bool reg = RegOpenKeyExW(HKEY_LOCAL_MACHINE, key.c_str(), 0, KEY_READ, &k) == ERROR_SUCCESS;
    wchar_t path[MAX_PATH] = {0};
    if (reg) {
        DWORD cb = sizeof path;
        if (RegQueryValueExW(k, nullptr, nullptr, nullptr, (BYTE*)path, &cb) != ERROR_SUCCESS) path[0] = 0;
        RegCloseKey(k);
    }
    if (reg && path[0] && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
        if (detail) *detail = "Installed";
        return VcamSetup::Installed;
    }
    if (detail) *detail = "One-time install needed (asks for admin).";
    return VcamSetup::NotInstalled;
}

static bool runElevated(const wchar_t* args, std::string& err) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = exe;
    sei.lpParameters = args;
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei)) {
        err = GetLastError() == ERROR_CANCELLED ? "Install cancelled (admin permission is needed once)."
                                                : "Could not start the installer";
        return false;
    }
    WaitForSingleObject(sei.hProcess, 60000);
    DWORD code = 1;
    GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    switch (code) {
        case 0: return true;
        case 2: err = "smearmosh_vcam.dll is missing next to smearmosh.exe. Rebuild with build_msys2.sh."; return false;
        case 3: err = "Could not copy the camera files to ProgramData."; return false;
        case 4: err = "Could not register the camera (DllRegisterServer failed)."; return false;
        default: err = "Installer failed (code " + std::to_string(code) + ")"; return false;
    }
}
bool vcamInstall(std::string& err) { return runElevated(L"--install-vcam", err); }
bool vcamUninstall(std::string& err) { return runElevated(L"--uninstall-vcam", err); }

static void runHidden(const std::wstring& cmd) {
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    std::wstring c = cmd;
    if (CreateProcessW(nullptr, &c[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 30000);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}
static HRESULT callDllExport(const std::wstring& dll, const char* fn) {
    HMODULE m = LoadLibraryW(dll.c_str());
    if (!m) return HRESULT_FROM_WIN32(GetLastError());
    typedef HRESULT(WINAPI * Fn)();
    Fn f = (Fn)(void*)GetProcAddress(m, fn);
    HRESULT hr = f ? f() : E_NOINTERFACE;
    FreeLibrary(m);
    return hr;
}

// Runs elevated. Copies the DLL somewhere the Frame Server services can read, opens the folder to
// everyone (the frame file is shared across accounts), and registers the COM class in HKLM.
int vcamHandleCommandLine(int argc, char** argv) {
    if (argc < 2) return -1;
    std::string a = argv[1];
    if (a == "--uninstall-vcam") {
        HRESULT hr = callDllExport(installedDll(), "DllUnregisterServer");
        return SUCCEEDED(hr) ? 0 : 4;
    }
    if (a != "--install-vcam") return -1;
    std::wstring src = exeDir() + L"\\" + SM_VCAM_DLL_NAME;
    if (GetFileAttributesW(src.c_str()) == INVALID_FILE_ATTRIBUTES) return 2;
    CreateDirectoryW(SM_VCAM_DIR, nullptr);
    runHidden(std::wstring(L"icacls.exe \"") + SM_VCAM_DIR + L"\" /grant *S-1-1-0:(OI)(CI)M /T /Q");
    std::wstring dst = installedDll();
    if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) {
        // in use by the Frame Server: move it aside and copy the new one in
        std::wstring old = dst + L".old" + std::to_wstring(GetTickCount64());
        if (!MoveFileExW(dst.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) return 3;
        MoveFileExW(old.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) return 3;
    }
    HRESULT hr = callDllExport(dst, "DllRegisterServer");
    return SUCCEEDED(hr) ? 0 : 4;
}

// ---------------------------------------------------------------------------------------------
class WinVirtualCam : public VirtualCam {
public:
    ~WinVirtualCam() override { stop(); }

    bool start(int w, int h, int, const std::string& name, std::string& err) override {
        stop();
        std::string detail;
        VcamSetup st = vcamSetupState(&detail);
        if (st == VcamSetup::Unsupported) { err = detail; return false; }
        if (st == VcamSetup::NotInstalled) { err = "Click \"Install virtual camera\" first (one-time, asks for admin)."; return false; }
        if (!openShared()) { err = "Could not open " + std::string("C:\\ProgramData\\SMEARMOSH\\vcam_frame.bin") + ". Try reinstalling the camera."; return false; }
        w_ = w; h_ = h;
        // shared frame size: fit inside 1920x1080
        float s = 1.0f;
        if (uint32_t(w) > smvc::kMaxW) s = float(smvc::kMaxW) / w;
        if (uint32_t(h) * s > smvc::kMaxH) s = float(smvc::kMaxH) / h;
        sw_ = std::max(2, int(w * s)) & ~1;
        sh_ = std::max(2, int(h * s)) & ~1;
        xmap_.resize(sw_);
        for (int x = 0; x < sw_; ++x) xmap_[x] = std::min(w - 1, int((x + 0.5f) * w / sw_));

        com_ = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        mf_ = SUCCEEDED(mfStartup());
        PFN_MFCreateVirtualCamera create = loadCreateFn();
        if (!create) { err = "Needs Windows 11"; stop(); return false; }
        std::wstring wname = widen(name.empty() ? std::string("SMEARMOSH") : name);
        HRESULT hr = create(0 /*SoftwareCameraSource*/, 0 /*Session*/, 0 /*CurrentUser*/, wname.c_str(),
                            SM_VCAM_CLSID_STR, nullptr, 0, &cam_);
        if (FAILED(hr) || !cam_) { err = "Windows refused to create the camera (" + hrText(hr) + ")"; stop(); return false; }
        hr = cam_->Start(nullptr);
        if (FAILED(hr)) {
            err = hr == E_ACCESSDENIED ? "Access denied starting the camera. Reinstall it from this panel."
                                       : "Could not start the camera (" + hrText(hr) + ")";
            stop();
            return false;
        }
        name_ = name;
        running_ = true;
        return true;
    }

    void send(const uint8_t* rgba) override {
        if (!running_ || !view_) return;
        smvc::Header* hd = (smvc::Header*)view_;
        uint8_t* px = (uint8_t*)view_ + smvc::kHeaderBytes;
        InterlockedIncrement64((volatile LONG64*)&hd->seq);   // odd: writing
        MemoryBarrier();
        hd->width = sw_;
        hd->height = sh_;
        for (int y = 0; y < sh_; ++y) {
            const uint8_t* srow = rgba + size_t(std::min(h_ - 1, int((y + 0.5f) * h_ / sh_))) * w_ * 4;
            uint8_t* d = px + size_t(y) * sw_ * 4;
            for (int x = 0; x < sw_; ++x, d += 4) {
                const uint8_t* s = srow + size_t(xmap_[x]) * 4;
                d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255;   // RGBA -> BGRA
            }
        }
        hd->frameIndex++;
        hd->writeTickMs = GetTickCount64();
        MemoryBarrier();
        InterlockedIncrement64((volatile LONG64*)&hd->seq);   // even: done
    }

    void stop() override {
        if (cam_) {
            cam_->Remove();   // not Shutdown(): VCamSample notes it double-shuts the source
            cam_->Release();
            cam_ = nullptr;
        }
        if (view_) { ((smvc::Header*)view_)->writeTickMs = 0; UnmapViewOfFile(view_); view_ = nullptr; }
        if (map_) { CloseHandle(map_); map_ = nullptr; }
        if (file_ != INVALID_HANDLE_VALUE) { CloseHandle(file_); file_ = INVALID_HANDLE_VALUE; }
        if (mf_) { mfShutdown(); mf_ = false; }
        if (com_) { CoUninitialize(); com_ = false; }
        running_ = false;
    }
    bool running() const override { return running_; }
    std::string deviceName() const override { return "\"" + name_ + "\" (Windows camera)"; }

private:
    bool openShared() {
        CreateDirectoryW(SM_VCAM_DIR, nullptr);
        file_ = CreateFileW(SM_VCAM_FRAME_FILE, GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER sz;
        if (!GetFileSizeEx(file_, &sz) || uint64_t(sz.QuadPart) < smvc::kFileBytes) {
            LARGE_INTEGER want;
            want.QuadPart = LONGLONG(smvc::kFileBytes);
            if (!SetFilePointerEx(file_, want, nullptr, FILE_BEGIN) || !SetEndOfFile(file_)) return false;
        }
        map_ = CreateFileMappingW(file_, nullptr, PAGE_READWRITE, 0, 0, nullptr);
        if (!map_) return false;
        view_ = MapViewOfFile(map_, FILE_MAP_ALL_ACCESS, 0, 0, 0);
        if (!view_) return false;
        smvc::Header* hd = (smvc::Header*)view_;
        if (hd->seq & 1) hd->seq++;
        hd->magic = smvc::kMagic;
        hd->version = smvc::kVersion;
        return true;
    }
    SmVirtualCamera* cam_ = nullptr;
    HANDLE file_ = INVALID_HANDLE_VALUE, map_ = nullptr;
    void* view_ = nullptr;
    bool com_ = false, mf_ = false, running_ = false;
    int w_ = 0, h_ = 0, sw_ = 0, sh_ = 0;
    std::vector<int> xmap_;
    std::string name_;
};

std::unique_ptr<VirtualCam> createVirtualCam() { return std::make_unique<WinVirtualCam>(); }

}  // namespace sm
#endif
