#pragma once
// Shared between SMEARMOSH (writer) and smearmosh_vcam.dll (reader, loaded by the Windows
// Frame Server). Frames travel through a memory-mapped file in ProgramData because the
// Frame Server runs in another session/account, where named kernel objects aren't visible.
#include <cstdint>

#define SM_VCAM_CLSID_STR L"{64D0D506-992E-411A-9C48-6D6FF3E5E119}"
#define SM_VCAM_DIR L"C:\\ProgramData\\SMEARMOSH"
#define SM_VCAM_FRAME_FILE L"C:\\ProgramData\\SMEARMOSH\\vcam_frame.bin"
#define SM_VCAM_DLL_NAME L"smearmosh_vcam.dll"

namespace smvc {

constexpr uint32_t kMagic = 0x4D43534D;   // 'MSCM'
constexpr uint32_t kVersion = 1;
constexpr uint32_t kMaxW = 1920, kMaxH = 1080;
constexpr uint32_t kOutW = 1280, kOutH = 720, kOutFps = 30;   // what apps see
constexpr uint32_t kHeaderBytes = 4096;
constexpr uint64_t kFileBytes = kHeaderBytes + uint64_t(kMaxW) * kMaxH * 4;

// Seqlock: writer makes `seq` odd, writes pixels, makes it even. Readers retry on mismatch.
struct Header {
    uint32_t magic;
    uint32_t version;
    volatile int64_t seq;
    uint32_t width, height;     // pixels in this frame (<= kMax)
    uint64_t frameIndex;
    uint64_t writeTickMs;       // GetTickCount64() at write; stale -> "no signal" frame
    // pixels follow at kHeaderBytes: BGRA, top row first, stride = width * 4
};

}  // namespace smvc
