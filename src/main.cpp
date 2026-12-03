// SMEARMOSH - live ASCII / dither visualizer.  Developed by ScarzXV.
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "common.h"
#include "decoder.h"
#include "encoder.h"
#include "glyphs.h"
#include "image_io.h"
#include "media_source.h"
#include "platform.h"
#include "renderer_cpu.h"
#include "renderer_gpu.h"
#include "replay.h"
#include "ui.h"
#include "vcam.h"

extern "C" {
extern const unsigned char g_font_ttf[];
extern const unsigned int g_font_ttf_size;
extern const unsigned char g_icon_png[];
extern const unsigned int g_icon_png_size;
}

using namespace sm;

static std::string g_dropped;
static void onDrop(GLFWwindow*, int n, const char** paths) { if (n > 0) g_dropped = paths[0]; }

static const int kResShort[] = {360, 540, 720, 1080, 1440};
static const char* kResNames = "360p\0" "540p\0" "720p\0" "1080p\0" "1440p\0";
static const float kAspects[] = {0.0f, 16.f / 9, 9.f / 16, 4.f / 3, 3.f / 4, 1.0f, 21.f / 9};
static const char* kAspectNames = "Source\0" "16:9\0" "9:16\0" "4:3\0" "3:4\0" "1:1\0" "21:9\0";
static const int kClipMaxSeconds = 120;
static const int kClipFps = 30;

// ---------------------------------------------------------------------------
struct App {
    GLFWwindow* win = nullptr;
    float uiScale = 1.0f;
    Settings settings;

    // rendering
    bool useGpu = false;
    std::string rendererName;
    GpuRenderer gpu;
    CpuRenderer cpu;
    unsigned cpuTex = 0, iconTex = 0;
    int outW = 1280, outH = 720;
    GlyphSet glyphs;
    int charsetIdx = 0;
    char customChars[256] = " .oO@";
    bool sortDensity = true;
    bool glyphsDirty = true;
    Params params;
    Params lastParams;
    double renderMs = 0;
    bool cpuNeedsRender = true;

    // source
    MediaSource media;
    Frame frame;          // latest live frame (kept for re-upload / export)
    std::vector<CameraInfo> cams;
    int camIdx = -1;

    // output framing
    int resIdx = 2, aspectIdx = 0;

    // preview view
    float zoom = 1.0f;
    ImVec2 pan{0, 0};

    // stutter / animation clock
    double effTime = 0, stutterAcc = 0;
    int holdTicks = 0;
    uint32_t rng = 12345;

    // outputs
    std::unique_ptr<VirtualCam> vcam;
    std::string vcamMsg;
    double vcamNext = 0;
    Encoder rec;
    std::string recPath;
    double recStart = 0;
    int recPushed = 0;
    std::vector<uint8_t> readbuf, flipped;
    bool haveReadback = false;

    // clip (instant replay)
    ReplayBuffer replay;
    double clipStart = 0;
    int clipPushed = 0;
    float clipCustom = 45.0f;
    bool openClipPopup = false;

    // virtual camera setup (Windows install state)
    VcamSetup vcamState = VcamSetup::NotNeeded;
    std::string vcamStateText;

    struct ExportJob {
        bool active = false, isVideo = false;
        Decoder dec;
        Encoder enc;
        int done = 0, total = 0, fps = 30;
        std::string path;
        Frame last;
        double t = 0;
        int hold = 0;
        uint32_t rng = 777;
    } exp;
    int imageExportMode = 0;   // 0 PNG, 1 MP4 loop
    float imageExportSeconds = 5.0f;

    // ui state
    int forceTab = -1;
    std::string toast;
    double toastUntil = 0;

    void notify(const std::string& m, double secs = 4.0) { toast = m; toastUntil = glfwGetTime() + secs; }
    float rnd() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) / 16777216.0f; }

    // ---------------------------------------------------------------
    void computeOutputSize(int& w, int& h) const {
        float a = kAspects[aspectIdx];
        if (a <= 0) a = (!frame.empty()) ? float(frame.w) / frame.h : 16.f / 9;
        int s = kResShort[resIdx];
        if (a >= 1) { h = s; w = int(s * a + 0.5f); }
        else { w = s; h = int(s / a + 0.5f); }
        w = std::min(4096, std::max(16, w & ~1));
        h = std::min(4096, std::max(16, h & ~1));
    }

    void applyOutputSize() {
        int w, h;
        computeOutputSize(w, h);
        if (w == outW && h == outH) return;
        if (rec.isOpen()) return;   // never change size mid-recording
        outW = w; outH = h;
        if (useGpu) gpu.resize(outW, outH);
        else {
            cpu.resize(outW, outH);
            glBindTexture(GL_TEXTURE_2D, cpuTex);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, outW, outH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        }
        if (vcam->running()) {
            vcam->stop();
            std::string err;
            if (vcam->start(outW, outH, 30, settings.vcamName, err)) vcamMsg = "Live on " + vcam->deviceName();
            else vcamMsg = err;
        }
        if (replay.running()) startReplay();   // new size: buffer starts over
        cpuNeedsRender = true;
    }

    void startReplay() {
        replay.stop();
        if (!settings.clipBuffer) return;
        std::string err;
        if (replay.start(outW, outH, kClipFps, kClipMaxSeconds, err)) { clipStart = glfwGetTime(); clipPushed = 0; }
        else notify("Clip buffer: " + err, 6);
    }

    void saveClip(double seconds) {
        if (!replay.running()) { notify("Turn on the clip buffer in Settings first."); return; }
        std::string path = joinPath(exportDir(), timestampName("SMEARMOSH_clip", "mp4"));
        std::string err;
        if (replay.saveClip(seconds, path, err)) notify("Saving clip...");
        else notify("Clip: " + err, 5);
    }

    void refreshVcamState() { vcamState = vcamSetupState(&vcamStateText); }

    void uploadFrame(const Frame& f) {
        if (useGpu) gpu.upload(f);
        else cpu.setSource(f);
        cpuNeedsRender = true;
    }

    void renderNow() {
        double t0 = glfwGetTime();
        if (glyphsDirty) {
            const auto& sets = charsets();
            std::string chars = charsetIdx == int(sets.size()) - 1 ? std::string(customChars) : sets[charsetIdx].chars;
            buildGlyphSet(chars, sortDensity, glyphs);
            glyphsDirty = false;
            cpuNeedsRender = true;
        }
        if (useGpu) {
            gpu.render(params, glyphs);
        } else {
            bool animated = params.glitch > 0 || params.noise > 0 || params.sparkle > 0 || params.pulse > 0;
            Params cmp = params, prev = lastParams;
            cmp.time = prev.time = 0;
            if (cpuNeedsRender || animated || std::memcmp(&cmp, &prev, sizeof(Params)) != 0) {
                cpu.render(params, glyphs);
                glBindTexture(GL_TEXTURE_2D, cpuTex);
                glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, outW, outH, GL_RGBA, GL_UNSIGNED_BYTE, cpu.output().data());
                cpuNeedsRender = false;
            }
            lastParams = params;
        }
        haveReadback = false;
        renderMs = renderMs * 0.9 + (glfwGetTime() - t0) * 1000.0 * 0.1;
    }

    // Output pixels, top row first (for PNG / encoders / vcam).
    const std::vector<uint8_t>& outputTopFirst() {
        if (!haveReadback) {
            const std::vector<uint8_t>* src;
            if (useGpu) { gpu.readback(readbuf); src = &readbuf; }
            else src = &cpu.output();
            flipped.resize(src->size());
            const size_t row = size_t(outW) * 4;
            for (int y = 0; y < outH; ++y) std::memcpy(&flipped[y * row], &(*src)[size_t(outH - 1 - y) * row], row);
            haveReadback = true;
        }
        return flipped;
    }

    std::string exportDir() {
        if (settings.exportDir.empty()) settings.exportDir = defaultExportDir();
        ensureDir(settings.exportDir);
        return settings.exportDir;
    }

    // ---------------------------------------------------------------
    void openPath(const std::string& p) {
        if (exp.active) return;
        std::string err;
        if (media.openFile(p, err)) {
            frame = Frame();
            notify("Opened " + media.name());
            zoom = 1; pan = ImVec2(0, 0);
        } else notify("Could not open: " + err, 6);
    }
    void openDialog() {
        std::string p = openMediaDialog();
        if (!p.empty()) openPath(p);
    }
    void refreshCameras() {
        cams = listCameras();
        camIdx = -1;
        for (int i = 0; i < int(cams.size()); ++i)
            if (cams[i].label == settings.cameraLabel) camIdx = i;
        if (camIdx < 0 && !cams.empty()) camIdx = 0;
    }
    void startCamera() {
        if (exp.active) return;
        if (cams.empty()) refreshCameras();
        if (camIdx < 0 || camIdx >= int(cams.size())) {
            notify("No camera found. Pick one in Settings.", 5);
            forceTab = 3;
            return;
        }
        std::string err;
        if (media.openCamera(cams[camIdx], err)) {
            frame = Frame();
            notify("Camera: " + cams[camIdx].label);
        } else notify(err, 6);
    }

    void savePngNow() {
        renderNow();
        const auto& px = outputTopFirst();
        std::string path = joinPath(exportDir(), timestampName("SMEARMOSH", "png"));
        if (savePng(path, outW, outH, px.data())) notify("Saved " + path, 5);
        else notify("Could not write " + path, 6);
    }

    void toggleRecording() {
        if (rec.isOpen()) {
            rec.close();
            notify("Recording saved: " + recPath, 6);
            return;
        }
        recPath = joinPath(exportDir(), timestampName("SMEARMOSH_rec", "mp4"));
        std::string err;
        if (rec.open(recPath, outW, outH, settings.recordFps, err)) {
            recStart = glfwGetTime();
            recPushed = 0;
            notify("Recording (" + rec.codecName() + ")...");
        } else notify("Record failed: " + err, 6);
    }

    void startExport() {
        if (exp.active || media.kind() == SourceKind::None) return;
        if (rec.isOpen()) { notify("Stop recording before exporting."); return; }
        if (media.kind() == SourceKind::Camera) { notify("Camera input: use Record instead."); return; }
        if (media.kind() == SourceKind::Image && imageExportMode == 0) {
            Params keep = params;
            params.time = 0;
            renderNow();
            const auto& px = outputTopFirst();
            std::string path = joinPath(exportDir(), timestampName("SMEARMOSH_export", "png"));
            if (savePng(path, outW, outH, px.data())) notify("Exported " + path, 6);
            else notify("Could not write " + path, 6);
            params = keep;
            return;
        }
        std::string err;
        exp.isVideo = media.kind() == SourceKind::Video;
        if (exp.isVideo) {
            if (!exp.dec.openFile(media.path(), err)) { notify("Export: " + err, 6); return; }
            exp.fps = std::max(1, std::min(120, int(exp.dec.fps() + 0.5)));
            exp.total = exp.dec.duration() > 0 ? int(exp.dec.duration() * exp.fps) : 0;
            media.setPaused(true);
        } else {
            exp.fps = 30;
            exp.total = int(imageExportSeconds * exp.fps);
            exp.last = frame;
        }
        exp.path = joinPath(exportDir(), timestampName("SMEARMOSH_export", "mp4"));
        if (!exp.enc.open(exp.path, outW, outH, exp.fps, err)) {
            exp.dec.close();
            media.setPaused(false);
            notify("Export: " + err, 6);
            return;
        }
        exp.done = 0; exp.t = 0; exp.hold = 0; exp.rng = 777;
        exp.active = true;
    }

    void finishExport(bool cancelled) {
        exp.enc.close();
        exp.dec.close();
        exp.active = false;
        media.setPaused(false);
        if (!frame.empty()) uploadFrame(frame);
        notify(cancelled ? "Export cancelled" : "Exported " + exp.path, 7);
    }

    // Render a slice of the export each UI frame so the window stays responsive.
    void stepExport() {
        double budget = glfwGetTime() + 0.030;
        Params live = params;
        while (exp.active && glfwGetTime() < budget) {
            if (exp.isVideo) {
                Frame f;
                double pts = 0;
                bool holding = false;
                if (params.stutter > 0) {
                    if (exp.hold > 0) { exp.hold--; holding = true; }
                    else {
                        exp.rng = exp.rng * 1664525u + 1013904223u;
                        if ((exp.rng >> 8) / 16777216.0f < params.stutter * 0.35f)
                            exp.hold = 1 + int(((exp.rng >> 4) & 255) / 255.0f * params.stutter * 8);
                    }
                }
                if (!exp.dec.read(f, pts)) { params = live; finishExport(false); return; }
                if (!holding) { exp.last = std::move(f); exp.t = pts; uploadFrame(exp.last); }
            } else {
                if (exp.done >= exp.total) { params = live; finishExport(false); return; }
                if (exp.done == 0) uploadFrame(exp.last);
                exp.t = double(exp.done) / exp.fps;
            }
            params.time = float(exp.t);
            renderNow();
            exp.enc.push(outputTopFirst().data(), true);
            exp.done++;
        }
        params = live;
    }

    // ---------------------------------------------------------------
    void tickLive(double dt) {
        // Stutter: a 30 Hz clock decides when to freeze the picture and the effect clock.
        stutterAcc += dt;
        while (stutterAcc >= 1.0 / 30.0) {
            stutterAcc -= 1.0 / 30.0;
            if (holdTicks > 0) holdTicks--;
            else if (params.stutter > 0 && rnd() < params.stutter * 0.35f)
                holdTicks = 1 + int(rnd() * params.stutter * 8);
        }
        bool holding = params.stutter > 0 && holdTicks > 0;
        Frame fresh;
        if (media.poll(fresh)) {
            bool firstFrame = frame.empty();
            if (!holding || firstFrame) {
                frame = std::move(fresh);
                uploadFrame(frame);
            }
        }
        std::string e = media.lastError();
        if (!e.empty()) notify(e, 6);
        if (!holding) effTime += dt;
        params.time = float(effTime);
    }

    void feedOutputs() {
        double now = glfwGetTime();
        if (rec.isOpen()) {
            int expected = int((now - recStart) * settings.recordFps) + 1;
            int n = 0;
            while (recPushed < expected && n++ < 3) {
                rec.push(outputTopFirst().data(), false);
                recPushed++;
            }
            if (recPushed < expected) recPushed = expected;   // badly behind: skip ahead
        }
        if (vcam->running() && now >= vcamNext) {
            vcamNext = now + 1.0 / 30.0;
            vcam->send(outputTopFirst().data());
        }
        if (replay.running()) {
            int expected = int((now - clipStart) * kClipFps) + 1;
            int n = 0;
            while (clipPushed < expected && n++ < 2) {
                replay.push(outputTopFirst().data());
                clipPushed++;
            }
            if (clipPushed < expected) clipPushed = expected;
        }
        std::string r = replay.takeResult();
        if (!r.empty()) notify(r, 7);
    }

    void drawClipPopup();

    // ---------------------------------------------------------------
    void drawTopBar(float h);
    void drawSidePanel(float x, float y, float w, float h);
    void tabStyle();
    void tabEffects();
    void tabOutput();
    void tabSettings();
    void drawPreview(float x, float y, float w, float h);
    void drawStatusBar(float y, float w, float h);
};

// ---------------------------------------------------------------------------
static bool accentButton(const char* label, const ImVec2& size = ImVec2(0, 0)) {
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

    // source controls
    next(28, cy);
    ImGui::BeginDisabled(exp.active);
    if (accentButton("Open file...")) openDialog();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pick a photo or video (Ctrl+O)\nYou can also drag files onto the window");
    next(6, cy);
    if (ImGui::Button("Camera")) startCamera();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Use the input camera chosen in Settings\n%s", camIdx >= 0 && camIdx < int(cams.size()) ? cams[camIdx].label.c_str() : "(none selected)");
    ImGui::EndDisabled();
    const char* kindName[] = {"", "PHOTO", "VIDEO", "CAMERA"};
    next(14, ty);
    if (media.kind() != SourceKind::None) {
        ImGui::TextColored(ui::accent(0.8f), "%s", kindName[int(media.kind())]);
        next(8, ty);
        ImGui::TextUnformatted(media.name().c_str());
    } else ImGui::TextDisabled("No source - open a file or start the camera");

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
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Record the live preview to MP4 (Ctrl+R)");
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
    ImGui::BeginDisabled(exp.active || media.kind() == SourceKind::None || media.kind() == SourceKind::Camera);
    if (accentButton("Export", ImVec2(bw, 0))) startExport();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Render the whole source with your settings.\nOptions in the Output tab.");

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
    if (ui::section("ASCII", &params.asciiOn)) {
        ui::rowLabel("Characters");
        if (ImGui::BeginCombo("##cs", sets[charsetIdx].name)) {
            for (int i = 0; i < int(sets.size()); ++i) {
                bool sel = i == charsetIdx;
                std::string label = std::string(sets[i].name);
                if (sets[i].chars[0]) label += std::string("   ") + sets[i].chars;
                if (label.size() > 40) label = label.substr(0, 40) + "...";
                if (ImGui::Selectable(label.c_str(), sel)) { charsetIdx = i; glyphsDirty = true; }
            }
            ImGui::EndCombo();
        }
        if (charsetIdx == int(sets.size()) - 1) {
            ui::rowLabel("Custom");
            if (ImGui::InputTextWithHint("##custom", "type your characters", customChars, sizeof customChars)) glyphsDirty = true;
        }
        ui::rowLabel("Order");
        ImGui::PushID("order");
        int ord = sortDensity ? 0 : 1;
        const char* ordItems[] = {"By density", "As typed"};
        if (ui::segmented("ord", &ord, ordItems, 2)) { sortDensity = ord == 0; glyphsDirty = true; }
        ImGui::PopID();
        char fmt[32];
        int ch = cellHeightFromDetail(params.detail);
        std::snprintf(fmt, sizeof fmt, "%%.2f  (%dpx)", ch);
        ui::sliderRow("Detail", &params.detail, 0.0f, 1.0f, 0.6f, fmt, "Size of each character cell");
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
        charsetIdx = 0; sortDensity = true; glyphsDirty = true;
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
    switch (media.kind()) {
        case SourceKind::None: ImGui::TextDisabled("Open a photo or video first."); break;
        case SourceKind::Camera: ImGui::TextDisabled("Live camera: use Record Preview."); break;
        case SourceKind::Video:
            ImGui::PushTextWrapPos(0);
            ImGui::TextDisabled("Renders every frame of the video at %d x %d to MP4. Audio is not included yet.", outW, outH);
            ImGui::PopTextWrapPos();
            break;
        case SourceKind::Image: {
            ImGui::BeginDisabled(exp.active);
            ui::rowLabel("Format");
            const char* f[] = {"PNG", "MP4 loop"};
            ui::segmented("imgfmt", &imageExportMode, f, 2);
            if (imageExportMode == 1) ui::sliderRow("Length", &imageExportSeconds, 1.0f, 30.0f, 5.0f, "%.0f s", "Animated effects (glitch, pulse...) baked into a video");
            ImGui::EndDisabled();
            break;
        }
    }
    if (exp.active) {
        float frac = exp.total > 0 ? std::min(1.0f, float(exp.done) / exp.total) : 0.0f;
        char ov[64];
        if (exp.total > 0) std::snprintf(ov, sizeof ov, "%d / %d frames", exp.done, exp.total);
        else std::snprintf(ov, sizeof ov, "%d frames", exp.done);
        ImGui::ProgressBar(exp.total > 0 ? frac : -float(glfwGetTime()), ImVec2(-1, 0), ov);
        if (ImGui::Button("Cancel export", ImVec2(-1, 0))) finishExport(true);
    } else {
        ImGui::BeginDisabled(media.kind() == SourceKind::None || media.kind() == SourceKind::Camera);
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
    if (ImGui::SmallButton("Change...")) forceTab = 3;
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
    if (accentButton("Start camera", ImVec2(half, 0))) startCamera();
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
    ImGui::TextDisabled("Font: JetBrains Mono (SIL OFL 1.1)");
    ImGui::Spacing();
    ImGui::TextDisabled("Shortcuts");
    ImGui::TextDisabled("  Ctrl+O open   Ctrl+S PNG   Ctrl+R record");
    ImGui::TextDisabled("  Ctrl+K clip");
    ImGui::TextDisabled("  Space pause   F fit view   Wheel zoom");
}

void App::drawSidePanel(float x, float y, float w, float h) {
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::Begin("##side", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    if (ImGui::BeginTabBar("##tabs", ImGuiTabBarFlags_FittingPolicyResizeDown)) {
        const char* names[] = {"STYLE", "EFFECTS", "OUTPUT", "SETTINGS"};
        for (int i = 0; i < 4; ++i) {
            ImGuiTabItemFlags f = (forceTab == i) ? ImGuiTabItemFlags_SetSelected : 0;
            if (ImGui::BeginTabItem(names[i], nullptr, f)) {
                ImGui::BeginChild("##scroll", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
                switch (i) {
                    case 0: tabStyle(); break;
                    case 1: tabEffects(); break;
                    case 2: tabOutput(); break;
                    case 3: tabSettings(); break;
                }
                ImGui::Dummy(ImVec2(0, 8));
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
        }
        forceTab = -1;
        ImGui::EndTabBar();
    }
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
    if (media.kind() == SourceKind::None) {
        const char* msg = "Drop a photo or video here";
        ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled), msg);
    }
    if (exp.active) {
        char b[64];
        std::snprintf(b, sizeof b, "EXPORTING  %d%s", exp.done, exp.total ? (" / " + std::to_string(exp.total)).c_str() : "");
        ImVec2 ts = ImGui::CalcTextSize(b);
        dl->AddRectFilled(ImVec2(x + 12, y + 12), ImVec2(x + 28 + ts.x, y + 20 + ts.y), IM_COL32(20, 10, 30, 210), 5);
        dl->AddText(ImVec2(x + 20, y + 16), ImGui::GetColorU32(ui::accent()), b);
    }
    dl->PopClipRect();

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
    if (media.kind() == SourceKind::Video && !exp.active) {
        ImGui::SameLine(0, 14 * uiScale);
        if (ImGui::Button(media.paused() ? "Play" : "Pause", ImVec2(64 * uiScale, 0))) media.setPaused(!media.paused());
    }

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
int main(int argc, char** argv) {
    int installed = vcamHandleCommandLine(argc, argv);   // elevated virtual-camera install run
    if (installed >= 0) return installed;
    App app;
    app.settings.load();
    bool forceCpu = app.settings.forceCpu;
    std::string startFile;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--cpu")) forceCpu = true;
        else startFile = argv[i];
    }

    if (!glfwInit()) { std::fprintf(stderr, "GLFW init failed\n"); return 1; }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
    glfwWindowHint(GLFW_MAXIMIZED, GLFW_TRUE);
    std::string title = std::string(kAppName) + "  -  by " + kAppAuthor;
    GLFWwindow* win = glfwCreateWindow(1440, 860, title.c_str(), nullptr, nullptr);
    bool glCore = win != nullptr;
    if (!win) {
        glfwDefaultWindowHints();
        win = glfwCreateWindow(1440, 860, title.c_str(), nullptr, nullptr);
    }
    if (!win) { std::fprintf(stderr, "Could not create an OpenGL window\n"); return 1; }
    app.win = win;
    glfwMakeContextCurrent(win);
    glfwSwapInterval(app.settings.vsync ? 1 : 0);
    if (!gladLoadGL(glfwGetProcAddress)) { std::fprintf(stderr, "GLAD failed\n"); return 1; }
    glfwSetDropCallback(win, onDrop);

    // app icon (from scarz.cc)
    int iw = 0, ih = 0, in = 0;
    unsigned char* icon = stbi_load_from_memory(g_icon_png, int(g_icon_png_size), &iw, &ih, &in, 4);
    if (icon) {
        GLFWimage img{iw, ih, icon};
        glfwSetWindowIcon(win, 1, &img);
        glGenTextures(1, &app.iconTex);
        glBindTexture(GL_TEXTURE_2D, app.iconTex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, iw, ih, 0, GL_RGBA, GL_UNSIGNED_BYTE, icon);
        stbi_image_free(icon);
    }

    // ImGui + fonts
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    float xs = 1, ys = 1;
    glfwGetWindowContentScale(win, &xs, &ys);
#ifdef __APPLE__
    xs = 1;   // macOS handles scaling via the framebuffer
#endif
    app.uiScale = std::max(1.0f, xs);
    ImFontConfig fc;
    fc.FontDataOwnedByAtlas = false;
    fc.OversampleH = 2;
    io.Fonts->AddFontFromMemoryTTF((void*)g_font_ttf, int(g_font_ttf_size), 15.0f * app.uiScale, &fc);
    ui::gTitleFont = io.Fonts->AddFontFromMemoryTTF((void*)g_font_ttf, int(g_font_ttf_size), 22.0f * app.uiScale, &fc);
    ui::gSmallFont = io.Fonts->AddFontFromMemoryTTF((void*)g_font_ttf, int(g_font_ttf_size), 13.0f * app.uiScale, &fc);
    ui::applyTheme(app.uiScale);
    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init(glCore ? "#version 330 core" : "#version 130");

    // renderers
    std::string gpuErr;
    app.useGpu = glCore && !forceCpu && app.gpu.init(app.outW, app.outH, gpuErr);
    const char* glr = (const char*)glGetString(GL_RENDERER);
    app.rendererName = std::string(app.useGpu ? "GPU / OpenGL 3.3 - " : "CPU fallback - ") + (glr ? glr : "unknown");
    if (!app.useGpu) {
        if (!gpuErr.empty()) std::fprintf(stderr, "GPU renderer unavailable: %s\n", gpuErr.c_str());
        app.cpu.resize(app.outW, app.outH);
        glGenTextures(1, &app.cpuTex);
        glBindTexture(GL_TEXTURE_2D, app.cpuTex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, app.outW, app.outH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    }
    app.vcam = createVirtualCam();
    app.refreshVcamState();
    app.startReplay();
    app.refreshCameras();
    if (!startFile.empty()) app.openPath(startFile);
    else app.notify(std::string("Welcome to SMEARMOSH v") + kAppVersion + ". Open a file or drop one in.");

    double last = glfwGetTime();
    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();
        double now = glfwGetTime();
        double dt = std::min(0.1, now - last);
        last = now;
        if (!g_dropped.empty()) { app.openPath(g_dropped); g_dropped.clear(); }

        // shortcuts
        if (!io.WantTextInput) {
            bool ctrl = io.KeyCtrl;
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_O)) app.openDialog();
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S) && !app.exp.active) app.savePngNow();
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_R) && !app.exp.active) app.toggleRecording();
            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_K) && app.settings.clipBuffer) app.openClipPopup = true;
            if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Space) && app.media.kind() == SourceKind::Video)
                app.media.setPaused(!app.media.paused());
            if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_F)) { app.zoom = 1; app.pan = ImVec2(0, 0); }
        }

        if (app.exp.active) {
            app.stepExport();
        } else {
            app.tickLive(dt);
            app.applyOutputSize();
            app.renderNow();
            app.feedOutputs();
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        const ImVec2 disp = io.DisplaySize;
        const float topH = 52 * app.uiScale, statusH = 24 * app.uiScale;
        const float sideW = std::min(380 * app.uiScale, disp.x * 0.45f);
        app.drawTopBar(topH);
        app.drawSidePanel(0, topH, sideW, disp.y - topH - statusH);
        app.drawPreview(sideW, topH, disp.x - sideW, disp.y - topH - statusH);
        app.drawStatusBar(disp.y - statusH, disp.x, statusH);
        app.drawClipPopup();

        ImGui::Render();
        int fbw, fbh;
        glfwGetFramebufferSize(win, &fbw, &fbh);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fbw, fbh);
        glClearColor(0.02f, 0.015f, 0.03f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(win);
    }

    if (app.exp.active) app.finishExport(true);
    app.replay.stop();
    if (app.rec.isOpen()) app.rec.close();
    app.vcam->stop();
    app.media.close();
    app.settings.save();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
