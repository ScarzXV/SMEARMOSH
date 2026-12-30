// SMEARMOSH - live ASCII / dither visualizer and datamosh editor.  Developed by ScarzXV.
#include "app.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "stb_image.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

extern "C" {
extern const unsigned char g_icon_png[];
extern const unsigned int g_icon_png_size;
}

static std::vector<std::string> g_dropped;
static void onDrop(GLFWwindow*, int n, const char** paths) { for (int i = 0; i < n; ++i) g_dropped.push_back(paths[i]); }

int main(int argc, char** argv) {
    int installed = vcamHandleCommandLine(argc, argv);   // elevated virtual-camera install run
    if (installed >= 0) return installed;
    installCrashHandler();
    setStage("settings");
    App app;
    app.settings.load();
    bool forceCpu = app.settings.forceCpu;
    std::vector<std::string> startFiles;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--cpu")) forceCpu = true;
        else startFiles.push_back(argv[i]);
    }

    setStage("window");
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
    ui::loadFonts(app.uiScale);
    {
        ui::Theme t = ui::themePreset(0);
        for (int i = 0; i < ui::themeCount(); ++i) if (ui::themePreset(i).name == app.settings.theme) t = ui::themePreset(i);
        if (app.settings.theme == "Yours") ui::themeFromText(app.settings.themeOwn, t);
        app.setTheme(t);
    }
    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init(glCore ? "#version 330 core" : "#version 130");

    app.glassOk = glCore && app.backdrop.init();

    // renderers
    setStage("renderer init");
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
    setStage("outputs init");
    app.player.reset(new Player);
    app.player->setVolume(app.settings.volume);
    app.vcam = createVirtualCam();
    app.refreshVcamState();
    app.startReplay();
    // cameras are listed when the Settings tab or Camera button needs them, never at startup
    app.commit();
    if (!startFiles.empty()) app.openFiles(startFiles, true);
    else app.notify(std::string("Welcome to SMEARMOSH v") + kAppVersion + ". Open a file or drop one in.");
    if (app.settings.checkUpdates) { app.updateQuiet = true; app.updater.check(); }
    std::string crashNote = takePreviousCrashNote();
    if (!crashNote.empty()) app.notify(crashNote, 12);
    setStage("main loop");

    double last = glfwGetTime();
    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();
        double now = glfwGetTime();
        double dt = std::min(0.1, now - last);
        last = now;
        if (app.exp.active) {
            setStage("export");
            app.stepExport();
        } else {
            setStage("render");
            app.tickLive(dt);
            app.applyOutputSize();
            app.publish();
            app.renderNow();
            app.feedOutputs();
        }

        setStage("ui");
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        if (!g_dropped.empty()) {
            const ImVec2 m = io.MousePos;
            const bool onEdit = m.y >= app.tlMin.y && m.y < app.tlMax.y && m.x >= app.tlMin.x;
            if (onEdit || (app.settings.leftOpen && app.leftTab == TabMedia)) app.openFiles(g_dropped, false);
            else app.requestOpen(g_dropped);
            g_dropped.clear();
        }
        ImGuiContext& g = *ImGui::GetCurrentContext();
        app.escUsed = false;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) && g.OpenPopupStack.Size > 0 && !ImGui::IsAnyItemActive()) {   // Esc closes the top menu first
            const ImGuiWindow* top = g.OpenPopupStack.back().Window;
            if (top && !(top->Flags & ImGuiWindowFlags_Modal)) { ImGui::ClosePopupToLevel(g.OpenPopupStack.Size - 1, true); app.escUsed = true; }
        }
        if (!app.escUsed) app.shortcuts();
        if (app.forceTab >= 0) { app.openTab(app.forceTab); app.forceTab = -1; }
        const ImVec2 disp = io.DisplaySize;
        const float S = app.uiScale, m = 10 * S, gap = 8 * S, topH = 46 * S, railW = 64 * S;
        ui::page(ImGui::GetBackgroundDrawList());
        const float W = disp.x - m * 2, y1 = m + topH + gap;
        const float tlH = app.timelineHeight(disp.y - y1 - m), midH = disp.y - y1 - m - gap - tlH;
        app.dropAt = ImVec2(disp.x - m, y1 - 2 * S);
        app.drawTopBar(m, m, W, topH);
        float left = m, right = disp.x - m;
        if (app.panels) {
            app.drawRail(m, y1, railW, midH);
            left += railW + gap;
            if (app.settings.leftOpen) {
                const float lw = std::clamp(W * 0.17f, 244 * S, 300 * S);
                app.drawLeft(left, y1, lw, midH);
                left += lw + gap;
            }
            const float rw = std::clamp(W * 0.2f, 284 * S, 350 * S);
            right -= rw;
            app.drawRight(right, y1, rw, midH);
            right -= gap;
        }
        app.drawPreview(left, y1, right - left, midH);
        app.drawTimeline(m, disp.y - m - tlH, W, tlH);
        app.drawToast();
        app.drawCameraPopup();
        app.drawExportPopup();
        app.drawSettings();
        app.drawClipPopup();
        app.drawOpenPopup();
        app.drawUpdatePopup();
        app.drawLyricPopup();
        app.pollLyrics();
        // one undo step per finished action (slider release, drop, key press)
        app.hadInput |= ImGui::IsAnyMouseDown() || io.InputQueueCharacters.Size > 0 || ImGui::GetTopMostPopupModal() != nullptr || io.KeyCtrl || io.WantTextInput;
        if (app.hadInput && !ImGui::IsAnyItemActive() && !ImGui::IsAnyMouseDown() && app.tl.mode == App::Timeline::None && !app.exp.active) { app.commit(); app.hadInput = false; }

        ImGui::Render();
        int fbw, fbh;
        glfwGetFramebufferSize(win, &fbw, &fbh);
        if (app.glassOk && fbw > 0) {
            const bool art = app.hasSource();
            app.backdrop.render(app.useGpu ? app.gpu.outputTexture() : app.cpuTex, float(app.outW) / app.outH, art, fbw, fbh, app.themeNow, now, float(dt));
            ui::setGlass(app.backdrop.page(), app.backdrop.glass());
        }
        ui::glassPopups();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, fbw, fbh);
        glClearColor(app.themeNow.back[0], app.themeNow.back[1], app.themeNow.back[2], 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(win);
    }

    if (app.exp.active) app.finishExport(true);
    app.replay.stop();
    if (app.rec.isOpen()) app.rec.close();
    app.vcam->stop();
    app.camera.close();
    app.player->stopThreads();
    app.commit();
    app.settings.save();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
