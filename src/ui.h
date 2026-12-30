#pragma once
// Look of the interface: frosted glass panels, theme colors and the small widgets every panel uses.
#include "imgui.h"
#include "theme.h"

enum class Icon { ToStart, PrevFrame, Play, Pause, NextFrame, ToEnd, Undo, Redo, Select, Blade, Split, CutLeft, CutRight,
                  Trash, Magnet, Snap, Link, Skim, Marker, Eye, EyeOff, Speaker, SpeakerOff, Lock, Unlock, Loop, Fit,
                  Media, Blocks, Lyrics, Palette, Gear, Menu, Camera, Record, Stop, Clip, Webcam, Export, Down, Up, Right,
                  Close, Plus, Folder, Reset, Search, Info, Keyboard, Gauge, Check, Adjust, Sparkles, Photo, Film, Save, Refresh };

void drawIcon(ImDrawList* dl, Icon icon, ImVec2 center, float r, ImU32 col);
bool iconButton(const char* id, Icon icon, bool on = false, const char* tip = nullptr, float width = 1.15f);
bool accentButton(const char* label, const ImVec2& size = ImVec2(0, 0));

namespace ui {

extern ImFont *gTitleFont, *gBoldFont, *gSmallFont, *gMonoFont;

void loadFonts(float scale);
void applyTheme(const Theme& t, float scale);
const Theme& theme();
float scale();
bool light();                                   // dark text on a bright theme

// ---- colors, all from the theme ----
ImVec4 accent(float a = 1.0f);
ImU32 accentU(float a = 1.0f);
ImU32 ink(float a = 1.0f);                      // text color, see-through: lines, fills, hover
ImU32 well(float a = 1.0f);                     // sunken areas
ImU32 onAccent();                               // text on an accent fill
ImVec4 warn();                                  // problems and notices
ImVec4 good();

// ---- glass ----
void setGlass(unsigned pageTex, unsigned glassTex);   // 0, 0 = plain panels
void page(ImDrawList* dl);                            // fills the window behind everything
void glass(ImDrawList* dl, ImVec2 p, ImVec2 q, float round, float lift = 0);   // lift > 0: floats above other panels
void halo(ImDrawList* dl, ImVec2 p, ImVec2 q, float round, ImU32 col, float size);
void shadow(ImDrawList* dl, ImVec2 p, ImVec2 q, float round, float alpha, float size, float drop);
void dimBehind(float amount);                         // how dark the window gets behind the open dialog
void glassPopups();                                   // after ImGui::Render(): frosts every menu, popup and tooltip

// ---- widgets ----
// Heading that folds its section on click, with an optional switch. Returns true if the content should show.
bool section(const char* title, bool* toggle = nullptr, bool open = true);
void title(const char* text);                   // top of a pop-up
void hint(const char* text);                    // small wrapped note
bool toggle(const char* id, bool* v);           // iOS-style switch
bool toggleRow(const char* label, bool* v, const char* note = nullptr);

// Label-left slider rows. Right-click resets to `def`.
bool sliderRow(const char* label, float* v, float lo, float hi, float def, const char* fmt = "%.2f",
               const char* tip = nullptr, ImGuiSliderFlags flags = 0);
bool sliderRowInt(const char* label, int* v, int lo, int hi, int def, const char* fmt = "%d",
                  const char* tip = nullptr);
bool slider(const char* id, float* v, float lo, float hi, float w, ImGuiSliderFlags flags = 0);   // no label, no number
void rowLabel(const char* label, bool active = false);
// One bar with two handles (low / high). Right-click resets.
bool rangeRow(const char* label, float* lo, float* hi, float vmin, float vmax, float defLo, float defHi,
              const char* tip = nullptr);

bool colorRow(const char* label, float col[3]);       // swatch + hex; click opens a hue wheel picker
bool segmented(const char* id, int* v, const char* const* items, int count);
bool beginCombo(const char* id, const char* preview, ImGuiComboFlags flags = 0);
bool combo(const char* id, int* v, const char* items);   // "a\0b\0"
bool quietButton(const char* label, const ImVec2& size = ImVec2(0, 0));   // text only until hovered

}  // namespace ui
