#pragma once
#include <cstdint>
#include <string>
#include "common.h"

namespace sm {
bool savePng(const std::string& path, int w, int h, const uint8_t* rgbaTopFirst);
bool loadImage(const std::string& path, Frame& out);   // media_source.cpp
}  // namespace sm
