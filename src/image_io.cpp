#define STB_IMAGE_WRITE_IMPLEMENTATION
#ifdef _WIN32
#define STBIW_WINDOWS_UTF8
#endif
#include "stb_image_write.h"
#define STB_IMAGE_IMPLEMENTATION
#ifdef _WIN32
#define STBI_WINDOWS_UTF8
#endif
#include "stb_image.h"
#include "image_io.h"

namespace sm {
bool savePng(const std::string& path, int w, int h, const uint8_t* rgbaTopFirst) {
    return stbi_write_png(path.c_str(), w, h, 4, rgbaTopFirst, w * 4) != 0;
}
}  // namespace sm
