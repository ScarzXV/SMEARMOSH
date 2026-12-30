#pragma once
// Colors and glass settings of the whole window. Everything drawn in the UI is derived from these.
#include <string>

namespace ui {

struct Theme {
    std::string name;
    float accent[3], second[3], text[3], glass[3], back[3];
    float blur = 0.6f;      // how soft the art looks through the panels
    float clear = 0.5f;     // how much of it shows
    float light = 1.0f;     // how bright it is
    float round = 18.0f;    // panel corners
    float glow = 0.4f;      // halo around lit controls
    bool operator==(const Theme& o) const;
};

int themeCount();
const Theme& themePreset(int i);
std::string themeText(const Theme& t);                   // one line, for settings.ini
bool themeFromText(const std::string& s, Theme& t);

}  // namespace ui
