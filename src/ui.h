#pragma once
// Small reusable widgets for SMEARMOSH's panels.
#include "imgui.h"

namespace ui {

extern ImFont* gTitleFont;
extern ImFont* gSmallFont;

ImVec4 accent(float a = 1.0f);
void applyTheme(float scale);

// Section header bar with an optional on/off switch on the right. Returns true if content should show.
bool section(const char* title, bool* toggle = nullptr);
// iOS-style switch. Returns true when flipped.
bool toggle(const char* id, bool* v);

// Label-left slider rows. Right-click resets to `def`. Label lights up when value != def.
bool sliderRow(const char* label, float* v, float lo, float hi, float def, const char* fmt = "%.2f",
               const char* tip = nullptr);
bool sliderRowInt(const char* label, int* v, int lo, int hi, int def, const char* fmt = "%d",
                  const char* tip = nullptr);
void rowLabel(const char* label, bool active = false);
// One bar with two handles (low / high). Right-click resets.
bool rangeRow(const char* label, float* lo, float* hi, float vmin, float vmax, float defLo, float defHi,
              const char* tip = nullptr);

// Swatch + hex; click opens a hue wheel picker with hex entry.
bool colorRow(const char* label, float col[3]);

// Segmented button group (e.g. Mono | Source). Returns true on change.
bool segmented(const char* id, int* v, const char* const* items, int count);

void helpMarker(const char* text);

}  // namespace ui
