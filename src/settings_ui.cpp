// Panels that open on top: settings (themes first), export, cameras.
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

static const char* kResNames = "360p\0" "540p\0" "720p\0" "1080p\0" "1440p\0";

void App::setTheme(const ui::Theme& t) {
    themeNow = t;
    ui::applyTheme(t, uiScale);
}

// ---------------------------------------------------------------------------
// A small picture of the app in a theme's colors.
static void themeCard(ImDrawList* dl, ImVec2 p, ImVec2 q, const ui::Theme& t, float S) {
    auto col = [](const float* c, float a = 1, float k = 1) { return ImGui::GetColorU32(ImVec4(std::min(1.0f, c[0] * k), std::min(1.0f, c[1] * k), std::min(1.0f, c[2] * k), a)); };
    const float rd = 10 * S;
    dl->AddRectFilled(p, q, col(t.back), rd);
    for (int k = 0; k < 2; ++k) {   // two soft lights from opposite corners
        const int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(p, q, col(k ? t.second : t.accent, k ? 0.5f : 0.30f), rd);
        const ImVec2 at = k ? q : p;
        const float reach = (q.x - p.x) * 0.8f;
        for (int i = v0; i < dl->VtxBuffer.Size; ++i) {
            ImDrawVert& v = dl->VtxBuffer[i];
            const float d = std::sqrt((v.pos.x - at.x) * (v.pos.x - at.x) + (v.pos.y - at.y) * (v.pos.y - at.y)), f = std::max(0.0f, 1 - d / reach);
            v.col = (v.col & ~IM_COL32_A_MASK) | (ImU32(float(v.col >> IM_COL32_A_SHIFT & 255) * f) << IM_COL32_A_SHIFT);
        }
    }
    const float in = 7 * S, w = q.x - p.x, r = std::min(t.round * 0.32f, 7.0f) * S;
    const ImVec2 a(p.x + in, p.y + in), b(p.x + w * 0.62f, q.y - in), c(b.x + 5 * S, a.y), d(q.x - in, b.y);
    dl->AddRectFilled(a, b, col(t.glass, 0.72f), r);
    dl->AddRectFilled(c, d, col(t.glass, 0.72f), r);
    dl->AddRectFilled(ImVec2(a.x + 7 * S, a.y + 9 * S), ImVec2(b.x - 16 * S, a.y + 12 * S), col(t.text, 0.85f), 2 * S);
    dl->AddRectFilled(ImVec2(a.x + 7 * S, a.y + 17 * S), ImVec2(b.x - 28 * S, a.y + 20 * S), col(t.text, 0.4f), 2 * S);
    dl->AddRectFilled(ImVec2(a.x + 7 * S, b.y - 13 * S), ImVec2(a.x + 30 * S, b.y - 7 * S), col(t.accent), 3 * S);
    dl->AddCircleFilled(ImVec2((c.x + d.x) * 0.5f, (c.y + d.y) * 0.5f), 7 * S, col(t.accent));
}

void App::pageThemes() {
    const float S = uiScale, gap = 10 * S, full = ImGui::GetContentRegionAvail().x;
    ui::Theme own;
    const bool haveOwn = ui::themeFromText(settings.themeOwn, own);
    const int n = ui::themeCount() + (haveOwn ? 1 : 0), cols = 4;
    const float w = std::floor((full - gap * (cols - 1)) / cols), h = 62 * S;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (int i = 0; i < n; ++i) {
        const bool mine = i == ui::themeCount();
        const ui::Theme& t = mine ? own : ui::themePreset(i);
        const std::string name = mine ? "Yours" : t.name;
        if (i % cols) ImGui::SameLine(0, gap);
        ImGui::PushID(i);
        const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
        const bool on = settings.theme == name;
        if (ImGui::InvisibleButton("##t", ImVec2(w, h + 24 * S)) && !on) { settings.theme = name; settings.save(); setTheme(t); }
        const bool hov = ImGui::IsItemHovered();
        if (on || hov) {
            dl->PushClipRect(ImVec2(p.x - 6 * S, p.y - 6 * S), ImVec2(q.x + 6 * S, q.y + 6 * S));
            dl->AddRect(ImVec2(p.x - 3 * S, p.y - 3 * S), ImVec2(q.x + 3 * S, q.y + 3 * S), on ? ui::accentU() : ui::ink(0.35f), 13 * S, 0, 2 * S);
            dl->PopClipRect();
        }
        themeCard(dl, p, q, t, S);
        const ImVec2 ts = ImGui::CalcTextSize(name.c_str());
        dl->AddText(ImVec2(std::floor(p.x + (w - ts.x) * 0.5f), q.y + 5 * S), on ? ui::ink() : ImGui::GetColorU32(ImGuiCol_TextDisabled), name.c_str());
        ImGui::PopID();
    }

    ui::Theme t = themeNow;
    bool ch = false;
    const float half = std::floor((full - 24 * S) * 0.5f);
    ImGui::Dummy(ImVec2(0, 2 * S));
    ImGui::BeginChild("##colors", ImVec2(half, 0), ImGuiChildFlags_AutoResizeY);
    ui::section("Colors");
    ch |= ui::colorRow("Accent", t.accent);
    ch |= ui::colorRow("Second color", t.second);
    ch |= ui::colorRow("Text", t.text);
    ch |= ui::colorRow("Glass", t.glass);
    ch |= ui::colorRow("Background", t.back);
    ImGui::EndChild();
    ImGui::SameLine(0, 24 * S);
    ImGui::BeginChild("##glass", ImVec2(half, 0), ImGuiChildFlags_AutoResizeY);
    ui::section("Glass");
    ui::Theme d = ui::themePreset(0);
    for (int i = 0; i < ui::themeCount(); ++i) if (ui::themePreset(i).name == settings.theme) d = ui::themePreset(i);
    float pc[4] = {t.blur * 100, t.clear * 100, t.light * 100, t.glow * 100};
    ImGui::BeginDisabled(!glassOk);
    ch |= ui::sliderRow("Blur", &pc[0], 0, 100, d.blur * 100, "%.0f%%", "How soft your art looks through the panels");
    ch |= ui::sliderRow("See-through", &pc[1], 0, 100, d.clear * 100, "%.0f%%", "How much of it shows");
    ch |= ui::sliderRow("Brightness", &pc[2], 0, 200, d.light * 100, "%.0f%%", "How strongly your art lights the window");
    ImGui::EndDisabled();
    ch |= ui::sliderRow("Corners", &t.round, 0, 28, d.round, "%.0f");
    ch |= ui::sliderRow("Glow", &pc[3], 0, 100, d.glow * 100, "%.0f%%", "Light around buttons and switches that are on");
    ImGui::EndChild();
    if (ch) {
        t.blur = pc[0] / 100; t.clear = pc[1] / 100; t.light = pc[2] / 100; t.glow = pc[3] / 100;
        t.name = settings.theme = "Yours";
        settings.themeOwn = ui::themeText(t);
        setTheme(t);
        themeDirty = true;
    }
    if (themeDirty && !ImGui::IsAnyMouseDown()) { settings.save(); themeDirty = false; }
    // colors that would hide the text are allowed, but say so
    auto lum = [](const float* c) { return c[0] * 0.3f + c[1] * 0.59f + c[2] * 0.11f; };
    if (std::fabs(lum(t.text) - lum(t.glass)) < 0.35f) { ImGui::PushStyleColor(ImGuiCol_Text, ui::warn()); ImGui::TextUnformatted("The text and glass colors are close, so words may be hard to read."); ImGui::PopStyleColor(); }
    else ui::hint(glassOk ? "Changing anything makes it your own theme, saved as Yours." : "This computer draws plain panels, so blur and see-through have no effect.");
}

// ---------------------------------------------------------------------------
static void folderPicker(App& a) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(a.settings.exportDir.c_str());
    ImGui::PopTextWrapPos();
    if (ImGui::Button("Change...")) {
        const std::string p = pickFolderDialog(a.settings.exportDir);
        if (!p.empty()) { a.settings.exportDir = p; a.settings.save(); a.notify("Saving to " + p); }
    }
    ImGui::SameLine();
    if (ImGui::Button("Open folder")) revealFolder(a.exportDir());
}

void App::vcamSwitch(bool on) {
    if (on) {
        std::string err;
        if (vcam->start(outW, outH, 30, settings.vcamName, err)) vcamMsg = "Live as " + vcam->deviceName();
        else vcamMsg = err;
    } else { vcam->stop(); vcamMsg.clear(); }
}

static void inputCamera(App& a) {
    if (!a.camsListed) { a.refreshCameras(); a.camsListed = true; }
    ui::rowLabel("Camera");
    if (ui::beginCombo("##cam", a.camIdx >= 0 && a.camIdx < int(a.cams.size()) ? a.cams[a.camIdx].label.c_str() : "None found")) {
        for (int i = 0; i < int(a.cams.size()); ++i)
            if (ImGui::Selectable((a.cams[i].label + "##" + std::to_string(i)).c_str(), i == a.camIdx)) { a.camIdx = i; a.settings.cameraLabel = a.cams[i].label; a.settings.save(); }
        ImGui::EndCombo();
    }
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ImGui::Button("Refresh list", ImVec2(half, 0))) { a.refreshCameras(); a.notify(std::to_string(a.cams.size()) + " camera(s) found"); }
    ImGui::SameLine();
    ImGui::BeginDisabled(a.cams.empty() || a.exp.active);
    if (accentButton(a.camOn() ? "Stop camera" : "Use camera", ImVec2(half, 0))) a.startCamera();
    ImGui::EndDisabled();
}

static void webcam(App& a, bool full) {
    if (a.vcamState == VcamSetup::NotInstalled || a.vcamState == VcamSetup::Unsupported) {
        ui::hint(a.vcamStateText.c_str());
        if (a.vcamState == VcamSetup::NotInstalled && accentButton("Install virtual camera", ImVec2(-1, 0))) {
            std::string err;
            if (vcamInstall(err)) a.notify("Virtual camera installed. Now turn it on.", 6); else a.notify(err, 7);
            a.refreshVcamState();
        }
    } else {
        bool on = a.vcam->running();
        if (ui::toggleRow("Send SMEARMOSH to other apps", &on)) a.vcamSwitch(on);
        const std::string note = "Pick \"" + a.settings.vcamName + "\" as the camera in OBS, Discord or Zoom.";
        ui::hint(note.c_str());
    }
    if (!a.vcamMsg.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(a.vcam->running() ? ui::good() : ui::warn(), "%s", a.vcamMsg.c_str());
        ImGui::PopTextWrapPos();
    }
    if (!full) return;
    ui::rowLabel("Name");
    static char name[64];
    static bool init = false;
    if (!init) { std::snprintf(name, sizeof name, "%s", a.settings.vcamName.c_str()); init = true; }
    if (ImGui::InputText("##vname", name, sizeof name) && name[0]) a.settings.vcamName = name;
    if (ImGui::IsItemDeactivatedAfterEdit()) a.settings.save();
    ui::hint("Turn the virtual camera off and on to use a new name.");
    if (a.vcamState == VcamSetup::Installed) {
        std::string err;
        if (ImGui::Button("Reinstall")) { if (vcamInstall(err)) a.notify("Virtual camera reinstalled", 5); else a.notify(err, 7); a.refreshVcamState(); }
        ImGui::SameLine();
        if (ImGui::Button("Uninstall")) { a.vcam->stop(); if (vcamUninstall(err)) a.notify("Virtual camera removed", 5); else a.notify(err, 7); a.refreshVcamState(); }
    }
}

static void pageKeys(float S) {
    ui::hint("The same keys as CapCut on PC.");
    static const char* keys[][2] = {
        {"Space", "Play / pause"}, {"J  K  L", "Back, stop, forward (again = faster)"}, {"Left / Right", "One frame (Shift = 5)"},
        {"Up / Down", "Previous / next cut"}, {"Home / End", "Start / end"}, {"Ctrl+B", "Split at the playhead"},
        {"Ctrl+Shift+B", "Split every track"}, {"A / B", "Select tool / split tool"}, {"Q / W", "Delete left / right of the playhead"},
        {"Delete", "Delete"}, {"[  ]", "Select everything left / right"}, {"Ctrl+Z", "Undo"}, {"Ctrl+Shift+Z", "Redo"},
        {"Ctrl+C X V D", "Copy, cut, paste, duplicate"}, {"Ctrl+A", "Select all"}, {"V", "Clip on / off"}, {"N", "Snapping"},
        {"P", "Main track magnet"}, {"~", "Linked blocks follow clips"}, {"S", "Preview under the mouse"}, {"M", "Marker"},
        {"I / O / X", "In, Out, clear range"}, {"Ctrl+R", "Speed"}, {"Ctrl+Shift+S", "Separate the sound"},
        {"Ctrl+wheel", "Zoom the timeline"}, {"Ctrl +  -", "Zoom the timeline"}, {"Shift+Z", "Fit the timeline"},
        {"Ctrl+O / I", "Open / import"}, {"Ctrl+E", "Export"}, {"Ctrl+S", "Snapshot"}, {"Ctrl+Shift+R", "Record"},
        {"T", "Tap a syllable (lyrics)"}, {"Ctrl+K", "Clip"}, {"F", "Fit the preview"}, {"H", "Hide or show the side panels"}};
    if (!ImGui::BeginTable("##keys", 2, ImGuiTableFlags_RowBg)) return;
    ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthFixed, 130 * S);
    ImGui::TableSetupColumn("d");
    for (auto& k : keys) {
        ImGui::TableNextRow(0, 26 * S);
        ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(k[0]);
        ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextDisabled("%s", k[1]);
    }
    ImGui::EndTable();
}

void App::drawSettings() {
    const float S = uiScale;
    if (settingsPopup) { ImGui::OpenPopup("##settings"); settingsPopup = false; }
    const ImVec2 d = ImGui::GetIO().DisplaySize, size(std::min(780 * S, d.x - 40 * S), std::min(560 * S, d.y - 40 * S));
    ImGui::SetNextWindowSize(size);
    ImGui::SetNextWindowPos(ImVec2(d.x * 0.5f, d.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const bool open = ImGui::BeginPopupModal("##settings", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    if (!open) return;
    if (settingsPage == PageThemes) ui::dimBehind(0.08f);   // the window is the preview
    static const struct { const char* name; Icon ic; } pages[PageCount] = {{"Themes", Icon::Palette}, {"General", Icon::Adjust}, {"Cameras", Icon::Webcam}, {"Capture", Icon::Record}, {"Shortcuts", Icon::Keyboard}, {"About", Icon::Info}};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = ImGui::GetWindowPos();
    const float navW = 170 * S, rowH = 36 * S, rd = ImGui::GetStyle().FrameRounding;
    dl->AddText(ui::gTitleFont, ui::gTitleFont->FontSize, ImVec2(o.x + 22 * S, o.y + 18 * S), ui::ink(), "Settings");
    for (int i = 0; i < PageCount; ++i) {
        ImGui::SetCursorPos(ImVec2(12 * S, 54 * S + i * (rowH + 3 * S)));
        const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + navW - 24 * S, p.y + rowH);
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##n", ImVec2(q.x - p.x, rowH))) settingsPage = i;
        const bool hov = ImGui::IsItemHovered(), on = settingsPage == i;
        ImGui::PopID();
        if (on || hov) dl->AddRectFilled(p, q, on ? ui::accentU(0.24f) : ui::ink(0.09f), rd);
        const ImU32 c = on ? ui::accentU() : ui::ink(hov ? 1 : 0.75f);
        drawIcon(dl, pages[i].ic, ImVec2(p.x + 19 * S, p.y + rowH * 0.5f), 6.4f * S, c);
        dl->AddText(ImVec2(p.x + 38 * S, p.y + std::floor((rowH - ImGui::GetFontSize()) * 0.5f)), on ? ui::ink() : c, pages[i].name);
    }
    dl->AddLine(ImVec2(o.x + navW, o.y + 18 * S), ImVec2(o.x + navW, o.y + size.y - 18 * S), ui::ink(0.10f));

    ImGui::SetCursorPos(ImVec2(navW + 24 * S, 16 * S));
    dl->AddText(ui::gTitleFont, ui::gTitleFont->FontSize, ImVec2(o.x + navW + 24 * S, o.y + 18 * S), ui::ink(), pages[settingsPage].name);
    ImGui::SetCursorPos(ImVec2(size.x - 44 * S, 13 * S));
    bool close = iconButton("##close", Icon::Close, false, "Close (Esc)", 1);
    ImGui::SetCursorPos(ImVec2(navW + 24 * S, 54 * S));
    ImGui::PushID(settingsPage);
    ImGui::BeginChild("##page", ImVec2(size.x - navW - 40 * S, size.y - 68 * S), 0, 0);
    const float inner = ImGui::GetContentRegionAvail().x - 8 * S;
    ImGui::Dummy(ImVec2(0, 1));
    ImGui::SetCursorPos(ImVec2(4 * S, 4 * S));
    ImGui::BeginChild("##in", ImVec2(inner - 4 * S, 0), ImGuiChildFlags_AutoResizeY);
    switch (settingsPage) {
        case PageThemes: pageThemes(); break;
        case PageGeneral:
            if (ui::section("Export folder")) folderPicker(*this);
            if (ui::section("Updates")) {
                if (ui::toggleRow("Look for updates when SMEARMOSH starts", &settings.checkUpdates)) settings.save();
                if (ImGui::Button("Check for updates")) { updatePopup = true; updateQuiet = false; updater.check(); close = true; }
            }
            if (ui::section("Performance")) {
                if (ui::toggleRow("Match the monitor's refresh rate (VSync)", &settings.vsync)) { glfwSwapInterval(settings.vsync ? 1 : 0); settings.save(); }
                if (ui::toggleRow("Draw the art with the processor", &settings.forceCpu, "Slower. Only for graphics cards that misbehave.")) settings.save();
                if (settings.forceCpu == useGpu) ui::hint("Takes effect the next time SMEARMOSH starts.");
                ui::hint(rendererName.c_str());
            }
            break;
        case PageCameras:
            if (ui::section("Camera in")) inputCamera(*this);
            if (ui::section("Virtual camera")) webcam(*this, true);
            break;
        case PageCapture: {
            if (ui::section("Record")) {
                ImGui::BeginDisabled(rec.isOpen());
                ui::rowLabel("Frame rate");
                int f = settings.recordFps == 60;
                const char* fr[] = {"30 fps", "60 fps"};
                if (ui::segmented("rfps", &f, fr, 2)) { settings.recordFps = f ? 60 : 30; settings.save(); }
                ImGui::EndDisabled();
                ui::hint("Records exactly what the preview shows, with sound.");
            }
            if (ui::section("Clip")) {
                if (ui::toggleRow("Keep the last 2 minutes ready", &settings.clipBuffer)) { settings.save(); if (settings.clipBuffer) startReplay(); else replay.stop(); }
                ui::hint("Lets the Clip button save what just happened, 5 seconds to 2 minutes. Uses about 100 MB of memory at 720p.");
            }
        } break;
        case PageKeys: pageKeys(S); break;
        case PageAbout:
            ImGui::Image((ImTextureID)(intptr_t)iconTex, ImVec2(64 * S, 64 * S));
            ImGui::PushFont(ui::gTitleFont); ImGui::TextUnformatted("SMEARMOSH"); ImGui::PopFont();
            ImGui::TextDisabled("Version %s, developed by %s", kAppVersion, kAppAuthor);
            if (ImGui::Button("scarz.cc")) openUrl(kAppWebsite);
            ImGui::SameLine();
            if (ImGui::Button("Third-party licenses")) revealFolder(joinPath(exeDirPath(), "licenses"));
            ui::hint("Fonts: Figtree, Syne and JetBrains Mono (SIL OFL 1.1). Icons: Tabler Icons (MIT).");
            break;
        default: break;
    }
    ImGui::EndChild();
    ImGui::EndChild();
    ImGui::PopID();
    const bool inside = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem | ImGuiHoveredFlags_AllowWhenBlockedByPopup);
    if (!inside && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::GetCurrentContext()->OpenPopupStack.Size <= 1) close = true;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) && !escUsed && !ImGui::IsAnyItemActive() && ImGui::GetCurrentContext()->OpenPopupStack.Size <= 1) close = true;
    if (close) { settings.save(); ImGui::CloseCurrentPopup(); }
    ImGui::EndPopup();
}

// ---------------------------------------------------------------------------
// Drops down from the right end of the top bar.
static bool beginDrop(const char* id, bool& open, float right, float top, float w) {
    if (open) { ImGui::OpenPopup(id); open = false; }
    ImGui::SetNextWindowPos(ImVec2(right, top), ImGuiCond_Always, ImVec2(1, 0));
    ImGui::SetNextWindowSize(ImVec2(w, 0));
    return ImGui::BeginPopup(id, ImGuiWindowFlags_NoMove);
}

void App::drawCameraPopup() {
    if (!beginDrop("##camdrop", camPopup, dropAt.x, dropAt.y, 330 * uiScale)) return;
    if (ui::section("Camera in")) inputCamera(*this);
    if (ui::section("Virtual camera")) webcam(*this, false);
    ImGui::EndPopup();
}

void App::drawExportPopup() {
    if (!beginDrop("##expdrop", exportPopup, dropAt.x, dropAt.y, 330 * uiScale)) return;
    if (exp.active) {
        const float frac = std::min(1.0f, float(double(exp.done) / double(exp.total)));
        const double left = exp.done > 5 ? (glfwGetTime() - exp.began) / double(exp.done) * double(exp.total - exp.done) : 0;
        ImGui::PushFont(ui::gBoldFont); ImGui::Text("Exporting  %d%%", int(frac * 100)); ImGui::PopFont();
        ImGui::ProgressBar(frac, ImVec2(-1, 6 * uiScale), "");
        ImGui::TextDisabled("%s left", fmtTime(left, false).c_str());
        if (ImGui::Button("Cancel export", ImVec2(-1, 0))) finishExport(true);
        ImGui::EndPopup();
        return;
    }
    const bool locked = rec.isOpen();
    ImGui::PushFont(ui::gBoldFont); ImGui::TextUnformatted("Export"); ImGui::PopFont();
    ui::rowLabel("Format");
    const char* f[] = {"MP4", "GIF", "PNG"};
    ui::segmented("fmt", &exportFormat, f, 3);
    ImGui::BeginDisabled(locked);
    ui::rowLabel("Resolution");
    ui::combo("##res", &resIdx, kResNames);
    if (exportFormat != 2) {
        ui::rowLabel("Frame rate");
        char cur[16];
        std::snprintf(cur, sizeof cur, "%d fps", proj.fps);
        if (ui::beginCombo("##pfps", cur)) {
            for (int r : {12, 15, 24, 25, 30, 50, 60}) {
                std::snprintf(cur, sizeof cur, "%d fps", r);
                if (ImGui::Selectable(cur, r == proj.fps)) { proj.fps = r; dirty = true; }
            }
            ImGui::EndCombo();
        }
    }
    ImGui::EndDisabled();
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
    char b[200];
    if (camOn()) std::snprintf(b, sizeof b, "The live camera is on. Use Record or Clip instead.");
    else if (proj.empty()) std::snprintf(b, sizeof b, "Open a photo or video first.");
    else if (locked) std::snprintf(b, sizeof b, "Stop recording first.");
    else if (exportFormat == 2) std::snprintf(b, sizeof b, "%d x %d, the frame under the playhead.", outW, outH);
    else {
        double x, y;
        range(x, y);
        if (inPt > 0 || outPt > 0) std::snprintf(b, sizeof b, "%d x %d, from %s to %s (In and Out).", outW, outH, fmtTime(x).c_str(), fmtTime(y).c_str());
        else std::snprintf(b, sizeof b, "%d x %d, the whole timeline (%s).", outW, outH, fmtTime(y).c_str());
    }
    ui::hint(b);
    if (exportFormat == 1) ui::hint("GIFs have no sound and get big fast.");
    ImGui::BeginDisabled(proj.empty() || camOn() || locked);
    if (accentButton(exportFormat == 2 ? "Save PNG" : "Export now", ImVec2(-1, 32 * uiScale))) startExport();
    ImGui::EndDisabled();
    ImGui::PushFont(ui::gSmallFont);
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Saves to %s", settings.exportDir.c_str());
    ImGui::PopTextWrapPos();
    if (ui::quietButton("Open folder")) revealFolder(exportDir());
    ImGui::SameLine();
    if (ui::quietButton("Change folder...")) { settingsPage = PageGeneral; settingsPopup = true; ImGui::CloseCurrentPopup(); }
    ImGui::PopFont();
    ImGui::EndPopup();
}
