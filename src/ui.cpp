#include "ui.h"
#include "imgui_internal.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace ui {

ImFont* gTitleFont = nullptr;
ImFont* gSmallFont = nullptr;
static float gLabelW = 112.0f;

ImVec4 accent(float a) { return ImVec4(0.93f, 0.36f, 1.0f, a); }

void applyTheme(float scale) {
    ImGuiStyle& s = ImGui::GetStyle();
    ImGui::StyleColorsDark(&s);
    s.WindowRounding = 0; s.ChildRounding = 6; s.FrameRounding = 5; s.GrabRounding = 5;
    s.PopupRounding = 6; s.TabRounding = 5; s.ScrollbarRounding = 6;
    s.WindowBorderSize = 0; s.FrameBorderSize = 0; s.PopupBorderSize = 1;
    s.WindowPadding = ImVec2(14, 12); s.FramePadding = ImVec2(8, 5); s.ItemSpacing = ImVec2(8, 7);
    s.ItemInnerSpacing = ImVec2(6, 4); s.ScrollbarSize = 10; s.GrabMinSize = 10;
    ImVec4* c = s.Colors;
    const ImVec4 bg0(0.035f, 0.03f, 0.05f, 1), bg1(0.06f, 0.05f, 0.08f, 1), bg2(0.10f, 0.08f, 0.13f, 1),
        bg3(0.15f, 0.12f, 0.19f, 1), bg4(0.21f, 0.16f, 0.26f, 1);
    c[ImGuiCol_Text] = ImVec4(0.92f, 0.90f, 0.95f, 1);
    c[ImGuiCol_TextDisabled] = ImVec4(0.52f, 0.48f, 0.58f, 1);
    c[ImGuiCol_WindowBg] = bg1;
    c[ImGuiCol_ChildBg] = bg0;
    c[ImGuiCol_PopupBg] = ImVec4(0.08f, 0.065f, 0.10f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(0.30f, 0.22f, 0.36f, 0.6f);
    c[ImGuiCol_FrameBg] = bg2;
    c[ImGuiCol_FrameBgHovered] = bg3;
    c[ImGuiCol_FrameBgActive] = bg4;
    c[ImGuiCol_TitleBg] = bg1; c[ImGuiCol_TitleBgActive] = bg1;
    c[ImGuiCol_MenuBarBg] = bg1;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = bg3; c[ImGuiCol_ScrollbarGrabHovered] = bg4; c[ImGuiCol_ScrollbarGrabActive] = accent(0.6f);
    c[ImGuiCol_CheckMark] = accent();
    c[ImGuiCol_SliderGrab] = accent(0.85f);
    c[ImGuiCol_SliderGrabActive] = accent();
    c[ImGuiCol_Button] = bg3;
    c[ImGuiCol_ButtonHovered] = ImVec4(0.30f, 0.18f, 0.38f, 1);
    c[ImGuiCol_ButtonActive] = ImVec4(0.45f, 0.20f, 0.55f, 1);
    c[ImGuiCol_Header] = bg3; c[ImGuiCol_HeaderHovered] = bg4; c[ImGuiCol_HeaderActive] = accent(0.4f);
    c[ImGuiCol_Separator] = ImVec4(0.25f, 0.19f, 0.30f, 1);
    c[ImGuiCol_Tab] = bg2; c[ImGuiCol_TabHovered] = ImVec4(0.32f, 0.18f, 0.40f, 1);
    c[ImGuiCol_TabSelected] = ImVec4(0.38f, 0.16f, 0.48f, 1);
    c[ImGuiCol_TabSelectedOverline] = accent();
    c[ImGuiCol_TabDimmed] = bg2; c[ImGuiCol_TabDimmedSelected] = bg3;
    c[ImGuiCol_PlotHistogram] = accent(0.9f);
    c[ImGuiCol_TextSelectedBg] = accent(0.35f);
    c[ImGuiCol_NavHighlight] = accent();
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.55f);
    s.ScaleAllSizes(scale);
    gLabelW = 112.0f * scale;
}

bool toggle(const char* id, bool* v) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float h = ImGui::GetFrameHeight() * 0.78f, w = h * 1.8f;
    ImVec2 p = ImGui::GetCursorScreenPos();
    p.y += (ImGui::GetFrameHeight() - h) * 0.5f;
    ImGui::SetCursorScreenPos(p);
    bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    if (clicked) *v = !*v;
    float t = *v ? 1.0f : 0.0f;
    ImU32 bgc = ImGui::GetColorU32(*v ? accent(ImGui::IsItemHovered() ? 1.0f : 0.85f)
                                      : ImGui::GetStyleColorVec4(ImGui::IsItemHovered() ? ImGuiCol_FrameBgActive : ImGuiCol_FrameBgHovered));
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), bgc, h * 0.5f);
    float r = h * 0.5f - 2.5f;
    dl->AddCircleFilled(ImVec2(p.x + h * 0.5f + t * (w - h), p.y + h * 0.5f), r, IM_COL32(245, 240, 250, 255));
    return clicked;
}

bool section(const char* title, bool* tog) {
    ImGui::Spacing();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    float h = ImGui::GetFrameHeight() + 4;
    bool on = tog ? *tog : true;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(ImGuiCol_FrameBg), 5);
    dl->AddRectFilled(p, ImVec2(p.x + 3, p.y + h), ImGui::GetColorU32(on ? accent() : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)), 2);
    ImVec2 ts = ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(p.x + 12, p.y + (h - ts.y) * 0.5f),
                ImGui::GetColorU32(on ? ImGuiCol_Text : ImGuiCol_TextDisabled), title);
    if (tog) {
        float th = ImGui::GetFrameHeight() * 0.78f;
        ImGui::SetCursorScreenPos(ImVec2(p.x + w - th * 1.8f - 8, p.y + 2));
        ImGui::PushID(title);
        toggle("##sec", tog);
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + ImGui::GetStyle().ItemSpacing.y));
    ImGui::Dummy(ImVec2(0, 0));
    return tog ? *tog : true;
}

void rowLabel(const char* label, bool active) {
    ImGui::AlignTextToFramePadding();
    const char* end = std::strstr(label, "##");   // hide "##id" suffixes
    if (active) ImGui::PushStyleColor(ImGuiCol_Text, accent());
    ImGui::TextUnformatted(label, end);
    if (active) ImGui::PopStyleColor();
    ImGui::SameLine(gLabelW);
    ImGui::SetNextItemWidth(-1);
}

static void resetHint(const char* tip) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
        ImGui::BeginTooltip();
        if (tip) { ImGui::TextUnformatted(tip); }
        ImGui::TextDisabled("Right-click to reset  |  Ctrl+click to type");
        ImGui::EndTooltip();
    }
}

bool sliderRow(const char* label, float* v, float lo, float hi, float def, const char* fmt, const char* tip) {
    ImGui::PushID(label);
    rowLabel(label, *v != def);
    bool ch = ImGui::SliderFloat("##v", v, lo, hi, fmt);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { *v = def; ch = true; }
    resetHint(tip);
    ImGui::PopID();
    return ch;
}

bool sliderRowInt(const char* label, int* v, int lo, int hi, int def, const char* fmt, const char* tip) {
    ImGui::PushID(label);
    rowLabel(label, *v != def);
    bool ch = ImGui::SliderInt("##v", v, lo, hi, fmt);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { *v = def; ch = true; }
    resetHint(tip);
    ImGui::PopID();
    return ch;
}

bool rangeRow(const char* label, float* lo, float* hi, float vmin, float vmax, float defLo, float defHi, const char* tip) {
    ImGui::PushID(label);
    rowLabel(label, *lo != defLo || *hi != defHi);
    ImGuiStyle& st = ImGui::GetStyle();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetFrameHeight();
    ImGui::InvisibleButton("##range", ImVec2(w, h));
    bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive(), changed = false;
    const float grab = st.GrabMinSize, pad = grab * 0.5f + 2;
    const float x0 = p.x + pad, x1 = p.x + w - pad;
    auto toX = [&](float v) { return x0 + (v - vmin) / (vmax - vmin) * (x1 - x0); };
    auto toV = [&](float x) { float t = (x - x0) / (x1 - x0); t = t < 0 ? 0 : (t > 1 ? 1 : t); return vmin + t * (vmax - vmin); };
    ImGuiStorage* store = ImGui::GetStateStorage();
    ImGuiID which = ImGui::GetID("which");
    float mx = ImGui::GetIO().MousePos.x;
    if (ImGui::IsItemActivated()) store->SetInt(which, std::fabs(mx - toX(*lo)) <= std::fabs(mx - toX(*hi)) ? 0 : 1);
    const float gap = (vmax - vmin) * 0.02f;
    if (active) {
        float v = toV(mx);
        if (store->GetInt(which) == 0) { float nv = v > *hi - gap ? *hi - gap : v; changed = nv != *lo; *lo = nv; }
        else { float nv = v < *lo + gap ? *lo + gap : v; changed = nv != *hi; *hi = nv; }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { *lo = defLo; *hi = defHi; changed = true; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(active ? ImGuiCol_FrameBgActive : hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), st.FrameRounding);
    float a = toX(*lo), b = toX(*hi);
    dl->AddRectFilled(ImVec2(a, p.y + 3), ImVec2(b, p.y + h - 3), ImGui::GetColorU32(accent(0.30f)), st.FrameRounding);
    const float gxs[2] = {a, b};
    for (float gx : gxs)
        dl->AddRectFilled(ImVec2(gx - grab * 0.5f, p.y + 2), ImVec2(gx + grab * 0.5f, p.y + h - 2), ImGui::GetColorU32(accent(active ? 1.0f : 0.85f)), st.GrabRounding);
    char txt[48];
    std::snprintf(txt, sizeof txt, "%.2f  -  %.2f", *lo, *hi);
    ImVec2 ts = ImGui::CalcTextSize(txt);
    dl->AddText(ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), txt);
    if (hovered && !active && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
        ImGui::BeginTooltip();
        if (tip) ImGui::TextUnformatted(tip);
        ImGui::TextDisabled("Drag either end  |  Right-click to reset");
        ImGui::EndTooltip();
    }
    ImGui::PopID();
    return changed;
}

static void toHex(const float c[3], char* out) {
    auto b = [](float v) { int i = int(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); };
    std::snprintf(out, 8, "#%02X%02X%02X", b(c[0]), b(c[1]), b(c[2]));
}
static bool fromHex(const char* s, float c[3]);
// Hex text field that keeps the user's partial typing while focused.
static bool hexField(const char* id, float col[3]) {
    static ImGuiID activeId = 0;
    static char abuf[16];
    ImGuiID hid = ImGui::GetID(id);
    char tmp[16];
    char* b = tmp;
    if (activeId == hid) b = abuf;
    else toHex(col, tmp);
    bool changed = false;
    if (ImGui::InputText(id, b, 16, ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_AutoSelectAll))
        if (fromHex(b, col)) changed = true;
    if (ImGui::IsItemActive() && activeId != hid) { activeId = hid; std::memcpy(abuf, b, 16); }
    else if (!ImGui::IsItemActive() && activeId == hid) activeId = 0;
    return changed;
}
static bool fromHex(const char* s, float c[3]) {
    while (*s == ' ' || *s == '#') ++s;
    unsigned v = 0;
    int n = 0;
    for (; s[n] && n < 7; ++n) {
        char ch = s[n];
        int d = (ch >= '0' && ch <= '9') ? ch - '0' : (ch >= 'a' && ch <= 'f') ? ch - 'a' + 10 : (ch >= 'A' && ch <= 'F') ? ch - 'A' + 10 : -1;
        if (d < 0) break;
        v = v * 16 + d;
    }
    if (n == 3) {
        c[0] = ((v >> 8) & 15) / 15.0f; c[1] = ((v >> 4) & 15) / 15.0f; c[2] = (v & 15) / 15.0f;
        return true;
    }
    if (n != 6) return false;
    c[0] = ((v >> 16) & 255) / 255.0f; c[1] = ((v >> 8) & 255) / 255.0f; c[2] = (v & 255) / 255.0f;
    return true;
}

bool colorRow(const char* label, float col[3]) {
    bool changed = false;
    ImGui::PushID(label);
    rowLabel(label);
    float h = ImGui::GetFrameHeight();
    if (ImGui::ColorButton("##sw", ImVec4(col[0], col[1], col[2], 1), ImGuiColorEditFlags_NoTooltip, ImVec2(h * 1.6f, h)))
        ImGui::OpenPopup("picker");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if (hexField("##hex", col)) changed = true;
    if (ImGui::BeginPopup("picker")) {
        static bool wheel = true;
        const char* end = std::strstr(label, "##");
        ImGui::TextDisabled("%.*s", end ? int(end - label) : int(std::strlen(label)), label);
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - h * 4.5f);
        if (ImGui::SmallButton(wheel ? "Wheel" : "Square")) wheel = !wheel;
        ImGuiColorEditFlags f = ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoAlpha |
                                ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_InputRGB |
                                (wheel ? ImGuiColorEditFlags_PickerHueWheel : ImGuiColorEditFlags_PickerHueBar);
        ImGui::SetNextItemWidth(h * 9);
        if (ImGui::ColorPicker3("##pick", col, f)) changed = true;
        ImGui::TextUnformatted("Hex");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(h * 4);
        if (hexField("##hex2", col)) changed = true;
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return changed;
}

bool segmented(const char* id, int* v, const char* const* items, int count) {
    bool changed = false;
    ImGui::PushID(id);
    float w = ImGui::GetContentRegionAvail().x;
    float bw = (w - (count - 1) * 2.0f) / count;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2, 0));
    for (int i = 0; i < count; ++i) {
        if (i) ImGui::SameLine();
        bool sel = *v == i;
        if (sel) {
            ImGui::PushStyleColor(ImGuiCol_Button, accent(0.55f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, accent(0.7f));
        }
        if (ImGui::Button(items[i], ImVec2(bw, 0)) && !sel) { *v = i; changed = true; }
        if (sel) ImGui::PopStyleColor(2);
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return changed;
}

void helpMarker(const char* text) {
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

}  // namespace ui
