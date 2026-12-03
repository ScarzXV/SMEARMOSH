// smearmosh_vcam.dll - Media Foundation virtual camera source for SMEARMOSH (Windows 11+).
//
// The Windows Frame Server loads this COM object (CLSID SM_VCAM_CLSID_STR) when an app opens the
// "SMEARMOSH" camera that the SMEARMOSH app registers with MFCreateVirtualCamera. Frames are read
// from a memory-mapped file the app writes (see src/vcam_shared.h) and served as RGB32 or NV12.
//
// Structure follows Simon Mourier's VCamSample (MIT), rewritten in plain COM for MinGW.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <new>
#include <string>
#include <vector>

#include "../src/vcam_shared.h"

// ---------------------------------------------------------------------------------------------
// GUIDs and interfaces newer than the MinGW headers.
static const GUID kCLSID_VCam = {0x64d0d506, 0x992e, 0x411a, {0x9c, 0x48, 0x6d, 0x6f, 0xf3, 0xe5, 0xe1, 0x19}};
static const GUID kPINNAME_VIDEO_CAPTURE = {0xfb6c4281, 0x0353, 0x11d1, {0x90, 0x5f, 0x00, 0x00, 0xc0, 0xcc, 0x16, 0xba}};
static const GUID kMF_DEVICESTREAM_STREAM_ID = {0x11bd5120, 0xd124, 0x446b, {0x88, 0xe6, 0x17, 0x06, 0x02, 0x57, 0xff, 0xf9}};
static const GUID kMF_DEVICESTREAM_STREAM_CATEGORY = {0x2939e7b8, 0xa62e, 0x4579, {0xb6, 0x74, 0xd4, 0x07, 0x3d, 0xfa, 0xbb, 0xba}};
static const GUID kMF_DEVICESTREAM_FRAMESERVER_SHARED = {0x1cb378e9, 0xb279, 0x41d4, {0xaf, 0x97, 0x34, 0xa2, 0x43, 0xe6, 0x83, 0x20}};
static const GUID kMF_DEVICESTREAM_ATTRIBUTE_FRAMESOURCE_TYPES = {0x17145fd1, 0x1b2b, 0x423c, {0x80, 0x01, 0x2b, 0x68, 0x33, 0xed, 0x35, 0x88}};
static const GUID kIID_IMFMediaStream2 = {0xc5bc37d6, 0x75c7, 0x46a1, {0xa1, 0x32, 0x81, 0xb5, 0xf7, 0x23, 0xc2, 0x0f}};
static const GUID kIID_IMFSampleAllocatorControl = {0xda62b958, 0x3a38, 0x4a97, {0xbd, 0x27, 0x14, 0x9c, 0x64, 0x0c, 0x07, 0x71}};
static const GUID kIID_IKsControl = {0x28f54685, 0x06fd, 0x11d2, {0xb2, 0x7a, 0x00, 0xa0, 0xc9, 0x22, 0x31, 0x96}};
static const GUID kIID_IMFVideoSampleAllocatorEx = {0x545b3a48, 0x3283, 0x4f62, {0x86, 0x6f, 0xa6, 0x2d, 0x8f, 0x59, 0x8f, 0x9f}};

enum SmStreamState { SM_STREAM_STOPPED = 0, SM_STREAM_PAUSED = 1, SM_STREAM_RUNNING = 2 };

struct SmMediaStream2 : public IMFMediaStream {
    virtual HRESULT STDMETHODCALLTYPE SetStreamState(int value) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetStreamState(int* value) = 0;
};
struct SmSampleAllocatorControl : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE SetDefaultAllocator(DWORD outputStreamId, IUnknown* allocator) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetAllocatorUsage(DWORD outputStreamId, DWORD* inputStreamId, int* usage) = 0;
};
struct SmKsControl : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE KsProperty(void* prop, ULONG len, void* data, ULONG dataLen, ULONG* ret) = 0;
    virtual HRESULT STDMETHODCALLTYPE KsMethod(void* m, ULONG len, void* data, ULONG dataLen, ULONG* ret) = 0;
    virtual HRESULT STDMETHODCALLTYPE KsEvent(void* e, ULONG len, void* data, ULONG dataLen, ULONG* ret) = 0;
};

static HMODULE g_module = nullptr;
static volatile LONG g_objects = 0, g_locks = 0;

template <class T> static void safeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

struct Lock {
    CRITICAL_SECTION& cs;
    explicit Lock(CRITICAL_SECTION& c) : cs(c) { EnterCriticalSection(&cs); }
    ~Lock() { LeaveCriticalSection(&cs); }
};

// Forwards every IMFAttributes method to an inner attribute store `attrs_`.
#define SM_FORWARD_ATTRIBUTES                                                                                         \
    STDMETHODIMP GetItem(REFGUID k, PROPVARIANT* v) override { return attrs_->GetItem(k, v); }                      \
    STDMETHODIMP GetItemType(REFGUID k, MF_ATTRIBUTE_TYPE* t) override { return attrs_->GetItemType(k, t); }        \
    STDMETHODIMP CompareItem(REFGUID k, REFPROPVARIANT v, BOOL* r) override { return attrs_->CompareItem(k, v, r); } \
    STDMETHODIMP Compare(IMFAttributes* o, MF_ATTRIBUTES_MATCH_TYPE m, BOOL* r) override { return attrs_->Compare(o, m, r); } \
    STDMETHODIMP GetUINT32(REFGUID k, UINT32* v) override { return attrs_->GetUINT32(k, v); }                       \
    STDMETHODIMP GetUINT64(REFGUID k, UINT64* v) override { return attrs_->GetUINT64(k, v); }                       \
    STDMETHODIMP GetDouble(REFGUID k, double* v) override { return attrs_->GetDouble(k, v); }                       \
    STDMETHODIMP GetGUID(REFGUID k, GUID* v) override { return attrs_->GetGUID(k, v); }                             \
    STDMETHODIMP GetStringLength(REFGUID k, UINT32* l) override { return attrs_->GetStringLength(k, l); }           \
    STDMETHODIMP GetString(REFGUID k, LPWSTR s, UINT32 n, UINT32* l) override { return attrs_->GetString(k, s, n, l); } \
    STDMETHODIMP GetAllocatedString(REFGUID k, LPWSTR* s, UINT32* l) override { return attrs_->GetAllocatedString(k, s, l); } \
    STDMETHODIMP GetBlobSize(REFGUID k, UINT32* n) override { return attrs_->GetBlobSize(k, n); }                   \
    STDMETHODIMP GetBlob(REFGUID k, UINT8* b, UINT32 n, UINT32* r) override { return attrs_->GetBlob(k, b, n, r); } \
    STDMETHODIMP GetAllocatedBlob(REFGUID k, UINT8** b, UINT32* n) override { return attrs_->GetAllocatedBlob(k, b, n); } \
    STDMETHODIMP GetUnknown(REFGUID k, REFIID i, LPVOID* p) override { return attrs_->GetUnknown(k, i, p); }        \
    STDMETHODIMP SetItem(REFGUID k, REFPROPVARIANT v) override { return attrs_->SetItem(k, v); }                    \
    STDMETHODIMP DeleteItem(REFGUID k) override { return attrs_->DeleteItem(k); }                                   \
    STDMETHODIMP DeleteAllItems() override { return attrs_->DeleteAllItems(); }                                     \
    STDMETHODIMP SetUINT32(REFGUID k, UINT32 v) override { return attrs_->SetUINT32(k, v); }                        \
    STDMETHODIMP SetUINT64(REFGUID k, UINT64 v) override { return attrs_->SetUINT64(k, v); }                        \
    STDMETHODIMP SetDouble(REFGUID k, double v) override { return attrs_->SetDouble(k, v); }                        \
    STDMETHODIMP SetGUID(REFGUID k, REFGUID v) override { return attrs_->SetGUID(k, v); }                           \
    STDMETHODIMP SetString(REFGUID k, LPCWSTR v) override { return attrs_->SetString(k, v); }                       \
    STDMETHODIMP SetBlob(REFGUID k, const UINT8* b, UINT32 n) override { return attrs_->SetBlob(k, b, n); }         \
    STDMETHODIMP SetUnknown(REFGUID k, IUnknown* u) override { return attrs_->SetUnknown(k, u); }                   \
    STDMETHODIMP LockStore() override { return attrs_->LockStore(); }                                               \
    STDMETHODIMP UnlockStore() override { return attrs_->UnlockStore(); }                                           \
    STDMETHODIMP GetCount(UINT32* n) override { return attrs_->GetCount(n); }                                       \
    STDMETHODIMP GetItemByIndex(UINT32 i, GUID* k, PROPVARIANT* v) override { return attrs_->GetItemByIndex(i, k, v); } \
    STDMETHODIMP CopyAllItems(IMFAttributes* d) override { return attrs_->CopyAllItems(d); }

#define SM_REFCOUNT                                                                         \
    STDMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref_); }          \
    STDMETHODIMP_(ULONG) Release() override {                                               \
        LONG r = InterlockedDecrement(&ref_);                                               \
        if (r == 0) delete this;                                                            \
        return r;                                                                           \
    }

static HRESULT setSize(IMFAttributes* a, REFGUID k, UINT32 hi, UINT32 lo) { return a->SetUINT64(k, (UINT64(hi) << 32) | lo); }

// ---------------------------------------------------------------------------------------------
// Reads frames from the shared file and converts them to the camera format.
class FrameReader {
public:
    ~FrameReader() { close(); }
    void close() {
        if (view_) UnmapViewOfFile(view_);
        if (map_) CloseHandle(map_);
        if (file_ != INVALID_HANDLE_VALUE) CloseHandle(file_);
        view_ = nullptr; map_ = nullptr; file_ = INVALID_HANDLE_VALUE;
    }
    // Copies the newest frame into `local_` (keeps the last good one). Returns true if live.
    bool update() {
        ULONGLONG now = GetTickCount64();
        if (!view_ && now - lastOpenTry_ > 1000) { lastOpenTry_ = now; open(); }
        if (!view_) return false;
        const smvc::Header* h = (const smvc::Header*)view_;
        if (h->magic != smvc::kMagic || h->version != smvc::kVersion) return false;
        if (now - h->writeTickMs > 2000) return false;   // app closed / camera off
        int64_t s1 = h->seq;
        MemoryBarrier();
        if (s1 & 1) return w_ > 0;   // mid-write: keep last frame
        uint32_t w = h->width, hh = h->height;
        if (w == 0 || hh == 0 || w > smvc::kMaxW || hh > smvc::kMaxH) return false;
        if (h->frameIndex == lastIndex_ && w_ > 0) return true;
        tmp_.resize(size_t(w) * hh * 4);
        memcpy(tmp_.data(), (const uint8_t*)view_ + smvc::kHeaderBytes, tmp_.size());
        MemoryBarrier();
        if (h->seq != s1) return w_ > 0;   // torn read: keep last frame
        local_.swap(tmp_);
        w_ = w; h_ = hh;
        lastIndex_ = h->frameIndex;
        return true;
    }
    // Fills an RGB32 (BGRX) or NV12 image of size W x H. `live` false -> "no signal" card.
    void fill(bool nv12, uint8_t* dst, LONG pitch, uint32_t W, uint32_t H, bool live) {
        // scaled, letterboxed BGRA picture
        frame_.assign(size_t(W) * H * 4, 0);
        if (live && w_ > 0) {
            float s = float(W) / w_ < float(H) / h_ ? float(W) / w_ : float(H) / h_;
            uint32_t dw = uint32_t(w_ * s + 0.5f), dh = uint32_t(h_ * s + 0.5f);
            if (dw > W) dw = W;
            if (dh > H) dh = H;
            uint32_t ox = (W - dw) / 2, oy = (H - dh) / 2;
            xmap_.resize(dw);
            for (uint32_t x = 0; x < dw; ++x) { uint32_t sx = uint32_t((x + 0.5f) / s); xmap_[x] = sx < w_ ? sx : w_ - 1; }
            for (uint32_t y = 0; y < dh; ++y) {
                uint32_t sy = uint32_t((y + 0.5f) / s);
                if (sy >= h_) sy = h_ - 1;
                const uint32_t* srow = (const uint32_t*)&local_[size_t(sy) * w_ * 4];
                uint32_t* drow = (uint32_t*)&frame_[(size_t(oy + y) * W + ox) * 4];
                for (uint32_t x = 0; x < dw; ++x) drow[x] = srow[xmap_[x]];
            }
        } else {
            // "no signal": dark purple with a slowly breathing magenta bar
            float t = float(GetTickCount64() % 3000) / 3000.0f;
            uint8_t a = uint8_t(90 + 80 * (t < 0.5f ? t * 2 : (1 - t) * 2));
            for (uint32_t y = 0; y < H; ++y)
                for (uint32_t x = 0; x < W; ++x) {
                    uint8_t* p = &frame_[(size_t(y) * W + x) * 4];
                    bool bar = y > H * 47 / 100 && y < H * 53 / 100 && x > W * 30 / 100 && x < W * 70 / 100;
                    p[0] = bar ? a : 18; p[1] = bar ? uint8_t(a / 3) : 8; p[2] = bar ? a : 14; p[3] = 255;
                }
        }
        if (!nv12) {
            for (uint32_t y = 0; y < H; ++y) memcpy(dst + LONG(y) * pitch, &frame_[size_t(y) * W * 4], size_t(W) * 4);
            return;
        }
        // BGRA -> NV12 (BT.601 limited range)
        uint8_t* uvBase = dst + LONG(H) * pitch;
        for (uint32_t y = 0; y < H; ++y) {
            const uint8_t* s = &frame_[size_t(y) * W * 4];
            uint8_t* yr = dst + LONG(y) * pitch;
            for (uint32_t x = 0; x < W; ++x, s += 4) yr[x] = uint8_t(((66 * s[2] + 129 * s[1] + 25 * s[0] + 128) >> 8) + 16);
        }
        for (uint32_t y = 0; y < H; y += 2) {
            uint8_t* uv = uvBase + LONG(y / 2) * pitch;
            const uint8_t* r0 = &frame_[size_t(y) * W * 4];
            const uint8_t* r1 = &frame_[size_t(y + 1 < H ? y + 1 : y) * W * 4];
            for (uint32_t x = 0; x < W; x += 2) {
                int b = (r0[x * 4] + r0[x * 4 + 4] + r1[x * 4] + r1[x * 4 + 4]) >> 2;
                int g = (r0[x * 4 + 1] + r0[x * 4 + 5] + r1[x * 4 + 1] + r1[x * 4 + 5]) >> 2;
                int r = (r0[x * 4 + 2] + r0[x * 4 + 6] + r1[x * 4 + 2] + r1[x * 4 + 6]) >> 2;
                uv[x] = uint8_t(((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
                uv[x + 1] = uint8_t(((112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
            }
        }
    }
private:
    void open() {
        file_ = CreateFileW(SM_VCAM_FRAME_FILE, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) return;
        LARGE_INTEGER sz;
        if (!GetFileSizeEx(file_, &sz) || uint64_t(sz.QuadPart) < smvc::kFileBytes) { close(); return; }
        map_ = CreateFileMappingW(file_, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!map_) { close(); return; }
        view_ = MapViewOfFile(map_, FILE_MAP_READ, 0, 0, 0);
        if (!view_) close();
    }
    HANDLE file_ = INVALID_HANDLE_VALUE, map_ = nullptr;
    void* view_ = nullptr;
    ULONGLONG lastOpenTry_ = 0;
    uint64_t lastIndex_ = ~0ull;
    uint32_t w_ = 0, h_ = 0;
    std::vector<uint8_t> local_, tmp_, frame_;
    std::vector<uint32_t> xmap_;
};

// ---------------------------------------------------------------------------------------------
class MediaSource;

class MediaStream final : public SmMediaStream2, public IMFAttributes, public SmKsControl {
public:
    MediaStream() { InitializeCriticalSection(&cs_); InterlockedIncrement(&g_objects); }
    ~MediaStream() {
        safeRelease(attrs_); safeRelease(queue_); safeRelease(desc_); safeRelease(source_); safeRelease(allocator_);
        DeleteCriticalSection(&cs_);
        InterlockedDecrement(&g_objects);
    }
    HRESULT init(IMFMediaSource* source, DWORD id) {
        source_ = source; source_->AddRef();
        HRESULT hr = MFCreateAttributes(&attrs_, 8);
        if (FAILED(hr)) return hr;
        attrs_->SetGUID(kMF_DEVICESTREAM_STREAM_CATEGORY, kPINNAME_VIDEO_CAPTURE);
        attrs_->SetUINT32(kMF_DEVICESTREAM_STREAM_ID, id);
        attrs_->SetUINT32(kMF_DEVICESTREAM_FRAMESERVER_SHARED, 1);
        attrs_->SetUINT32(kMF_DEVICESTREAM_ATTRIBUTE_FRAMESOURCE_TYPES, 1);   // color
        if (FAILED(hr = MFCreateEventQueue(&queue_))) return hr;

        IMFMediaType* types[2] = {nullptr, nullptr};
        const GUID subs[2] = {MFVideoFormat_RGB32, MFVideoFormat_NV12};
        for (int i = 0; i < 2; ++i) {
            if (FAILED(hr = MFCreateMediaType(&types[i]))) return hr;
            IMFMediaType* t = types[i];
            t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            t->SetGUID(MF_MT_SUBTYPE, subs[i]);
            setSize(t, MF_MT_FRAME_SIZE, smvc::kOutW, smvc::kOutH);
            t->SetUINT32(MF_MT_DEFAULT_STRIDE, i == 0 ? smvc::kOutW * 4 : smvc::kOutW);
            t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
            t->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
            setSize(t, MF_MT_FRAME_RATE, smvc::kOutFps, 1);
            setSize(t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
            t->SetUINT32(MF_MT_AVG_BITRATE, smvc::kOutW * smvc::kOutH * (i == 0 ? 32 : 12) * smvc::kOutFps);
        }
        hr = MFCreateStreamDescriptor(id, 2, types, &desc_);
        if (SUCCEEDED(hr)) {
            IMFMediaTypeHandler* h = nullptr;
            if (SUCCEEDED(desc_->GetMediaTypeHandler(&h))) { h->SetCurrentMediaType(types[0]); h->Release(); }
        }
        safeRelease(types[0]); safeRelease(types[1]);
        return hr;
    }
    HRESULT start(IMFMediaType* type) {
        Lock l(cs_);
        if (!queue_) return MF_E_SHUTDOWN;
        if (type) {
            GUID sub = GUID_NULL;
            type->GetGUID(MF_MT_SUBTYPE, &sub);
            nv12_ = IsEqualGUID(sub, MFVideoFormat_NV12) != 0;
            if (allocator_) allocator_->InitializeSampleAllocator(10, type);
        }
        state_ = SM_STREAM_RUNNING;
        return queue_->QueueEventParamVar(MEStreamStarted, GUID_NULL, S_OK, nullptr);
    }
    HRESULT stop() {
        Lock l(cs_);
        if (!queue_) return MF_E_SHUTDOWN;
        if (allocator_) allocator_->UninitializeSampleAllocator();
        state_ = SM_STREAM_STOPPED;
        return queue_->QueueEventParamVar(MEStreamStopped, GUID_NULL, S_OK, nullptr);
    }
    void shutdown() {
        Lock l(cs_);
        if (queue_) queue_->Shutdown();
        safeRelease(queue_); safeRelease(desc_); safeRelease(source_); safeRelease(allocator_);
        reader_.close();
    }
    HRESULT setAllocator(IUnknown* a) {
        Lock l(cs_);
        safeRelease(allocator_);
        return a ? a->QueryInterface(kIID_IMFVideoSampleAllocatorEx, (void**)&allocator_) : E_POINTER;
    }
    int state() const { return state_; }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID iid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, IID_IMFMediaEventGenerator) ||
            IsEqualIID(iid, IID_IMFMediaStream) || IsEqualIID(iid, kIID_IMFMediaStream2))
            *ppv = static_cast<SmMediaStream2*>(this);
        else if (IsEqualIID(iid, IID_IMFAttributes)) *ppv = static_cast<IMFAttributes*>(this);
        else if (IsEqualIID(iid, kIID_IKsControl)) *ppv = static_cast<SmKsControl*>(this);
        else { *ppv = nullptr; return E_NOINTERFACE; }
        AddRef();
        return S_OK;
    }
    SM_REFCOUNT
    SM_FORWARD_ATTRIBUTES

    // IMFMediaEventGenerator
    STDMETHODIMP GetEvent(DWORD f, IMFMediaEvent** e) override {
        IMFMediaEventQueue* q;
        { Lock l(cs_); if (!queue_) return MF_E_SHUTDOWN; q = queue_; q->AddRef(); }
        HRESULT hr = q->GetEvent(f, e);   // may block: not under the lock
        q->Release();
        return hr;
    }
    STDMETHODIMP BeginGetEvent(IMFAsyncCallback* cb, IUnknown* st) override { Lock l(cs_); return queue_ ? queue_->BeginGetEvent(cb, st) : MF_E_SHUTDOWN; }
    STDMETHODIMP EndGetEvent(IMFAsyncResult* r, IMFMediaEvent** e) override { Lock l(cs_); return queue_ ? queue_->EndGetEvent(r, e) : MF_E_SHUTDOWN; }
    STDMETHODIMP QueueEvent(MediaEventType t, REFGUID g, HRESULT s, const PROPVARIANT* v) override { Lock l(cs_); return queue_ ? queue_->QueueEventParamVar(t, g, s, v) : MF_E_SHUTDOWN; }

    // IMFMediaStream
    STDMETHODIMP GetMediaSource(IMFMediaSource** s) override {
        if (!s) return E_POINTER;
        Lock l(cs_);
        if (!source_) return MF_E_SHUTDOWN;
        *s = source_; source_->AddRef();
        return S_OK;
    }
    STDMETHODIMP GetStreamDescriptor(IMFStreamDescriptor** d) override {
        if (!d) return E_POINTER;
        Lock l(cs_);
        if (!desc_) return MF_E_SHUTDOWN;
        *d = desc_; desc_->AddRef();
        return S_OK;
    }
    STDMETHODIMP RequestSample(IUnknown* token) override {
        Lock l(cs_);
        if (!queue_) return MF_E_SHUTDOWN;
        const uint32_t W = smvc::kOutW, H = smvc::kOutH;
        const DWORD bytes = nv12_ ? W * H * 3 / 2 : W * H * 4;
        IMFSample* sample = nullptr;
        HRESULT hr = S_OK;
        if (allocator_) hr = allocator_->AllocateSample(&sample);
        if (!allocator_ || FAILED(hr)) {   // no frame-server allocator: make our own CPU sample
            IMFMediaBuffer* mb = nullptr;
            if (FAILED(hr = MFCreateSample(&sample))) return hr;
            if (FAILED(hr = MFCreateMemoryBuffer(bytes, &mb))) { sample->Release(); return hr; }
            sample->AddBuffer(mb);
            mb->Release();
        }
        IMFMediaBuffer* buf = nullptr;
        if (FAILED(hr = sample->GetBufferByIndex(0, &buf))) { sample->Release(); return hr; }
        const bool live = reader_.update();
        IMF2DBuffer* b2 = nullptr;
        BYTE* p = nullptr;
        LONG pitch = 0;
        if (SUCCEEDED(buf->QueryInterface(IID_IMF2DBuffer, (void**)&b2)) && SUCCEEDED(b2->Lock2D(&p, &pitch))) {
            reader_.fill(nv12_, p, pitch, W, H, live);
            b2->Unlock2D();
        } else if (SUCCEEDED(buf->Lock(&p, nullptr, nullptr))) {
            reader_.fill(nv12_, p, LONG(nv12_ ? W : W * 4), W, H, live);
            buf->Unlock();
            buf->SetCurrentLength(bytes);
        }
        safeRelease(b2);
        buf->Release();
        sample->SetSampleTime(MFGetSystemTime());
        sample->SetSampleDuration(10000000 / smvc::kOutFps);
        if (token) sample->SetUnknown(MFSampleExtension_Token, token);
        hr = queue_->QueueEventParamUnk(MEMediaSample, GUID_NULL, S_OK, sample);
        sample->Release();
        return hr;
    }

    // IMFMediaStream2
    STDMETHODIMP SetStreamState(int value) override {
        if (value == state_) return S_OK;
        switch (value) {
            case SM_STREAM_PAUSED:
                if (state_ != SM_STREAM_RUNNING) return MF_E_INVALID_STATE_TRANSITION;
                state_ = value;
                return S_OK;
            case SM_STREAM_RUNNING: return start(nullptr);
            case SM_STREAM_STOPPED: return stop();
            default: return MF_E_INVALID_STATE_TRANSITION;
        }
    }
    STDMETHODIMP GetStreamState(int* v) override { if (!v) return E_POINTER; *v = state_; return S_OK; }

    // IKsControl: no camera controls exposed
    STDMETHODIMP KsProperty(void*, ULONG, void*, ULONG, ULONG*) override { return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); }
    STDMETHODIMP KsMethod(void*, ULONG, void*, ULONG, ULONG*) override { return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); }
    STDMETHODIMP KsEvent(void*, ULONG, void*, ULONG, ULONG*) override { return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); }

private:
    volatile LONG ref_ = 1;
    CRITICAL_SECTION cs_;
    IMFAttributes* attrs_ = nullptr;
    IMFMediaEventQueue* queue_ = nullptr;
    IMFStreamDescriptor* desc_ = nullptr;
    IMFMediaSource* source_ = nullptr;
    IMFVideoSampleAllocatorEx* allocator_ = nullptr;
    int state_ = SM_STREAM_STOPPED;
    bool nv12_ = false;
    FrameReader reader_;
};

// ---------------------------------------------------------------------------------------------
class MediaSource final : public IMFMediaSourceEx, public IMFAttributes, public IMFGetService, public SmKsControl,
                    public SmSampleAllocatorControl {
public:
    MediaSource() { InitializeCriticalSection(&cs_); InterlockedIncrement(&g_objects); }
    ~MediaSource() {
        if (stream_) { stream_->shutdown(); stream_->Release(); }
        safeRelease(attrs_); safeRelease(queue_); safeRelease(pd_);
        DeleteCriticalSection(&cs_);
        InterlockedDecrement(&g_objects);
    }
    HRESULT init(IMFAttributes* from) {
        HRESULT hr = MFCreateAttributes(&attrs_, 8);
        if (FAILED(hr)) return hr;
        if (from) from->CopyAllItems(attrs_);
        stream_ = new (std::nothrow) MediaStream();
        if (!stream_) return E_OUTOFMEMORY;
        if (FAILED(hr = stream_->init(static_cast<IMFMediaSourceEx*>(this), 0))) return hr;
        IMFStreamDescriptor* sd = nullptr;
        if (FAILED(hr = stream_->GetStreamDescriptor(&sd))) return hr;
        hr = MFCreatePresentationDescriptor(1, &sd, &pd_);
        sd->Release();
        if (FAILED(hr)) return hr;
        return MFCreateEventQueue(&queue_);
    }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID iid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, IID_IMFMediaEventGenerator) ||
            IsEqualIID(iid, IID_IMFMediaSource) || IsEqualIID(iid, IID_IMFMediaSourceEx))
            *ppv = static_cast<IMFMediaSourceEx*>(this);
        else if (IsEqualIID(iid, IID_IMFAttributes)) *ppv = static_cast<IMFAttributes*>(this);
        else if (IsEqualIID(iid, IID_IMFGetService)) *ppv = static_cast<IMFGetService*>(this);
        else if (IsEqualIID(iid, kIID_IKsControl)) *ppv = static_cast<SmKsControl*>(this);
        else if (IsEqualIID(iid, kIID_IMFSampleAllocatorControl)) *ppv = static_cast<SmSampleAllocatorControl*>(this);
        else { *ppv = nullptr; return E_NOINTERFACE; }
        AddRef();
        return S_OK;
    }
    SM_REFCOUNT
    SM_FORWARD_ATTRIBUTES

    // IMFMediaEventGenerator
    STDMETHODIMP GetEvent(DWORD f, IMFMediaEvent** e) override {
        IMFMediaEventQueue* q;
        { Lock l(cs_); if (!queue_) return MF_E_SHUTDOWN; q = queue_; q->AddRef(); }
        HRESULT hr = q->GetEvent(f, e);
        q->Release();
        return hr;
    }
    STDMETHODIMP BeginGetEvent(IMFAsyncCallback* cb, IUnknown* st) override { Lock l(cs_); return queue_ ? queue_->BeginGetEvent(cb, st) : MF_E_SHUTDOWN; }
    STDMETHODIMP EndGetEvent(IMFAsyncResult* r, IMFMediaEvent** e) override { Lock l(cs_); return queue_ ? queue_->EndGetEvent(r, e) : MF_E_SHUTDOWN; }
    STDMETHODIMP QueueEvent(MediaEventType t, REFGUID g, HRESULT s, const PROPVARIANT* v) override { Lock l(cs_); return queue_ ? queue_->QueueEventParamVar(t, g, s, v) : MF_E_SHUTDOWN; }

    // IMFMediaSource
    STDMETHODIMP GetCharacteristics(DWORD* c) override { if (!c) return E_POINTER; *c = MFMEDIASOURCE_IS_LIVE; return S_OK; }
    STDMETHODIMP CreatePresentationDescriptor(IMFPresentationDescriptor** pd) override {
        if (!pd) return E_POINTER;
        Lock l(cs_);
        return pd_ ? pd_->Clone(pd) : MF_E_SHUTDOWN;
    }
    STDMETHODIMP Start(IMFPresentationDescriptor* pd, const GUID* fmt, const PROPVARIANT* pos) override {
        if (!pd || !pos) return E_POINTER;
        if (fmt && !IsEqualGUID(*fmt, GUID_NULL)) return MF_E_UNSUPPORTED_TIME_FORMAT;
        Lock l(cs_);
        if (!queue_ || !pd_) return MF_E_SHUTDOWN;
        DWORD count = 0;
        pd->GetStreamDescriptorCount(&count);
        if (count != 1) return E_INVALIDARG;
        BOOL selected = FALSE;
        IMFStreamDescriptor* sd = nullptr;
        HRESULT hr = pd->GetStreamDescriptorByIndex(0, &selected, &sd);
        if (FAILED(hr)) return hr;
        bool running = stream_->state() != SM_STREAM_STOPPED;
        if (selected && !running) {
            pd_->SelectStream(0);
            queue_->QueueEventParamUnk(MENewStream, GUID_NULL, S_OK, static_cast<SmMediaStream2*>(stream_));
            IMFMediaTypeHandler* h = nullptr;
            IMFMediaType* type = nullptr;
            if (SUCCEEDED(sd->GetMediaTypeHandler(&h)) && SUCCEEDED(h->GetCurrentMediaType(&type))) {
                hr = stream_->start(type);
                type->Release();
            }
            safeRelease(h);
        } else if (selected && running) {
            queue_->QueueEventParamUnk(MEUpdatedStream, GUID_NULL, S_OK, static_cast<SmMediaStream2*>(stream_));
        } else if (!selected && running) {
            pd_->DeselectStream(0);
            stream_->stop();
        }
        sd->Release();
        PROPVARIANT t;
        PropVariantInit(&t);
        t.vt = VT_I8;
        t.hVal.QuadPart = MFGetSystemTime();
        queue_->QueueEventParamVar(MESourceStarted, GUID_NULL, S_OK, &t);
        return hr;
    }
    STDMETHODIMP Stop() override {
        Lock l(cs_);
        if (!queue_ || !pd_) return MF_E_SHUTDOWN;
        if (stream_->state() != SM_STREAM_STOPPED) stream_->stop();
        pd_->DeselectStream(0);
        PROPVARIANT t;
        PropVariantInit(&t);
        t.vt = VT_I8;
        t.hVal.QuadPart = MFGetSystemTime();
        return queue_->QueueEventParamVar(MESourceStopped, GUID_NULL, S_OK, &t);
    }
    STDMETHODIMP Pause() override { return MF_E_INVALID_STATE_TRANSITION; }
    STDMETHODIMP Shutdown() override {
        Lock l(cs_);
        if (!queue_) return MF_E_SHUTDOWN;
        queue_->Shutdown();
        safeRelease(queue_);
        if (stream_) stream_->shutdown();
        safeRelease(pd_);
        return S_OK;
    }

    // IMFMediaSourceEx
    STDMETHODIMP GetSourceAttributes(IMFAttributes** a) override {
        if (!a) return E_POINTER;
        *a = static_cast<IMFAttributes*>(this); AddRef();
        return S_OK;
    }
    STDMETHODIMP GetStreamAttributes(DWORD id, IMFAttributes** a) override {
        if (!a) return E_POINTER;
        if (id != 0) return E_INVALIDARG;
        return stream_->QueryInterface(IID_IMFAttributes, (void**)a);
    }
    STDMETHODIMP SetD3DManager(IUnknown*) override { return S_OK; }   // CPU samples only

    // IMFGetService
    STDMETHODIMP GetService(REFGUID, REFIID, LPVOID* p) override { if (p) *p = nullptr; return MF_E_UNSUPPORTED_SERVICE; }

    // IMFSampleAllocatorControl
    STDMETHODIMP SetDefaultAllocator(DWORD id, IUnknown* a) override { return id == 0 ? stream_->setAllocator(a) : E_INVALIDARG; }
    STDMETHODIMP GetAllocatorUsage(DWORD id, DWORD* in, int* usage) override {
        if (!in || !usage) return E_POINTER;
        *in = id;
        *usage = 0;   // MFSampleAllocatorUsage_UsesProvidedAllocator
        return S_OK;
    }

    // IKsControl
    STDMETHODIMP KsProperty(void*, ULONG, void*, ULONG, ULONG*) override { return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); }
    STDMETHODIMP KsMethod(void*, ULONG, void*, ULONG, ULONG*) override { return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); }
    STDMETHODIMP KsEvent(void*, ULONG, void*, ULONG, ULONG*) override { return HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND); }

private:
    volatile LONG ref_ = 1;
    CRITICAL_SECTION cs_;
    IMFAttributes* attrs_ = nullptr;
    IMFMediaEventQueue* queue_ = nullptr;
    IMFPresentationDescriptor* pd_ = nullptr;
    MediaStream* stream_ = nullptr;
};

// ---------------------------------------------------------------------------------------------
class Activator final : public IMFActivate {
public:
    Activator() { InterlockedIncrement(&g_objects); }
    ~Activator() { safeRelease(source_); safeRelease(attrs_); InterlockedDecrement(&g_objects); }
    HRESULT init() {
        HRESULT hr = MFCreateAttributes(&attrs_, 4);
        if (FAILED(hr)) return hr;
        attrs_->SetGUID(MFT_TRANSFORM_CLSID_Attribute, kCLSID_VCam);
        return S_OK;
    }
    STDMETHODIMP QueryInterface(REFIID iid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, IID_IMFAttributes) || IsEqualIID(iid, IID_IMFActivate)) {
            *ppv = static_cast<IMFActivate*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    SM_REFCOUNT
    SM_FORWARD_ATTRIBUTES
    STDMETHODIMP ActivateObject(REFIID iid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (!source_) {
            MediaSource* s = new (std::nothrow) MediaSource();
            if (!s) return E_OUTOFMEMORY;
            HRESULT hr = s->init(attrs_);
            if (FAILED(hr)) { s->Release(); return hr; }
            source_ = s;
        }
        return source_->QueryInterface(iid, ppv);
    }
    STDMETHODIMP ShutdownObject() override { return S_OK; }
    STDMETHODIMP DetachObject() override { safeRelease(source_); return S_OK; }
private:
    volatile LONG ref_ = 1;
    IMFAttributes* attrs_ = nullptr;
    MediaSource* source_ = nullptr;
};

class ClassFactory : public IClassFactory {
public:
    STDMETHODIMP QueryInterface(REFIID iid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (IsEqualIID(iid, IID_IUnknown) || IsEqualIID(iid, IID_IClassFactory)) { *ppv = this; AddRef(); return S_OK; }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }   // static object
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID iid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        Activator* a = new (std::nothrow) Activator();
        if (!a) return E_OUTOFMEMORY;
        HRESULT hr = a->init();
        if (SUCCEEDED(hr)) hr = a->QueryInterface(iid, ppv);
        a->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) override {
        if (lock) InterlockedIncrement(&g_locks); else InterlockedDecrement(&g_locks);
        return S_OK;
    }
};
static ClassFactory g_factory;

// ---------------------------------------------------------------------------------------------
extern "C" {

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_module = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}

HRESULT WINAPI DllCanUnloadNow() { return (g_objects == 0 && g_locks == 0) ? S_OK : S_FALSE; }

HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (!IsEqualCLSID(clsid, kCLSID_VCam)) return CLASS_E_CLASSNOTAVAILABLE;
    return g_factory.QueryInterface(iid, ppv);
}

// A virtual camera source must be registered machine-wide (HKLM) so the Frame Server can load it.
HRESULT WINAPI DllRegisterServer() {
    wchar_t path[MAX_PATH];
    if (!GetModuleFileNameW(g_module, path, MAX_PATH)) return HRESULT_FROM_WIN32(GetLastError());
    const wchar_t* base = L"Software\\Classes\\CLSID\\" SM_VCAM_CLSID_STR;
    HKEY k = nullptr;
    LONG r = RegCreateKeyExW(HKEY_LOCAL_MACHINE, base, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr);
    if (r != ERROR_SUCCESS) return HRESULT_FROM_WIN32(r);
    const wchar_t* name = L"SMEARMOSH Virtual Camera";
    RegSetValueExW(k, nullptr, 0, REG_SZ, (const BYTE*)name, DWORD((wcslen(name) + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    std::wstring inproc = std::wstring(base) + L"\\InprocServer32";
    r = RegCreateKeyExW(HKEY_LOCAL_MACHINE, inproc.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr);
    if (r != ERROR_SUCCESS) return HRESULT_FROM_WIN32(r);
    RegSetValueExW(k, nullptr, 0, REG_SZ, (const BYTE*)path, DWORD((wcslen(path) + 1) * sizeof(wchar_t)));
    const wchar_t* tm = L"Both";
    RegSetValueExW(k, L"ThreadingModel", 0, REG_SZ, (const BYTE*)tm, DWORD((wcslen(tm) + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return S_OK;
}

HRESULT WINAPI DllUnregisterServer() {
    LONG r = RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\CLSID\\" SM_VCAM_CLSID_STR);
    return (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND) ? S_OK : HRESULT_FROM_WIN32(r);
}

}  // extern "C"
