#include "theme.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ui {

static const Theme kThemes[] = {
    {"Smear Purple", {0.929f, 0.361f, 1.000f}, {0.482f, 0.184f, 0.722f}, {0.957f, 0.933f, 0.980f}, {0.118f, 0.082f, 0.188f}, {0.051f, 0.035f, 0.078f}, 0.6f, 0.5f, 1.0f, 18.0f, 0.4f},
    {"Frosty Dark", {0.663f, 0.847f, 1.000f}, {0.408f, 0.290f, 0.620f}, {0.945f, 0.957f, 0.980f}, {0.102f, 0.125f, 0.196f}, {0.043f, 0.051f, 0.078f}, 0.7f, 0.55f, 1.0f, 20.0f, 0.25f},
    {"Silver Magenta", {1.000f, 0.310f, 0.639f}, {0.545f, 0.561f, 0.612f}, {0.953f, 0.953f, 0.965f}, {0.137f, 0.137f, 0.161f}, {0.055f, 0.055f, 0.067f}, 0.6f, 0.5f, 1.0f, 18.0f, 0.35f},
    {"Terminal", {0.490f, 1.000f, 0.690f}, {0.122f, 0.541f, 0.353f}, {0.933f, 0.980f, 0.949f}, {0.071f, 0.125f, 0.098f}, {0.031f, 0.063f, 0.047f}, 0.5f, 0.5f, 1.0f, 10.0f, 0.45f},
    {"Ember", {1.000f, 0.604f, 0.361f}, {0.753f, 0.192f, 0.561f}, {0.984f, 0.945f, 0.918f}, {0.149f, 0.090f, 0.071f}, {0.071f, 0.043f, 0.031f}, 0.6f, 0.5f, 1.05f, 18.0f, 0.4f},
    {"Deep Sea", {0.361f, 0.882f, 0.902f}, {0.184f, 0.357f, 0.816f}, {0.918f, 0.980f, 1.000f}, {0.059f, 0.141f, 0.188f}, {0.024f, 0.063f, 0.086f}, 0.7f, 0.55f, 1.0f, 20.0f, 0.35f},
    {"Daylight", {0.545f, 0.239f, 1.000f}, {1.000f, 0.478f, 0.784f}, {0.110f, 0.086f, 0.149f}, {1.000f, 1.000f, 1.000f}, {0.902f, 0.886f, 0.941f}, 0.7f, 0.45f, 1.0f, 18.0f, 0.2f}};

int themeCount() { return int(sizeof kThemes / sizeof kThemes[0]); }
const Theme& themePreset(int i) { return kThemes[i < 0 || i >= themeCount() ? 0 : i]; }

std::string themeText(const Theme& t) {
    std::string s;
    char b[16];
    for (const float* c : {t.accent, t.second, t.text, t.glass, t.back}) {
        auto v = [&](int i) { return std::clamp(int(c[i] * 255 + 0.5f), 0, 255); };
        std::snprintf(b, sizeof b, "%02x%02x%02x ", v(0), v(1), v(2));
        s += b;
    }
    char n[80];   // whole numbers: a comma-decimal locale can't break them
    std::snprintf(n, sizeof n, "%d %d %d %d %d", int(t.blur * 100 + 0.5f), int(t.clear * 100 + 0.5f), int(t.light * 100 + 0.5f), int(t.round + 0.5f), int(t.glow * 100 + 0.5f));
    return s + n;
}

bool themeFromText(const std::string& s, Theme& t) {
    unsigned c[5];
    int n[5];
    if (std::sscanf(s.c_str(), "%6x %6x %6x %6x %6x %d %d %d %d %d", c, c + 1, c + 2, c + 3, c + 4, n, n + 1, n + 2, n + 3, n + 4) != 10) return false;
    float* f[] = {t.accent, t.second, t.text, t.glass, t.back};
    for (int i = 0; i < 5; ++i) for (int k = 0; k < 3; ++k) f[i][k] = float(c[i] >> (16 - 8 * k) & 255) / 255.0f;
    t.blur = std::clamp(n[0] / 100.0f, 0.0f, 1.0f);
    t.clear = std::clamp(n[1] / 100.0f, 0.0f, 1.0f);
    t.light = std::clamp(n[2] / 100.0f, 0.0f, 2.0f);
    t.round = std::clamp(float(n[3]), 0.0f, 28.0f);
    t.glow = std::clamp(n[4] / 100.0f, 0.0f, 1.0f);
    return true;
}
bool Theme::operator==(const Theme& o) const { return themeText(*this) == themeText(o); }

}  // namespace ui
