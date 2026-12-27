#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

static const char* kResNames = "360p\0" "540p\0" "720p\0" "1080p\0" "1440p\0";
static const char* kAspectNames = "Source\0" "16:9\0" "9:16\0" "4:3\0" "3:4\0" "1:1\0" "21:9\0";

bool accentButton(const char* label, const ImVec2& size) {
    ImGui::PushStyleColor(ImGuiCol_Button, ui::accent(0.55f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ui::accent(0.75f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ui::accent(0.95f));
    bool r = ImGui::Button(label, size);
    ImGui::PopStyleColor(3);
    return r;
}

void App::drawTopBar(float h) {
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetIO().DisplaySize.x, h));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.045f, 0.035f, 0.06f, 1));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * uiScale, 0));
    ImGui::Begin("##top", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    const float fh = ImGui::GetFrameHeight();
    const float cy = (h - fh) * 0.5f;

    const float ty = (h - ImGui::GetFontSize()) * 0.5f;
    auto next = [&](float gap, float yy) { ImGui::SameLine(0, gap * uiScale); ImGui::SetCursorPosY(yy); };

    // brand
    float icon = h - 14 * uiScale;
    ImGui::SetCursorPos(ImVec2(10 * uiScale, (h - icon) * 0.5f));
    ImGui::Image((ImTextureID)(intptr_t)iconTex, ImVec2(icon, icon));
    ImGui::PushFont(ui::gTitleFont);
    next(8, (h - ImGui::GetFontSize()) * 0.5f);
    ImGui::TextColored(ui::accent(), "SMEARMOSH");
    ImGui::PopFont();
    next(8, ty + 1 * uiScale);
    ImGui::TextDisabled("by %s", kAppAuthor);

    // menu + source controls
    next(20, cy);
    const bool newer = updater.state() == Updater::State::Available || updater.state() == Updater::State::Ready;
    if (ImGui::Button("Menu")) ImGui::OpenPopup("##menu");
    if (newer) {
        ImVec2 q = ImGui::GetItemRectMax(), o = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(q.x - 2, o.y + 2), 4.5f * uiScale, ImGui::GetColorU32(ui::accent()));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * uiScale, 10 * uiScale));
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, h - 4 * uiScale));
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
        if (ImGui::MenuItem(newer ? "Update available..." : "Check for updates")) {
            updatePopup = true; updateQuiet = false;
            if (!newer) updater.check();
        }
        if (ImGui::MenuItem("Check at startup", nullptr, settings.checkUpdates)) { settings.checkUpdates = !settings.checkUpdates; settings.save(); }
        ImGui::Separator();
        if (ImGui::MenuItem("Settings")) forceTab = TabSettings;
        if (ImGui::MenuItem("scarz.cc")) openUrl(kAppWebsite);
        ImGui::TextDisabled("SMEARMOSH v%s", kAppVersion);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    next(6, cy);
    ImGui::BeginDisabled(exp.active);
    if (accentButton("Open file...")) requestOpen(openMediaDialog());
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Photos, videos, sounds or a project (Ctrl+O)\nYou can also drag files onto the window");
    next(6, cy);
    if (ImGui::Button(camOn() ? "Stop camera" : "Camera")) startCamera();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Use the input camera chosen in Settings\n%s", camIdx >= 0 && camIdx < int(cams.size()) ? cams[camIdx].label.c_str() : "(none selected)");
    ImGui::EndDisabled();
    next(14, ty);
    const float rightW = 96 * uiScale * 4 + 130 * uiScale;
    const float room = ImGui::GetWindowWidth() - ImGui::GetCursorPosX() - rightW;
    std::string what = camOn() ? "CAMERA  " + camera.name() : "";
    if (!camOn() && !proj.empty()) {
        const size_t k = projectPath.find_last_of("/\\");
        what = projectPath.empty() ? "Unsaved project" : projectPath.substr(k == std::string::npos ? 0 : k + 1);
    }
    while (what.size() > 4 && ImGui::CalcTextSize(what.c_str()).x > room) { what.resize(what.size() - 4); while (!what.empty() && (what.back() & 0xC0) == 0x80) what.pop_back(); if (!what.empty() && uint8_t(what.back()) >= 0xC0) what.pop_back(); what += "..."; }
    if (room > 60 * uiScale) ImGui::TextDisabled("%s", what.c_str());

    // right side: actions + fps
    const float bw = 96 * uiScale;
    const float fpsW = ImGui::CalcTextSize("000.0 FPS").x;
    const float gap = 4 * uiScale;
    float x = ImGui::GetWindowWidth() - 12 * uiScale - fpsW - 16 * uiScale - bw * 4 - gap * 3;
    ImGui::SameLine();
    ImGui::SetCursorPos(ImVec2(std::max(x, ImGui::GetCursorPosX() + 10), cy));
    ImGui::BeginDisabled(exp.active);
    if (ImGui::Button("Save PNG", ImVec2(bw, 0))) savePngNow();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Snapshot of the current frame (Ctrl+S)");
    bool recOn = rec.isOpen();
    if (recOn) {
        float blink = 0.6f + 0.4f * std::sin(float(glfwGetTime()) * 6.0f);
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f * blink, 0.1f, 0.2f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.9f, 0.15f, 0.25f, 1));
    }
    char recLabel[48];
    if (recOn) {
        int sec = int(glfwGetTime() - recStart);
        std::snprintf(recLabel, sizeof recLabel, "STOP %02d:%02d###rec", sec / 60, sec % 60);
    } else std::snprintf(recLabel, sizeof recLabel, "Record###rec");
    next(4, cy);
    if (ImGui::Button(recLabel, ImVec2(bw, 0))) toggleRecording();
    if (recOn) ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Record the live preview to MP4, with sound (Ctrl+Shift+R)");
    next(4, cy);
    ImGui::BeginDisabled(!settings.clipBuffer);
    if (replay.saving()) ImGui::Button("Saving...###clip", ImVec2(bw, 0));
    else if (ImGui::Button("Clip###clip", ImVec2(bw, 0))) openClipPopup = true;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip(settings.clipBuffer ? "Save the last 5 s to 2 min of the preview (Ctrl+K)"
                                              : "Clip buffer is off (Settings)");
    ImGui::EndDisabled();
    next(4, cy);
    ImGui::BeginDisabled(exp.active || proj.empty() || camOn());
    if (accentButton("Export", ImVec2(bw, 0))) startExport();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Render the whole timeline (Ctrl+E).\nOptions in the Output tab.");

    float fps = ImGui::GetIO().Framerate;
    ImVec4 fc = fps >= 50 ? ImVec4(0.5f, 1, 0.6f, 1) : fps >= 25 ? ImVec4(1, 0.85f, 0.4f, 1) : ImVec4(1, 0.4f, 0.4f, 1);
    next(16, ty);
    ImGui::TextColored(fc, "%5.1f FPS", fps);

    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
}

void App::drawClipPopup() {
    if (openClipPopup) { ImGui::OpenPopup("Save clip"); openClipPopup = false; }
    ImGui::SetNextWindowSize(ImVec2(360 * uiScale, 0));
    ImVec2 c(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.35f);
    ImGui::SetNextWindowPos(c, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Save clip", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) return;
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
        if (accentButton(opts[i].label, ImVec2(bw, 0))) { saveClip(opts[i].secs); ImGui::CloseCurrentPopup(); }
        if (!enough) ImGui::PopStyleColor();
        if (!enough && ImGui::IsItemHovered()) ImGui::SetTooltip("Only %d s buffered so far: the clip will be shorter", int(have));
    }
    ImGui::Spacing();
    ImGui::Separator();
    ui::sliderRow("Custom", &clipCustom, 5.0f, float(kClipMaxSeconds), 45.0f, "%.0f s");
    float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button("Cancel", ImVec2(half, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    if (accentButton("Save custom", ImVec2(half, 0))) { saveClip(clipCustom); ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

void App::tabStyle() {
    const auto& sets = charsets();
    presetRow();
    if (ui::section("ASCII", &params.asciiOn)) {
        ui::rowLabel("Characters");
        if (ImGui::BeginCombo("##cs", sets[look.charset].name)) {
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
        std::snprintf(fmt, sizeof fmt, "%%.2f  (%dpx)", ch);
        ui::sliderRow("Detail", &params.detail, 0.0f, 1.0f, 0.6f, fmt, "Size of each character cell");
        ui::sliderRow("Ignore black", &params.asciiBlack, 0.0f, 0.6f, 0.12f, "%.2f",
                      "Areas darker than this get no characters, so only the subject is drawn");
        ui::rowLabel("Color");
        const char* cm[] = {"Mono", "Source"};
        ui::segmented("acol", &params.asciiColor, cm, 2);
        if (params.asciiColor == 0) ui::colorRow("Ink", params.asciiInk);
    }

    if (ui::section("DITHER", &params.ditherOn)) {
        ui::rowLabel("Pattern");
        if (ImGui::BeginCombo("##dt", ditherTypeName(params.ditherType))) {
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
        if (params.asciiOn) ImGui::TextDisabled("ASCII is drawn on top of the dither.");
    }

    ui::section("CANVAS");
    ui::colorRow("Background", params.bg);
    ui::rowLabel("Invert", params.invert);
    ImGui::Checkbox("##inv", &params.invert);
    ImGui::SameLine();
    ImGui::TextDisabled("swap dark / bright");
    if (!params.asciiOn && !params.ditherOn)
        ImGui::TextColored(ImVec4(1, 0.8f, 0.4f, 1), "ASCII and Dither are off: showing effects only.");
    ImGui::Spacing();
    if (ImGui::Button("Reset style", ImVec2(-1, 0))) {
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
    const float resetX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 110 * uiScale;
    ImGui::AlignTextToFramePadding();
    if (active) ImGui::TextColored(ui::accent(), "%d effect%s active", active, active == 1 ? "" : "s");
    else ImGui::TextDisabled("No effects active");
    ImGui::SameLine(resetX);
    if (ImGui::Button("Reset all", ImVec2(110 * uiScale, 0))) resetEffects(params);

    ui::section("TONE");
    ui::sliderRow("Brightness", &params.brightness, -1.0f, 1.0f, d.brightness);
    ui::sliderRow("Contrast", &params.contrast, 0.0f, 3.0f, d.contrast);
    ui::sliderRow("Gamma", &params.gamma, 0.2f, 3.0f, d.gamma);
    ui::sliderRow("Saturation", &params.saturation, 0.0f, 3.0f, d.saturation);
    ui::sliderRow("Hue shift", &params.hueShift, -180.0f, 180.0f, d.hueShift, "%.0f deg");
    ui::rangeRow("Luminance", &params.lumLo, &params.lumHi, 0.0f, 1.0f, d.lumLo, d.lumHi,
                 "Black point / white point. Squeeze the range to punch up the art.");
    ui::sliderRow("Threshold", &params.threshold, 0.0f, 1.0f, d.threshold, "%.2f", "Anything darker than this goes black (0 = off)");

    ui::section("DETAIL");
    ui::sliderRow("Blur", &params.blur, 0.0f, 1.0f, d.blur);
    ui::sliderRow("Sharpen", &params.sharpen, 0.0f, 2.0f, d.sharpen);

    ui::section("LIGHT");
    ui::sliderRow("Glow", &params.glow, 0.0f, 2.0f, d.glow, "%.2f", "Bright areas bleed light");
    ui::sliderRow("Glow radius", &params.glowRadius, 0.0f, 1.0f, d.glowRadius);
    ui::sliderRow("Sparkle", &params.sparkle, 0.0f, 1.0f, d.sparkle, "%.2f", "Twinkling glints on bright spots");
    ImGui::BeginDisabled(params.sparkle <= 0);
    ui::sliderRow("Sparkle size", &params.sparkleSize, 0.0f, 1.0f, d.sparkleSize);
    ImGui::EndDisabled();
    ui::sliderRow("Pulse", &params.pulse, 0.0f, 1.0f, d.pulse, "%.2f", "Beat-synced brightness + glow flash");
    ImGui::BeginDisabled(params.pulse <= 0);
    ui::sliderRow("Pulse BPM", &params.pulseBpm, 40.0f, 200.0f, d.pulseBpm, "%.0f bpm");
    ui::rowLabel("Velocity", params.pulseShape != d.pulseShape);
    {
        const char* shapes[] = {"Smooth", "Bouncy", "Aggressive"};
        ui::segmented("pshape", &params.pulseShape, shapes, 3);
    }
    ImGui::EndDisabled();

    ui::section("MOTION & GLITCH");
    ui::sliderRow("Stutter", &params.stutter, 0.0f, 1.0f, d.stutter, "%.2f", "Randomly freezes frames");
    ui::sliderRow("Glitch", &params.glitch, 0.0f, 1.0f, d.glitch, "%.2f", "Slice offsets + RGB split");
    ui::sliderRow("Noise", &params.noise, 0.0f, 1.0f, d.noise, "%.2f", "Film grain");
}

void App::tabOutput() {
    const bool locked = rec.isOpen() || exp.active;
    ui::section("FRAME");
    ImGui::BeginDisabled(locked);
    ui::rowLabel("Resolution");
    ImGui::Combo("##res", &resIdx, kResNames);
    ui::rowLabel("Aspect");
    ImGui::Combo("##asp", &aspectIdx, kAspectNames);
    ui::rowLabel("Frame rate");
    {
        static const int rates[] = {12, 15, 24, 25, 30, 50, 60};
        char cur[16];
        std::snprintf(cur, sizeof cur, "%d fps", proj.fps);
        if (ImGui::BeginCombo("##pfps", cur)) {
            for (int r : rates) {
                char b[16];
                std::snprintf(b, sizeof b, "%d fps", r);
                if (ImGui::Selectable(b, r == proj.fps)) { proj.fps = r; dirty = true; }
            }
            ImGui::EndCombo();
        }
    }
    ImGui::EndDisabled();
    ui::rowLabel("Framing");
    const char* fit[] = {"Fit", "Fill (crop)"};
    ui::segmented("fit", &params.fill, fit, 2);
    ImGui::TextDisabled("Output: %d x %d%s", outW, outH, locked ? "  (locked while recording)" : "");

    bool vOn = vcam->running();
    ui::section("VIRTUAL CAMERA", &vOn);
    if (vcamState == VcamSetup::NotInstalled || vcamState == VcamSetup::Unsupported) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(ImVec4(1, 0.8f, 0.45f, 1), "%s", vcamStateText.c_str());
        ImGui::PopTextWrapPos();
        if (vcamState == VcamSetup::NotInstalled && accentButton("Install virtual camera", ImVec2(-1, 0))) {
            std::string err;
            if (vcamInstall(err)) notify("Virtual camera installed. Turn it on above.", 6);
            else notify(err, 7);
            refreshVcamState();
        }
    }
    if (vOn != vcam->running()) {
        if (vOn) {
            std::string err;
            if (vcam->start(outW, outH, 30, settings.vcamName, err)) vcamMsg = "Live on " + vcam->deviceName();
            else vcamMsg = err;
        } else { vcam->stop(); vcamMsg.clear(); }
    }
    ImGui::TextDisabled("Shows up as \"%s\" (rename in Settings)", settings.vcamName.c_str());
    if (vcamState == VcamSetup::Installed) {
        if (ImGui::SmallButton("Reinstall")) {
            std::string err;
            if (vcamInstall(err)) notify("Virtual camera reinstalled", 5); else notify(err, 7);
            refreshVcamState();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Uninstall")) {
            if (vcam->running()) vcam->stop();
            std::string err;
            if (vcamUninstall(err)) notify("Virtual camera removed", 5); else notify(err, 7);
            refreshVcamState();
        }
    }
    if (!vcamMsg.empty()) {
        ImGui::PushTextWrapPos(0);
        if (vcam->running()) ImGui::TextColored(ImVec4(0.5f, 1, 0.6f, 1), "%s", vcamMsg.c_str());
        else ImGui::TextColored(ImVec4(1, 0.7f, 0.4f, 1), "%s", vcamMsg.c_str());
        ImGui::PopTextWrapPos();
    }

    ui::section("RECORD PREVIEW");
    ImGui::BeginDisabled(rec.isOpen());
    ui::rowLabel("Frame rate");
    int fpsSel = settings.recordFps == 60 ? 1 : 0;
    const char* fpsItems[] = {"30 fps", "60 fps"};
    if (ui::segmented("rfps", &fpsSel, fpsItems, 2)) { settings.recordFps = fpsSel ? 60 : 30; settings.save(); }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(exp.active);
    if (rec.isOpen()) {
        int s = int(glfwGetTime() - recStart);
        char b[64];
        std::snprintf(b, sizeof b, "Stop recording  %02d:%02d", s / 60, s % 60);
        if (ImGui::Button(b, ImVec2(-1, 0))) toggleRecording();
    } else if (accentButton("Start recording", ImVec2(-1, 0))) toggleRecording();
    ImGui::EndDisabled();
    ImGui::TextDisabled("Captures exactly what the preview shows.");

    ui::section("EXPORT");
    ImGui::BeginDisabled(exp.active);
    ui::rowLabel("Format");
    const char* f[] = {"MP4", "GIF", "PNG"};
    ui::segmented("fmt", &exportFormat, f, 3);
    if (exportFormat == 0) {
        ui::rowLabel("Quality");
        const char* q[] = {"Small", "High", "Best"};
        if (ui::segmented("qual", &settings.exportQuality, q, 3)) settings.save();
    } else if (exportFormat == 1) {
        ui::rowLabel("GIF rate");
        const char* fr[] = {"10", "15", "20", "25"};
        ui::segmented("giffps", &gifFpsIdx, fr, 4);
        ui::rowLabel("GIF width");
        const char* gw[] = {"320", "480", "640", "Full"};
        ui::segmented("gifw", &gifWidthIdx, gw, 4);
    }
    ImGui::EndDisabled();
    ImGui::PushTextWrapPos(0);
    if (camOn()) ImGui::TextDisabled("Live camera: use Record or Clip.");
    else if (proj.empty()) ImGui::TextDisabled("Open a photo or video first.");
    else if (exportFormat == 2) ImGui::TextDisabled("Saves the frame under the playhead.");
    else {
        double a, b;
        range(a, b);
        if (inPt > 0 || outPt > 0) ImGui::TextColored(ui::accent(), "From %s to %s (In / Out on the timeline)", fmtTime(a).c_str(), fmtTime(b).c_str());
        else ImGui::TextDisabled("Whole timeline, %s. Press I and O to export only part of it.", fmtTime(b).c_str());
        if (exportFormat == 1) ImGui::TextDisabled("GIFs have no sound and get big fast.");
    }
    ImGui::PopTextWrapPos();
    if (exp.active) {
        const float frac = std::min(1.0f, float(double(exp.done) / double(exp.total)));
        char ov[64];
        const double left = exp.done > 5 ? (glfwGetTime() - exp.began) / double(exp.done) * double(exp.total - exp.done) : 0;
        std::snprintf(ov, sizeof ov, "%d%%   %s left", int(frac * 100), fmtTime(left, false).c_str());
        ImGui::ProgressBar(frac, ImVec2(-1, 0), ov);
        if (ImGui::Button("Cancel export", ImVec2(-1, 0))) finishExport(true);
    } else {
        ImGui::BeginDisabled(proj.empty() || camOn());
        if (accentButton("Export", ImVec2(-1, 0))) startExport();
        ImGui::EndDisabled();
    }
    ImGui::BeginDisabled(exp.active);
    if (ImGui::Button("Save PNG snapshot", ImVec2(-1, 0))) savePngNow();
    ImGui::EndDisabled();

    ImGui::Spacing();
    ImGui::TextDisabled("Saving to:");
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(settings.exportDir.c_str());
    ImGui::PopTextWrapPos();
    if (ImGui::SmallButton("Open folder")) revealFolder(exportDir());
    ImGui::SameLine();
    if (ImGui::SmallButton("Change...")) forceTab = TabSettings;
}

void App::tabSettings() {
    ui::section("EXPORT FOLDER");
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(settings.exportDir.c_str());
    ImGui::PopTextWrapPos();
    float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button("Browse...", ImVec2(half, 0))) {
        std::string p = pickFolderDialog(settings.exportDir);
        if (!p.empty()) { settings.exportDir = p; settings.save(); notify("Export folder: " + p); }
    }
    ImGui::SameLine();
    if (ImGui::Button("Open", ImVec2(half, 0))) revealFolder(exportDir());

    ui::section("INPUT CAMERA");
    if (!camsListed) { refreshCameras(); camsListed = true; }
    ui::rowLabel("Camera");
    const char* cur = (camIdx >= 0 && camIdx < int(cams.size())) ? cams[camIdx].label.c_str() : "(none found)";
    if (ImGui::BeginCombo("##cam", cur)) {
        for (int i = 0; i < int(cams.size()); ++i)
            if (ImGui::Selectable(cams[i].label.c_str(), i == camIdx)) {
                camIdx = i;
                settings.cameraLabel = cams[i].label;
                settings.save();
            }
        ImGui::EndCombo();
    }
    if (ImGui::Button("Refresh list", ImVec2(half, 0))) {
        refreshCameras();
        notify(std::to_string(cams.size()) + " camera(s) found");
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(cams.empty() || exp.active);
    if (accentButton(camOn() ? "Stop camera" : "Start camera", ImVec2(half, 0))) startCamera();
    ImGui::EndDisabled();

    ui::section("VIRTUAL CAMERA");
    ui::rowLabel("Name");
    static char nameBuf[64] = "";
    static bool init = false;
    if (!init) { std::snprintf(nameBuf, sizeof nameBuf, "%s", settings.vcamName.c_str()); init = true; }
    if (ImGui::InputText("##vname", nameBuf, sizeof nameBuf)) {
        if (nameBuf[0]) { settings.vcamName = nameBuf; settings.save(); }
    }
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("How the camera appears in OBS, Discord, etc. Restart the virtual camera to apply.");
    ImGui::PopTextWrapPos();

    bool clipOn = settings.clipBuffer;
    ui::section("CLIP BUFFER", &clipOn);
    if (clipOn != settings.clipBuffer) {
        settings.clipBuffer = clipOn;
        settings.save();
        if (clipOn) startReplay(); else replay.stop();
    }
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Keeps the last 2 minutes of the preview ready so the Clip button can save 5 s - 2 min. "
                        "Uses ~100 MB of memory at 720p.");
    ImGui::PopTextWrapPos();

    ui::section("PERFORMANCE");
    ui::rowLabel("VSync");
    if (ImGui::Checkbox("##vs", &settings.vsync)) { glfwSwapInterval(settings.vsync ? 1 : 0); settings.save(); }
    ImGui::SameLine();
    ImGui::TextDisabled(settings.vsync ? "capped to monitor" : "uncapped");
    ui::rowLabel("CPU renderer");
    if (ImGui::Checkbox("##cpu", &settings.forceCpu)) settings.save();
    ImGui::SameLine();
    ImGui::TextDisabled("next launch");
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Renderer: %s", rendererName.c_str());
    ImGui::PopTextWrapPos();

    ui::section("ABOUT");
    ImGui::TextColored(ui::accent(), "SMEARMOSH");
    ImGui::SameLine();
    ImGui::TextDisabled("v%s", kAppVersion);
    ImGui::Text("Developed by %s", kAppAuthor);
    if (accentButton("Check for updates", ImVec2(-1, 0))) { updatePopup = true; updateQuiet = false; updater.check(); }
    if (ImGui::SmallButton("scarz.cc")) openUrl(kAppWebsite);
    ImGui::SameLine();
    if (ImGui::SmallButton("Third-party licenses")) revealFolder(joinPath(exeDirPath(), "licenses"));
    ImGui::TextDisabled("Font: JetBrains Mono (SIL OFL 1.1)");
    ui::section("SHORTCUTS");
    ImGui::TextDisabled("Same keys as CapCut on PC.");
    static const char* keys[][2] = {
        {"Space", "Play / pause"}, {"J  K  L", "Back, stop, forward (again = faster)"}, {"Left / Right", "One frame (Shift = 5)"},
        {"Up / Down", "Previous / next cut"}, {"Home / End", "Start / end"}, {"Ctrl+B", "Split at the playhead"},
        {"Ctrl+Shift+B", "Split every track"}, {"A / B", "Select tool / split tool"}, {"Q / W", "Delete left / right of the playhead"},
        {"Delete", "Delete"}, {"[  ]", "Select everything left / right"}, {"Ctrl+Z", "Undo"}, {"Ctrl+Shift+Z", "Redo"},
        {"Ctrl+C X V D", "Copy, cut, paste, duplicate"}, {"Ctrl+A", "Select all"}, {"V", "Clip on / off"}, {"N", "Snapping"},
        {"P", "Main track magnet"}, {"~", "Linked blocks follow clips"}, {"S", "Preview under the mouse"}, {"M", "Marker"},
        {"I / O / X", "In, Out, clear range"}, {"Ctrl+R", "Speed"}, {"Ctrl+Shift+S", "Separate the sound"},
        {"Ctrl+wheel", "Zoom the timeline"}, {"Ctrl +  -", "Zoom the timeline"}, {"Shift+Z", "Fit the timeline"},
        {"Ctrl+O / I", "Open / import"}, {"Ctrl+E", "Export"}, {"Ctrl+S", "Save PNG"}, {"Ctrl+Shift+R", "Record"},
        {"T", "Tap a syllable (lyrics)"}, {"Ctrl+K", "Clip"}, {"F", "Fit the preview"}};
    if (ImGui::BeginTable("##keys", 2, ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthFixed, 118 * uiScale);
        ImGui::TableSetupColumn("d");
        for (auto& k : keys) {
            ImGui::TableNextRow(); ImGui::TableNextColumn();
            ImGui::TextUnformatted(k[0]); ImGui::TableNextColumn();
            ImGui::PushTextWrapPos(0); ImGui::TextDisabled("%s", k[1]); ImGui::PopTextWrapPos();
        }
        ImGui::EndTable();
    }
}

void App::drawSidePanel(float x, float y, float w, float h) {
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::Begin("##side", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PushFont(ui::gSmallFont);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(3 * uiScale, 6 * uiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(2 * uiScale, 4 * uiScale));
    if (ImGui::BeginTabBar("##tabs", ImGuiTabBarFlags_FittingPolicyResizeDown)) {
        const char* names[] = {"MEDIA", "LYRICS", "TIMED FX", "STYLE", "EFFECTS", "OUTPUT", "SETTINGS"};
        for (int i = 0; i < TabCount; ++i) {
            ImGuiTabItemFlags f = (forceTab == i) ? ImGuiTabItemFlags_SetSelected : 0;
            if (ImGui::BeginTabItem(names[i], nullptr, f)) {
                ImGui::BeginChild("##scroll", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
                curTab = i;
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8 * uiScale, 5 * uiScale));
                ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(6 * uiScale, 4 * uiScale));
                ImGui::PopFont();
                switch (i) {
                    case TabMedia: tabMedia(); break;
                    case TabLyrics: tabLyrics(); break;
                    case TabTimed: tabTimed(); break;
                    case TabStyle: tabStyle(); break;
                    case TabEffects: tabEffects(); break;
                    case TabOutput: tabOutput(); break;
                    case TabSettings: tabSettings(); break;
                }
                ImGui::PopStyleVar(2);
                ImGui::PushFont(ui::gSmallFont);
                ImGui::Dummy(ImVec2(0, 8));
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
        }
        forceTab = -1;
        ImGui::EndTabBar();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
    ImGui::End();
}

void App::drawPreview(float x, float y, float w, float h) {
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.018f, 0.015f, 0.025f, 1));
    ImGui::Begin("##preview", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0(x, y), p1(x + w, y + h);
    const float pad = 24 * uiScale;
    const float barH = ImGui::GetFrameHeight() + 16 * uiScale;
    const ImVec2 area(w - pad * 2, h - pad * 2 - barH);

    // subtle dot grid backdrop
    const float g = 24 * uiScale;
    for (float gy = y + std::fmod(pan.y, g); gy < y + h; gy += g)
        for (float gx = x + std::fmod(pan.x, g); gx < x + w; gx += g)
            dl->AddRectFilled(ImVec2(gx, gy), ImVec2(gx + 1.5f, gy + 1.5f), IM_COL32(60, 45, 75, 120));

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
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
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
    dl->PushClipRect(p0, ImVec2(p1.x, p1.y - barH), true);
    dl->AddRectFilled(ImVec2(i0.x + 6, i0.y + 8), ImVec2(i1.x + 6, i1.y + 8), IM_COL32(0, 0, 0, 110), 4);
    unsigned tex = useGpu ? gpu.outputTexture() : cpuTex;
    dl->AddImage((ImTextureID)(intptr_t)tex, i0, i1, ImVec2(0, 1), ImVec2(1, 0));
    dl->AddRect(ImVec2(i0.x - 1, i0.y - 1), ImVec2(i1.x + 1, i1.y + 1), IM_COL32(120, 70, 150, 90));
    const bool blank = !camOn() && proj.empty();
    if (blank) {
        const char* msg = "Drop photos, videos or music here";
        ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), msg);
    }
    if (exp.active) {
        char b[64];
        std::snprintf(b, sizeof b, "EXPORTING  %d%%", int(100 * exp.done / std::max<int64_t>(1, exp.total)));
        ImVec2 ts = ImGui::CalcTextSize(b);
        dl->AddRectFilled(ImVec2(x + 12, y + 12), ImVec2(x + 28 + ts.x, y + 20 + ts.y), IM_COL32(20, 10, 30, 210), 5);
        dl->AddText(ImVec2(x + 20, y + 16), ImGui::GetColorU32(ui::accent()), b);
    }
    dl->PopClipRect();

    if (blank && zoom == 1) {
        static double look0 = -10;
        static bool have = false;
        const std::string autosave = joinPath(configDir(), "autosave.smosh");
        if (glfwGetTime() - look0 > 2) { look0 = glfwGetTime(); have = fileExists(autosave); }
        const float bw = 200 * uiScale;
        ImGui::SetCursorScreenPos(ImVec2(center.x - (have ? bw + 4 : bw * 0.5f), center.y + 26 * uiScale));
        if (accentButton("Open file...##mid", ImVec2(bw, 0))) requestOpen(openMediaDialog());
        if (have) {
            ImGui::SameLine(0, 8);
            if (ImGui::Button("Restore last project", ImVec2(bw, 0))) loadProjectFile(autosave, true);
        }
    }

    // ---- bottom bar: left = aspect/framing/playback, right = zoom ----
    float by = h - barH;
    dl->AddRectFilled(ImVec2(x, y + by), p1, IM_COL32(14, 11, 20, 255));
    dl->AddLine(ImVec2(x, y + by), ImVec2(x + w, y + by), IM_COL32(60, 40, 75, 255));
    float cy = by + (barH - ImGui::GetFrameHeight()) * 0.5f;
    ImGui::SetCursorPos(ImVec2(12 * uiScale, cy));
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Aspect");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90 * uiScale);
    ImGui::BeginDisabled(rec.isOpen() || exp.active);
    ImGui::Combo("##aspect2", &aspectIdx, kAspectNames);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(70 * uiScale);
    ImGui::Combo("##fit2", &params.fill, "Fit\0Fill\0");

    float zw = 150 * uiScale;
    float rx = w - 12 * uiScale - zw - 52 * uiScale - 44 * uiScale - ImGui::GetStyle().ItemSpacing.x * 3;
    ImGui::SameLine();
    ImGui::SetCursorPos(ImVec2(std::max(rx, ImGui::GetCursorPosX() + 10), cy));
    if (ImGui::Button("Fit", ImVec2(44 * uiScale, 0))) { zoom = 1; pan = ImVec2(0, 0); }
    ImGui::SameLine();
    float logz = std::log2(zoom);
    ImGui::SetNextItemWidth(zw);
    if (ImGui::SliderFloat("##zoom", &logz, std::log2(0.1f), std::log2(16.0f), "", ImGuiSliderFlags_NoInput)) zoom = std::exp2(logz);
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { zoom = 1; pan = ImVec2(0, 0); }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Zoom (mouse wheel works too)\nDrag the art to move it, double-click to reset");
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%4.0f%%", s * 100.0f * (outW > 0 ? 1.0f : 0.0f));

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

void App::drawStatusBar(float y, float w, float h) {
    ImGui::SetNextWindowPos(ImVec2(0, y));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * uiScale, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.03f, 0.025f, 0.04f, 1));
    ImGui::Begin("##status", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PushFont(ui::gSmallFont);
    ImGui::SetCursorPosY((h - ImGui::GetFontSize()) * 0.5f);
    if (glfwGetTime() < toastUntil) ImGui::TextColored(ImVec4(0.95f, 0.8f, 1, 1), "%s", toast.c_str());
    else ImGui::TextDisabled("Ready");
    char right[160];
    std::snprintf(right, sizeof right, "%s  |  %d x %d  |  render %.2f ms%s%s", useGpu ? "GPU" : "CPU", outW, outH, renderMs,
                  vcam->running() ? "  |  VCAM ON" : "", rec.isOpen() ? "  |  REC" : "");
    ImVec2 ts = ImGui::CalcTextSize(right);
    ImGui::SameLine(w - ts.x - 12 * uiScale);
    ImGui::TextDisabled("%s", right);
    ImGui::PopFont();
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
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
    const float save = 58 * uiScale;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - save - ImGui::GetStyle().ItemSpacing.x);
    if (ImGui::BeginCombo("##preset", "Choose a look...")) {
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
    if (ImGui::Button("Save##preset", ImVec2(save, 0))) { name[0] = 0; ImGui::OpenPopup("##savepreset"); }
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
    return ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings);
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
        if (ImGui::Button("Cancel", ImVec2(-1, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::TextDisabled("Ctrl+Z brings the old timeline back.");
        ImGui::EndPopup();
    }
    if (askNew && (proj.empty() || stateText() == savedState)) { askNew = false; newProject(); }
    if (beginModal("New project", askNew, 380 * uiScale)) {
        ImGui::TextUnformatted("Clear the timeline and start over?");
        ImGui::Spacing();
        if (accentButton("Start over", ImVec2(-1, 0))) { newProject(); ImGui::CloseCurrentPopup(); }
        if (ImGui::Button("Save first...", ImVec2(-1, 0)) && saveProject(false)) { newProject(); ImGui::CloseCurrentPopup(); }
        if (ImGui::Button("Cancel", ImVec2(-1, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void App::drawUpdatePopup() {
    using S = Updater::State;
    const S st = updater.state();
    if (updateQuiet && st == S::Available) {   // startup check: a note, never a popup
        updateQuiet = false;
        notify("SMEARMOSH v" + updater.info().version + " is out. Open Menu to update.", 10);
    }
    if (!beginModal("Updates", updatePopup, 460 * uiScale)) return;
    const ReleaseInfo r = updater.info();
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("You have v%s", kAppVersion);
    bool close = false;
    switch (st) {
        case S::Idle: case S::Checking: ImGui::TextUnformatted("Checking for updates..."); break;
        case S::UpToDate: ImGui::TextUnformatted("You have the newest version."); break;
        case S::Failed: ImGui::TextColored(ImVec4(1, 0.7f, 0.45f, 1), "%s", updater.error().c_str()); break;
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
    if (ImGui::Button(st == S::Available || st == S::Ready ? "Later" : "Close", ImVec2(-1, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) close = true;
    if (close) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
