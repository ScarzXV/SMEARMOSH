#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

static const char* kAspectNames = "Source\0" "16:9\0" "9:16\0" "4:3\0" "3:4\0" "1:1\0" "21:9\0";
static constexpr ImGuiWindowFlags kPanel = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                           ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground;

static void beginPanel(const char* id, float x, float y, float w, float h, ImVec2 pad, ImGuiWindowFlags more = 0) {
    ui::glass(ImGui::GetBackgroundDrawList(), ImVec2(x, y), ImVec2(x + w, y + h), ui::theme().round * ui::scale());
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    ImGui::Begin(id, nullptr, kPanel | more);
    ImGui::PopStyleVar();
}

void App::openTab(int t) {
    if (t == TabMedia || t == TabTimed || t == TabLyrics) {
        leftTab = t;
        if (!settings.leftOpen) { settings.leftOpen = true; settings.save(); }
        if (t == TabLyrics) rightTab = rightBack = TabLyricStyle;
    } else if (t == TabOutput) exportPopup = true;
    else if (t == TabSettings) settingsPopup = true;
    else { rightTab = t; if (t != TabClip) rightBack = t; }
}

// ---------------------------------------------------------------------------
void App::drawTopBar(float x, float y, float w, float h) {
    const float S = uiScale, fh = ImGui::GetFrameHeight(), cy = (h - fh) * 0.5f, ty = (h - ImGui::GetFontSize()) * 0.5f;
    beginPanel("##top", x, y, w, h, ImVec2(0, 0));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto next = [&](float gap, float yy) { ImGui::SameLine(0, gap * S); ImGui::SetCursorPosY(yy); };

    // ---- brand + menu ----
    const float icon = h - 16 * S;
    ImGui::SetCursorPos(ImVec2(10 * S, 0));
    ImGui::PushFont(ui::gTitleFont);
    const float brandW = icon + 9 * S + ImGui::CalcTextSize("SMEARMOSH").x + 20 * S;
    ImGui::PopFont();
    const ImVec2 bp = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##brand", ImVec2(brandW, h))) ImGui::OpenPopup("##menu");
    const bool bh = ImGui::IsItemHovered(), newer = updater.state() == Updater::State::Available || updater.state() == Updater::State::Ready;
    dl->AddImage((ImTextureID)(intptr_t)iconTex, ImVec2(bp.x, bp.y + 8 * S), ImVec2(bp.x + icon, bp.y + 8 * S + icon));
    dl->AddText(ui::gTitleFont, ui::gTitleFont->FontSize, ImVec2(bp.x + icon + 9 * S, bp.y + (h - ui::gTitleFont->FontSize) * 0.5f), ui::ink(), "SMEARMOSH");
    drawIcon(dl, Icon::Down, ImVec2(bp.x + brandW - 6 * S, bp.y + h * 0.5f + 1), 5 * S, ui::ink(bh ? 1 : 0.55f));
    if (newer) dl->AddCircleFilled(ImVec2(bp.x + icon - 1 * S, bp.y + 11 * S), 4 * S, ui::accentU());
    ImGui::SetNextWindowPos(ImVec2(x, y + h + 6 * S));
    if (ImGui::BeginPopup("##menu")) {
        ImGui::BeginDisabled(exp.active);
        if (ImGui::MenuItem("New project", "Ctrl+N")) askNew = true;
        if (ImGui::MenuItem("Open...", "Ctrl+O")) requestOpen(openMediaDialog());
        const std::string autosave = joinPath(configDir(), "autosave.smosh");
        if (ImGui::MenuItem("Restore last project", nullptr, false, fileExists(autosave))) loadProjectFile(autosave, true);
        if (ImGui::MenuItem("Save project", nullptr, false, !proj.empty())) saveProject(false);
        if (ImGui::MenuItem("Save project as...", nullptr, false, !proj.empty())) saveProject(true);
        ImGui::EndDisabled();
        ImGui::Separator();
        if (ImGui::MenuItem("Settings")) openTab(TabSettings);
        if (ImGui::MenuItem(newer ? "Update available..." : "Check for updates")) {
            updatePopup = true; updateQuiet = false;
            if (!newer) updater.check();
        }
        if (ImGui::MenuItem("scarz.cc")) openUrl(kAppWebsite);
        ImGui::Separator();
        ImGui::PushFont(ui::gSmallFont);
        ImGui::TextDisabled("v%s by %s", kAppVersion, kAppAuthor);
        ImGui::PopFont();
        ImGui::EndPopup();
    }

    // ---- right side ----
    const bool recOn = rec.isOpen(), wide = w > 1080 * S;
    struct Act { const char* id; Icon ic; const char* name; };
    const float pad = 10 * S, expW = 96 * S, gap = 4 * S;
    char recName[32] = "Record";
    if (recOn) { const int s = int(glfwGetTime() - recStart); std::snprintf(recName, sizeof recName, "%02d:%02d", s / 60, s % 60); }
    const Act acts[] = {{"##png", Icon::Photo, "Snapshot"}, {"##rec", recOn ? Icon::Stop : Icon::Record, recName}, {"##clip", Icon::Clip, replay.saving() ? "Saving..." : "Clip"}, {"##vcam", Icon::Webcam, "Camera"}};
    auto width = [&](const Act& a) { return wide || (recOn && a.ic == Icon::Stop) ? ImGui::CalcTextSize(a.name).x + 40 * S : fh * 1.2f; };
    float total = pad + expW;
    for (auto& a : acts) total += width(a) + gap;

    // project name in the middle
    std::string what = camOn() ? "Live: " + camera.name() : "";
    bool changed = false;
    if (!camOn() && !proj.empty()) {
        const size_t k = projectPath.find_last_of("/\\");
        what = projectPath.empty() ? "Unsaved project" : projectPath.substr(k == std::string::npos ? 0 : k + 1);
        if (what.size() > 6 && what.compare(what.size() - 6, 6, ".smosh") == 0) what.resize(what.size() - 6);
        changed = !projectPath.empty() && lastState != savedState;
    }
    const float x0 = 10 * S + brandW + 18 * S, room = w - total - x0 - 20 * S;
    while (what.size() > 4 && ImGui::CalcTextSize(what.c_str()).x > room) { what.resize(what.size() - 4); while (!what.empty() && (what.back() & 0xC0) == 0x80) what.pop_back(); if (!what.empty() && uint8_t(what.back()) >= 0xC0) what.pop_back(); what += "..."; }
    if (room > 60 * S && !what.empty()) {
        const float tw = ImGui::CalcTextSize(what.c_str()).x, tx = x + std::clamp((w - tw) * 0.5f, x0, w - total - tw - 20 * S);
        dl->AddText(ImVec2(std::floor(tx), y + std::floor(ty)), ImGui::GetColorU32(ImGuiCol_TextDisabled), what.c_str());
        if (changed) dl->AddCircleFilled(ImVec2(tx - 10 * S, y + h * 0.5f), 3 * S, ui::accentU());
    }

    ImGui::SetCursorPos(ImVec2(w - total, cy));
    auto action = [&](const Act& a, bool on, const char* tip) {
        const float bw = width(a);
        const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + bw, p.y + fh);
        const bool r = ImGui::InvisibleButton(a.id, ImVec2(bw, fh)), hov = ImGui::IsItemHovered(), dis = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
        const bool red = a.ic == Icon::Stop;
        const float blink = 0.75f + 0.25f * std::sin(float(glfwGetTime()) * 5);
        if (red) dl->AddRectFilled(p, q, IM_COL32(225, 45, 80, int(255 * blink)), ImGui::GetStyle().FrameRounding);
        else if (on || hov) dl->AddRectFilled(p, q, on ? ui::accentU(hov ? 0.34f : 0.24f) : ui::ink(0.11f), ImGui::GetStyle().FrameRounding);
        const ImU32 col = red ? IM_COL32_WHITE : dis ? ui::ink(0.28f) : on ? ui::accentU() : ui::ink(hov ? 1 : 0.8f);
        const bool text = bw > fh * 1.5f;
        drawIcon(dl, a.ic, ImVec2(text ? p.x + 16 * S : (p.x + q.x) * 0.5f, p.y + fh * 0.5f), 6 * S, a.ic == Icon::Record && !dis ? IM_COL32(240, 70, 100, 255) : col);
        if (text) dl->AddText(ImVec2(p.x + 29 * S, p.y + std::floor((fh - ImGui::GetFontSize()) * 0.5f)), col, a.name);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
        next(4, cy);
        return r;
    };
    ImGui::BeginDisabled(exp.active);
    if (action(acts[0], false, "Save this frame as a PNG (Ctrl+S)")) savePngNow();
    if (action(acts[1], false, "Record the live preview to MP4, with sound (Ctrl+Shift+R)")) toggleRecording();
    ImGui::BeginDisabled(!settings.clipBuffer);
    if (action(acts[2], false, settings.clipBuffer ? "Save the last 5 s to 2 min of the preview (Ctrl+K)" : "Clip buffer is off (Settings > Capture)") && !replay.saving()) openClipPopup = true;
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (action(acts[3], vcam->running() || camOn(), "Camera in, and SMEARMOSH as a webcam for OBS or Discord")) camPopup = true;
    if (exp.active) {
        char b[32];
        std::snprintf(b, sizeof b, "%d%%###export", int(100 * exp.done / std::max<int64_t>(1, exp.total)));
        if (accentButton(b, ImVec2(expW, 0))) exportPopup = true;
    } else if (accentButton("Export###export", ImVec2(expW, 0))) exportPopup = true;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("Size, format and quality (Ctrl+E)");
    ImGui::End();
}

// ---------------------------------------------------------------------------
void App::drawRail(float x, float y, float w, float h) {
    const float S = uiScale, bw = w - 12 * S, bh = 50 * S;
    beginPanel("##rail", x, y, w, h, ImVec2(0, 0));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::PushFont(ui::gSmallFont);
    auto item = [&](float yy, Icon ic, const char* name, bool on, const char* tip) {
        ImGui::SetCursorPos(ImVec2(6 * S, yy));
        const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + bw, p.y + bh);
        const bool r = ImGui::InvisibleButton(name, ImVec2(bw, bh)), hov = ImGui::IsItemHovered();
        const float rd = std::min(ui::theme().round * S * 0.75f, 14 * S);
        if (on) {
            if (ui::theme().glow > 0) ui::halo(dl, p, q, rd, ui::accentU(ui::theme().glow * 0.7f), 8 * S);
            dl->AddRectFilled(p, q, ui::accentU(), rd);
        } else if (hov) dl->AddRectFilled(p, q, ui::ink(0.11f), rd);
        const ImU32 c = on ? ui::onAccent() : ui::ink(hov ? 1 : 0.72f);
        drawIcon(dl, ic, ImVec2((p.x + q.x) * 0.5f, p.y + 18 * S), 7.4f * S, c);
        const ImVec2 ts = ImGui::CalcTextSize(name);
        dl->AddText(ImVec2(std::floor((p.x + q.x - ts.x) * 0.5f), p.y + 31 * S), c, name);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) { ImGui::PopFont(); ImGui::SetTooltip("%s", tip); ImGui::PushFont(ui::gSmallFont); }
        return r;
    };
    struct { int tab; Icon ic; const char *name, *tip; } tabs[] = {
        {TabMedia, Icon::Media, "Media", "Photos, videos and sounds"}, {TabTimed, Icon::Blocks, "Blocks", "Effects for part of the video: drag them onto the timeline"}, {TabLyrics, Icon::Lyrics, "Lyrics", "Auto lyrics and captions"}};
    float yy = 6 * S;
    for (auto& t : tabs) {
        const bool on = settings.leftOpen && leftTab == t.tab;
        if (item(yy, t.ic, t.name, on, t.tip)) {
            if (on) { settings.leftOpen = false; settings.save(); }   // click again: more room for the art
            else openTab(t.tab);
        }
        yy += bh + 5 * S;
    }
    const float by = std::max(yy, h - 6 * S - bh * 2 - 5 * S);
    if (by + bh <= h && item(by, Icon::Palette, "Themes", false, "Colors and glass")) { settingsPage = PageThemes; settingsPopup = true; }
    if (by + bh * 2 + 5 * S <= h && item(by + bh + 5 * S, Icon::Gear, "Settings", false, "Folders, cameras, shortcuts")) { if (settingsPage == PageThemes) settingsPage = PageGeneral; settingsPopup = true; }
    ImGui::PopFont();
    ImGui::End();
}

void App::drawLeft(float x, float y, float w, float h) {
    const float S = uiScale;
    beginPanel("##left", x, y, w, h, ImVec2(14 * S, 12 * S), ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushID(leftTab);
    ImGui::BeginChild("##body", ImVec2(0, 0), 0, 0);
    if (leftTab == TabMedia) tabMedia();
    else if (leftTab == TabTimed) tabTimed();
    else tabLyrics();
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::End();
}

void App::drawRight(float x, float y, float w, float h) {
    const float S = uiScale;
    // picking something on the timeline brings up its settings; letting go brings the last panel back
    if (sel != lastSel) {
        if (sel.empty()) { if (rightTab == TabClip) rightTab = rightBack; }
        else rightTab = TabClip;
        lastSel = sel;
    }
    bool caps = false;
    for (auto& t : proj.tracks) caps |= t.kind == TrackKind::Lyrics && !t.clips.empty();
    std::vector<int> tabs = {TabStyle, TabEffects};
    if (caps || rightTab == TabLyricStyle) tabs.push_back(TabLyricStyle);
    tabs.push_back(TabClip);
    beginPanel("##right", x, y, w, h, ImVec2(14 * S, 12 * S), ImGuiWindowFlags_NoScrollWithMouse);
    const char* names[8];
    int at = 0;
    for (size_t i = 0; i < tabs.size(); ++i) {
        names[i] = tabs[i] == TabStyle ? "Look" : tabs[i] == TabEffects ? "Effects" : tabs[i] == TabLyricStyle ? "Lyrics" : "Clip";
        if (tabs[i] == rightTab) at = int(i);
    }
    if (ui::segmented("right", &at, names, int(tabs.size()))) { rightTab = tabs[size_t(at)]; if (rightTab != TabClip) rightBack = rightTab; }
    ImGui::Dummy(ImVec2(0, 1 * S));
    ImGui::PushID(rightTab);
    ImGui::BeginChild("##body", ImVec2(0, 0), 0, 0);
    if (rightTab == TabStyle) tabStyle();
    else if (rightTab == TabEffects) tabEffects();
    else if (rightTab == TabLyricStyle) tabLyricStyle();
    else tabClip();
    ImGui::Dummy(ImVec2(0, 4 * S));
    ImGui::EndChild();
    ImGui::PopID();
    ImGui::End();
}

void App::drawClipPopup() {
    if (openClipPopup) { ImGui::OpenPopup("Save clip"); openClipPopup = false; }
    ImGui::SetNextWindowSize(ImVec2(360 * uiScale, 0));
    ImVec2 c(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.35f);
    ImGui::SetNextWindowPos(c, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Save clip", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    ui::title("Save clip");
    const double have = replay.bufferedSeconds();
    ImGui::TextUnformatted("How much of the last moments should be saved?");
    ImGui::TextDisabled("Buffered: %d s of %d s", int(have), kClipMaxSeconds);
    ImGui::Spacing();
    struct Opt { const char* label; int secs; };
    const Opt opts[] = {{"5 s", 5}, {"10 s", 10}, {"15 s", 15}, {"30 s", 30}, {"1 min", 60}, {"2 min", 120}};
    const float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3;
    for (int i = 0; i < 6; ++i) {
        if (i % 3) ImGui::SameLine();
        bool enough = have + 0.5 >= opts[i].secs;
        if (!enough) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        if (ImGui::Button(opts[i].label, ImVec2(bw, 0))) { saveClip(opts[i].secs); ImGui::CloseCurrentPopup(); }
        if (!enough) ImGui::PopStyleColor();
        if (!enough && ImGui::IsItemHovered()) ImGui::SetTooltip("Only %d s buffered so far: the clip will be shorter", int(have));
    }
    ImGui::Spacing();
    ImGui::Separator();
    ui::sliderRow("Custom", &clipCustom, 5.0f, float(kClipMaxSeconds), 45.0f, "%.0f s");
    float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button("Cancel", ImVec2(half, 0)) || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !escUsed)) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    if (accentButton("Save custom", ImVec2(half, 0))) { saveClip(clipCustom); ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

void App::tabStyle() {
    const auto& sets = charsets();
    presetRow();
    if (ui::section("ASCII", &params.asciiOn)) {
        ui::rowLabel("Characters");
        if (ui::beginCombo("##cs", sets[look.charset].name)) {
            for (int i = 0; i < int(sets.size()); ++i) {
                bool sel = i == look.charset;
                std::string label = std::string(sets[i].name);
                if (sets[i].chars[0]) label += std::string("   ") + sets[i].chars;
                if (label.size() > 40) label = label.substr(0, 40) + "...";
                if (ImGui::Selectable(label.c_str(), sel)) { look.charset = i; }
            }
            ImGui::EndCombo();
        }
        if (look.charset == int(sets.size()) - 1) {
            ui::rowLabel("Custom");
            char b[256];
            std::snprintf(b, sizeof b, "%s", look.custom.c_str());
            if (ImGui::InputTextWithHint("##custom", "type your characters", b, sizeof b)) look.custom = b;
        }
        ui::rowLabel("Order");
        ImGui::PushID("order");
        int ord = look.asTyped ? 1 : 0;
        const char* ordItems[] = {"By density", "As typed"};
        if (ui::segmented("ord", &ord, ordItems, 2)) look.asTyped = ord == 1;
        ImGui::PopID();
        char fmt[32];
        int ch = cellHeightFromDetail(params.detail);
        std::snprintf(fmt, sizeof fmt, "%d px", ch);
        ui::sliderRow("Detail", &params.detail, 0.0f, 1.0f, 0.6f, fmt, "Size of each character");
        ui::sliderRow("Ignore black", &params.asciiBlack, 0.0f, 0.6f, 0.12f, "%.2f",
                      "Areas darker than this get no characters, so only the subject is drawn");
        ui::rowLabel("Color");
        const char* cm[] = {"Mono", "Source"};
        ui::segmented("acol", &params.asciiColor, cm, 2);
        if (params.asciiColor == 0) ui::colorRow("Ink", params.asciiInk);
    }

    if (ui::section("Dither", &params.ditherOn)) {
        ui::rowLabel("Pattern");
        if (ui::beginCombo("##dt", ditherTypeName(params.ditherType))) {
            for (int i = 0; i < int(DitherType::Count); ++i)
                if (ImGui::Selectable(ditherTypeName(i), i == params.ditherType)) params.ditherType = i;
            ImGui::EndCombo();
        }
        ui::sliderRowInt("Dot size", &params.ditherScale, 1, 8, 2, "%d px");
        ui::sliderRowInt("Tones", &params.ditherLevels, 2, 8, 2, "%d", "2 = pure on/off, more = posterized shades");
        ui::rowLabel("Color");
        const char* cm[] = {"Mono", "Source"};
        ui::segmented("dcol", &params.ditherColor, cm, 2);
        if (params.ditherColor == 0) ui::colorRow("Ink##d", params.ditherInk);
        if (params.asciiOn) ui::hint("ASCII is drawn on top of the dither.");
    }

    if (ui::section("Canvas")) {
        ui::colorRow("Background", params.bg);
        ui::toggleRow("Invert", &params.invert, "Swap dark and bright");
        if (!params.asciiOn && !params.ditherOn) ui::hint("ASCII and Dither are off, so only the effects show.");
    }
    ImGui::Spacing();
    if (ui::quietButton("Reset look", ImVec2(-1, 0))) {
        Params d;
        Params keep = params;
        params = d;
        resetEffects(params);
        // keep effects as they were
        params.brightness = keep.brightness; params.contrast = keep.contrast; params.gamma = keep.gamma;
        params.saturation = keep.saturation; params.hueShift = keep.hueShift; params.lumLo = keep.lumLo;
        params.lumHi = keep.lumHi; params.threshold = keep.threshold; params.blur = keep.blur;
        params.sharpen = keep.sharpen; params.glow = keep.glow; params.glowRadius = keep.glowRadius;
        params.sparkle = keep.sparkle; params.sparkleSize = keep.sparkleSize; params.pulse = keep.pulse;
        params.pulseBpm = keep.pulseBpm; params.pulseShape = keep.pulseShape;
        params.stutter = keep.stutter; params.glitch = keep.glitch; params.noise = keep.noise;
        params.fill = keep.fill;
        look = Look();
    }
}

void App::tabEffects() {
    Params d;
    int active = 0;
    float* vals[] = {&params.brightness, &params.contrast, &params.gamma, &params.saturation, &params.hueShift,
                     &params.threshold, &params.blur, &params.sharpen, &params.glow,
                     &params.sparkle, &params.pulse, &params.stutter, &params.glitch, &params.noise};
    float defs[] = {d.brightness, d.contrast, d.gamma, d.saturation, d.hueShift, d.threshold,
                    d.blur, d.sharpen, d.glow, d.sparkle, d.pulse, d.stutter, d.glitch, d.noise};
    for (int i = 0; i < 14; ++i) active += *vals[i] != defs[i];
    active += (params.lumLo != d.lumLo || params.lumHi != d.lumHi);
    ImGui::AlignTextToFramePadding();
    if (active) ImGui::Text("%d effect%s on", active, active == 1 ? "" : "s");
    else ImGui::TextDisabled("Full time effects");
    if (active) {
        const float rw = ImGui::CalcTextSize("Reset all").x + ImGui::GetStyle().FramePadding.x * 2;
        ImGui::SameLine(ImGui::GetContentRegionMax().x - rw);
        if (ui::quietButton("Reset all")) resetEffects(params);
    }

    if (ui::section("Tone")) {
        ui::sliderRow("Brightness", &params.brightness, -1.0f, 1.0f, d.brightness);
        ui::sliderRow("Contrast", &params.contrast, 0.0f, 3.0f, d.contrast);
        ui::sliderRow("Gamma", &params.gamma, 0.2f, 3.0f, d.gamma);
        ui::sliderRow("Saturation", &params.saturation, 0.0f, 3.0f, d.saturation);
        ui::sliderRow("Hue shift", &params.hueShift, -180.0f, 180.0f, d.hueShift, "%.0f\xC2\xB0");
        ui::rangeRow("Luminance", &params.lumLo, &params.lumHi, 0.0f, 1.0f, d.lumLo, d.lumHi,
                     "Black point and white point. Squeeze the range to punch up the art.");
        ui::sliderRow("Threshold", &params.threshold, 0.0f, 1.0f, d.threshold, "%.2f", "Anything darker than this goes black (0 = off)");
    }
    if (ui::section("Detail")) {
        ui::sliderRow("Blur", &params.blur, 0.0f, 1.0f, d.blur);
        ui::sliderRow("Sharpen", &params.sharpen, 0.0f, 2.0f, d.sharpen);
    }
    if (ui::section("Light")) {
        ui::sliderRow("Glow", &params.glow, 0.0f, 2.0f, d.glow, "%.2f", "Bright areas bleed light");
        ImGui::BeginDisabled(params.glow <= 0);
        ui::sliderRow("Glow radius", &params.glowRadius, 0.0f, 1.0f, d.glowRadius);
        ImGui::EndDisabled();
        ui::sliderRow("Sparkle", &params.sparkle, 0.0f, 1.0f, d.sparkle, "%.2f", "Twinkling glints on bright spots");
        ImGui::BeginDisabled(params.sparkle <= 0);
        ui::sliderRow("Sparkle size", &params.sparkleSize, 0.0f, 1.0f, d.sparkleSize);
        ImGui::EndDisabled();
    }
    if (ui::section("Pulse")) {
        ui::sliderRow("Strength", &params.pulse, 0.0f, 1.0f, d.pulse, "%.2f", "Brightness and glow flash on the beat");
        ImGui::BeginDisabled(params.pulse <= 0);
        ui::sliderRow("Tempo", &params.pulseBpm, 40.0f, 200.0f, d.pulseBpm, "%.0f bpm");
        ui::rowLabel("Velocity", params.pulseShape != d.pulseShape);
        const char* shapes[] = {"Smooth", "Bouncy", "Hard"};
        ui::segmented("pshape", &params.pulseShape, shapes, 3);
        ImGui::EndDisabled();
    }
    if (ui::section("Motion and glitch")) {
        ui::sliderRow("Stutter", &params.stutter, 0.0f, 1.0f, d.stutter, "%.2f", "Randomly freezes frames");
        ui::sliderRow("Glitch", &params.glitch, 0.0f, 1.0f, d.glitch, "%.2f", "Slice offsets and RGB split");
        ui::sliderRow("Noise", &params.noise, 0.0f, 1.0f, d.noise, "%.2f", "Film grain");
    }
}

void App::drawPreview(float x, float y, float w, float h) {
    const float S = uiScale;
    beginPanel("##preview", x, y, w, h, ImVec2(0, 0), ImGuiWindowFlags_NoScrollWithMouse);
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0(x, y);
    const float pad = 14 * S, barH = ImGui::GetFrameHeight() + 12 * S, in = 8 * S;
    const ImVec2 c0(x + in, y + in), c1(x + w - in, y + h - barH);   // the dark well the art sits in
    const ImVec2 area(std::max(20.0f, w - pad * 2), std::max(20.0f, h - pad * 2 - barH + in));

    // fit scale, zoom, pan
    float fit = std::min(area.x / outW, area.y / outH);
    float s = fit * zoom;
    ImVec2 size(outW * s, outH * s);
    ImVec2 center(x + w * 0.5f + pan.x, y + pad + area.y * 0.5f + pan.y);
    ImVec2 i0(center.x - size.x * 0.5f, center.y - size.y * 0.5f), i1(i0.x + size.x, i0.y + size.y);

    // interaction surface (overlay widgets below take priority)
    ImGui::SetCursorScreenPos(p0);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##canvas", ImVec2(w, h - barH));
    bool hovered = ImGui::IsItemHovered();
    if (ImGui::IsItemActive() && !ImGui::IsItemActivated() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
        pan.x += io.MouseDelta.x; pan.y += io.MouseDelta.y;
    }
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { zoom = 1; pan = ImVec2(0, 0); }
    if (hovered && io.MouseWheel != 0) {
        float nz = std::clamp(zoom * std::pow(1.15f, io.MouseWheel), 0.1f, 16.0f);
        ImVec2 m(io.MousePos.x - (x + w * 0.5f), io.MousePos.y - (y + pad + area.y * 0.5f));
        pan.x = m.x - (m.x - pan.x) * (nz / zoom);
        pan.y = m.y - (m.y - pan.y) * (nz / zoom);
        zoom = nz;
    }
    if (hovered) ImGui::SetMouseCursor(ImGui::IsItemActive() ? ImGuiMouseCursor_ResizeAll : ImGuiMouseCursor_Hand);

    // image
    const float wr = std::max(4 * S, ui::theme().round * S - in);
    dl->AddRectFilled(c0, c1, ui::well(ui::light() ? 0.5f : 0.55f), wr);
    dl->PushClipRect(c0, c1, true);
    const unsigned tex = useGpu ? gpu.outputTexture() : cpuTex;
    const bool whole = i0.x >= c0.x && i0.y >= c0.y && i1.x <= c1.x && i1.y <= c1.y;
    if (whole) ui::shadow(dl, i0, i1, 8 * S, ui::light() ? 0.2f : 0.35f, 14 * S, 3 * S);
    dl->AddImageRounded((ImTextureID)(intptr_t)tex, i0, i1, ImVec2(0, 1), ImVec2(1, 0), IM_COL32_WHITE, whole ? std::min(8.0f, ui::theme().round * 0.5f) * S : 0);
    const bool blank = !camOn() && proj.empty();
    if (blank) {
        const char* msg = "Drop photos, videos or music here";
        ImVec2 ts = ImGui::CalcTextSize(msg);
        drawIcon(dl, Icon::Media, ImVec2(center.x, center.y - 34 * S), 11 * S, ui::accentU());
        dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f), IM_COL32(225, 220, 232, 255), msg);
    }
    dl->PopClipRect();

    if (blank && zoom == 1) {
        static double look0 = -10;
        static bool have = false;
        const std::string autosave = joinPath(configDir(), "autosave.smosh");
        if (glfwGetTime() - look0 > 2) { look0 = glfwGetTime(); have = fileExists(autosave); }
        const float bw = 200 * uiScale;
        ImGui::SetCursorScreenPos(ImVec2(center.x - (have ? bw + 4 : bw * 0.5f), center.y + 26 * uiScale));
        if (accentButton("Open files##mid", ImVec2(bw, 0))) requestOpen(openMediaDialog());
        if (have) {
            ImGui::SameLine(0, 8);
            if (ImGui::Button("Restore last project", ImVec2(bw, 0))) loadProjectFile(autosave, true);
        }
    }

    // ---- bottom bar: left = shape, right = zoom ----
    const float cy = h - barH + (barH - ImGui::GetFrameHeight()) * 0.5f;
    ImGui::SetCursorPos(ImVec2(in + 2 * S, cy));
    ImGui::BeginDisabled(rec.isOpen() || exp.active);
    ImGui::SetNextItemWidth(94 * S);
    ui::combo("##aspect2", &aspectIdx, kAspectNames);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("Shape of the picture");
    ImGui::SameLine(0, 6 * S);
    ImGui::SetNextItemWidth(72 * S);
    ui::combo("##fit2", &params.fill, "Fit\0Fill\0");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("Fit: all of it, with bars\nFill: no bars, edges cropped");

    const float fps = io.Framerate, fh = ImGui::GetFrameHeight(), zw = std::clamp(w * 0.2f, 60 * S, 120 * S), pct = 42 * S;
    const float rx = w - in - pct - zw - fh * 1.15f - 12 * S, lx = ImGui::GetItemRectMax().x - x;
    char st[48];
    std::snprintf(st, sizeof st, "%.0f FPS", fps);
    ImGui::PushFont(ui::gSmallFont);
    const float stw = ImGui::CalcTextSize(st).x + 12 * S;
    if (rx - lx > stw + 20 * S) {
        ImGui::SetCursorPos(ImVec2(lx + (rx - lx - stw) * 0.5f, cy));
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##stats", ImVec2(stw, fh));
        dl->AddCircleFilled(ImVec2(p.x + 3 * S, p.y + fh * 0.5f), 2.6f * S, fps >= 50 ? IM_COL32(110, 230, 150, 255) : fps >= 25 ? IM_COL32(255, 205, 95, 255) : IM_COL32(255, 105, 105, 255));
        dl->AddText(ImVec2(p.x + 11 * S, p.y + (fh - ImGui::GetFontSize()) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), st);
        if (ImGui::IsItemHovered()) { ImGui::PopFont(); ImGui::SetTooltip("%s\nOutput %d x %d\nDrawing takes %.2f ms", rendererName.c_str(), outW, outH, renderMs); ImGui::PushFont(ui::gSmallFont); }
    }
    ImGui::PopFont();
    ImGui::SetCursorPos(ImVec2(std::max(rx, lx + 8 * S), cy));
    if (iconButton("##zfit", Icon::Fit, false, "Fit the art to the window (F)")) { zoom = 1; pan = ImVec2(0, 0); }
    ImGui::SameLine(0, 6 * S);
    float logz = std::log2(zoom);
    if (ui::slider("##zoom", &logz, std::log2(0.1f), std::log2(16.0f), zw)) zoom = std::exp2(logz);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { zoom = 1; pan = ImVec2(0, 0); }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("Zoom (mouse wheel works too)\nDrag the art to move it, double-click to reset");
    ImGui::PushFont(ui::gSmallFont);
    std::snprintf(st, sizeof st, "%.0f%%", s * 100);
    dl->AddText(ImVec2(x + w - in - 4 * S - ImGui::CalcTextSize(st).x, y + cy + (fh - ImGui::GetFontSize()) * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), st);
    ImGui::PopFont();
    ImGui::End();
    toastAt = ImVec2(x + w * 0.5f, y + h - barH - 14 * S);
    toastW = w - 60 * S;
}

// Messages float over the art for a few seconds.
void App::drawToast() {
    const double left = toastUntil - glfwGetTime();
    if (left <= 0 || toast.empty()) return;
    const float S = uiScale, a = float(std::min(1.0, left / 0.35));
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float wrap = std::max(160 * S, toastW - 32 * S);
    const ImVec2 ts = ImGui::CalcTextSize(toast.c_str(), nullptr, false, wrap);
    const ImVec2 p(std::floor(toastAt.x - ts.x * 0.5f - 15 * S), std::floor(toastAt.y - ts.y - 16 * S)), q(p.x + ts.x + 30 * S, p.y + ts.y + 16 * S);
    if (a >= 1) ui::glass(dl, p, q, ui::theme().round * S, 1);
    dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p.x + 15 * S, p.y + 8 * S), ui::ink(a), toast.c_str(), nullptr, wrap);
}

// ---------------------------------------------------------------------------
// Presets: a whole look (STYLE + EFFECTS) under one name.
struct BuiltIn { const char* name; void (*make)(Params&, Look&); };
static void ink(float* c, float r, float g, float b) { c[0] = r; c[1] = g; c[2] = b; }
static const BuiltIn kBuiltIn[] = {
    {"SMEARMOSH", [](Params&, Look&) {}},
    {"No style", [](Params& p, Look&) { p.asciiOn = false; }},
    {"Terminal", [](Params& p, Look&) { ink(p.asciiInk, 0.3f, 1, 0.45f); ink(p.bg, 0, 0.03f, 0.01f); p.detail = 0.7f; p.glow = 0.5f; p.contrast = 1.2f; }},
    {"Neon braille", [](Params& p, Look& l) { l.charset = 3; p.detail = 0.55f; ink(p.asciiInk, 1, 0.35f, 0.85f); p.glow = 0.8f; p.contrast = 1.25f; }},
    {"True color ASCII", [](Params& p, Look& l) { l.charset = 1; p.asciiColor = 1; p.detail = 0.8f; p.saturation = 1.4f; p.brightness = 0.08f; }},
    {"Newspaper", [](Params& p, Look&) { p.asciiOn = false; p.ditherOn = true; p.ditherType = int(DitherType::Halftone); p.ditherScale = 1; ink(p.ditherInk, 0.95f, 0.93f, 0.88f); ink(p.bg, 0.07f, 0.07f, 0.08f); p.contrast = 1.3f; }},
    {"Handheld", [](Params& p, Look&) { p.asciiOn = false; p.ditherOn = true; p.ditherType = int(DitherType::Bayer4); p.ditherScale = 4; p.ditherLevels = 4; ink(p.ditherInk, 0.72f, 0.82f, 0.35f); ink(p.bg, 0.08f, 0.2f, 0.12f); }},
    {"Retro color", [](Params& p, Look&) { p.asciiOn = false; p.ditherOn = true; p.ditherScale = 3; p.ditherLevels = 3; p.ditherColor = 1; p.saturation = 1.6f; p.contrast = 1.2f; }},
    {"Broken tape", [](Params& p, Look&) { p.asciiOn = false; p.glitch = 0.45f; p.noise = 0.35f; p.saturation = 1.3f; p.stutter = 0.2f; }},
};

void App::presetRow() {
    const std::string dir = joinPath(configDir(), "presets");
    if (!presetsListed) { presets = listFiles(dir, "smpreset"); presetsListed = true; }
    static char name[64] = "";
    ui::rowLabel("Preset");
    const float save = ImGui::GetFrameHeight();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - save - ImGui::GetStyle().ItemSpacing.x);
    if (ui::beginCombo("##preset", "Choose a look")) {
        for (auto& b : kBuiltIn)
            if (ImGui::Selectable(b.name)) {
                const int fill = params.fill;
                params = Params(); look = Look();
                b.make(params, look);
                params.fill = fill;
            }
        if (!presets.empty()) ImGui::Separator();
        std::string gone;
        for (auto& n : presets) {
            ImGui::PushID(n.c_str());
            if (ImGui::Selectable(n.c_str(), false, 0, ImVec2(ImGui::GetContentRegionAvail().x - 30 * uiScale, 0))) {
                std::string s;
                if (readTextFile(joinPath(dir, n + ".smpreset"), s)) { const int fill = params.fill; loadLook(s, params, look); params.fill = fill; }
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) gone = n;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Delete this preset");
            ImGui::PopID();
        }
        if (!gone.empty()) { removeFile(joinPath(dir, gone + ".smpreset")); presetsListed = false; }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (iconButton("##savep", Icon::Save, false, "Save this look as a preset", 1)) { name[0] = 0; ImGui::OpenPopup("##savepreset"); }
    if (ImGui::BeginPopup("##savepreset")) {
        ImGui::TextUnformatted("Name this look");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(200 * uiScale);
        const bool enter = ImGui::InputText("##pn", name, sizeof name, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if ((accentButton("Save") || enter) && name[0]) {
            std::string n;
            for (const char* c = name; *c; ++c) if (!std::strchr("<>:\"/\\|?*", *c) && uint8_t(*c) >= 32) n += *c;
            while (!n.empty() && (n.back() == '.' || n.back() == ' ')) n.pop_back();
            ensureDir(dir);
            if (!n.empty() && writeTextFile(joinPath(dir, n + ".smpreset"), saveLook(params, look))) notify("Preset saved: " + n);
            else notify("Could not save that preset. Try another name.", 5);
            presetsListed = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

static bool beginModal(const char* id, bool& open, float width) {
    if (open) { ImGui::OpenPopup(id); open = false; }
    ImGui::SetNextWindowSize(ImVec2(width, 0));
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.38f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) return false;
    ui::title(id);
    return true;
}

void App::drawOpenPopup() {
    if (beginModal("Open", askOpenPopup, 400 * uiScale)) {
        const bool project = askOpen.size() == 1 && askOpen[0].size() > 6 && askOpen[0].compare(askOpen[0].size() - 6, 6, ".smosh") == 0;
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(project ? "Open this project? It replaces what is on the timeline." : "There is already something on the timeline.");
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (!project && accentButton("Add to the timeline", ImVec2(-1, 0))) { openFiles(askOpen, false); ImGui::CloseCurrentPopup(); }
        if (ImGui::Button(project ? "Open project" : "Start fresh with it", ImVec2(-1, 0))) { openFiles(askOpen, true); ImGui::CloseCurrentPopup(); }
        if (ImGui::Button("Cancel", ImVec2(-1, 0)) || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !escUsed)) ImGui::CloseCurrentPopup();
        ImGui::TextDisabled("Ctrl+Z brings the old timeline back.");
        ImGui::EndPopup();
    }
    if (askNew && (proj.empty() || stateText() == savedState)) { askNew = false; newProject(); }
    if (beginModal("New project", askNew, 380 * uiScale)) {
        ImGui::TextUnformatted("Clear the timeline and start over?");
        ImGui::Spacing();
        if (accentButton("Start over", ImVec2(-1, 0))) { newProject(); ImGui::CloseCurrentPopup(); }
        if (ImGui::Button("Save first...", ImVec2(-1, 0)) && saveProject(false)) { newProject(); ImGui::CloseCurrentPopup(); }
        if (ImGui::Button("Cancel", ImVec2(-1, 0)) || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !escUsed)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void App::drawUpdatePopup() {
    using S = Updater::State;
    const S st = updater.state();
    if (updateQuiet && st == S::Available) {   // startup check: a note, never a popup
        updateQuiet = false;
        notify("SMEARMOSH v" + updater.info().version + " is out. Click the logo to update.", 10);
    }
    if (!beginModal("Updates", updatePopup, 460 * uiScale)) return;
    const ReleaseInfo r = updater.info();
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("You have v%s", kAppVersion);
    bool close = false;
    switch (st) {
        case S::Idle: case S::Checking: ImGui::TextUnformatted("Checking for updates..."); break;
        case S::UpToDate: ImGui::TextUnformatted("You have the newest version."); break;
        case S::Failed: ImGui::TextColored(ui::warn(), "%s", updater.error().c_str()); break;
        case S::Available: case S::Downloading: case S::Ready:
            ImGui::TextColored(ui::accent(), "Version %s is out", r.version.c_str());
            if (!r.notes.empty()) {
                ImGui::BeginChild("##notes", ImVec2(0, 200 * uiScale), ImGuiChildFlags_AlwaysUseWindowPadding);
                ImGui::PushTextWrapPos(0);
                ImGui::TextUnformatted(r.notes.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndChild();
            }
            break;
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if (st == S::Available && accentButton("Download update", ImVec2(-1, 0))) updater.download();
    if (st == S::Downloading) {
        char b[32];
        std::snprintf(b, sizeof b, "Downloading  %d%%", int(updater.progress() * 100));
        ImGui::ProgressBar(updater.progress(), ImVec2(-1, 0), b);
        if (ImGui::Button("Cancel download", ImVec2(-1, 0))) updater.cancel();
    }
    if (st == S::Ready) {
        const bool busy = exp.active || rec.isOpen();
        ImGui::BeginDisabled(busy);
        if (accentButton("Restart and update", ImVec2(-1, 0))) {
            std::string err;
            commit();
            if (runInstaller(updater.setupPath(), err)) glfwSetWindowShouldClose(win, GLFW_TRUE);
            else notify(err, 7);
        }
        ImGui::EndDisabled();
        ImGui::TextDisabled(busy ? "Finish the export or recording first." : "Windows asks for permission, then SMEARMOSH reopens.");
    }
    if (st == S::Failed && ImGui::Button("Try again", ImVec2(-1, 0))) updater.check();
    if (ImGui::Button(st == S::Available || st == S::Ready ? "Later" : "Close", ImVec2(-1, 0)) || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !escUsed)) close = true;
    if (close) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
