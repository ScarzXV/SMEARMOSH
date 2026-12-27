#pragma once
// The application: state plus one method per job. Logic in app.cpp, panels in panels.cpp,
// the editor in timeline.cpp.
#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include "imgui.h"
#include "imgui_internal.h"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "common.h"
#include "encoder.h"
#include "gif.h"
#include "glyphs.h"
#include "lyrics.h"
#include "media_cache.h"
#include "media_source.h"
#include "platform.h"
#include "player.h"
#include "project.h"
#include "renderer_cpu.h"
#include "renderer_gpu.h"
#include "replay.h"
#include "transcribe.h"
#include "ui.h"
#include "updater.h"
#include "vcam.h"

using namespace sm;

constexpr int kClipMaxSeconds = 120;
constexpr int kClipFps = 30;
enum Tab { TabMedia = 0, TabLyrics, TabTimed, TabStyle, TabEffects, TabOutput, TabSettings, TabCount };
enum class Icon { ToStart, PrevFrame, Play, Pause, NextFrame, ToEnd, Undo, Redo, Select, Blade, Split, CutLeft, CutRight,
                  Trash, Magnet, Snap, Link, Skim, Marker, Eye, EyeOff, Speaker, SpeakerOff, Lock, Unlock, Loop, Fit };

bool accentButton(const char* label, const ImVec2& size = ImVec2(0, 0));
bool iconButton(const char* id, Icon icon, bool on = false, const char* tip = nullptr, float width = 1.15f);
void drawIcon(ImDrawList* dl, Icon icon, ImVec2 center, float r, ImU32 col);
std::string fmtTime(double t, bool cents = true);

struct App {
    GLFWwindow* win = nullptr;
    float uiScale = 1.0f;
    Settings settings;

    // ---- rendering ----
    bool useGpu = false;
    std::string rendererName;
    GpuRenderer gpu;
    CpuRenderer cpu;
    unsigned cpuTex = 0, iconTex = 0;
    int outW = 1280, outH = 720;
    std::map<std::string, GlyphSet> glyphSets;
    Params params, eff, lastParams;     // params = sliders, eff = sliders + timed blocks
    Look look, effLook;
    std::string lastGlyphKey;
    double renderMs = 0;
    bool cpuNeedsRender = true;
    Frame frame;                        // picture on screen before styling
    double frameT = 0;                  // its time on the timeline
    int resIdx = 2, aspectIdx = 0;
    float zoom = 1.0f;
    ImVec2 pan{0, 0};
    double effTime = 0, stutterAcc = 0;
    int holdTicks = 0;
    uint32_t rng = 12345;

    // ---- the edit ----
    Project proj;
    std::unique_ptr<Player> player;
    MediaCache cache;
    bool dirty = true;                  // proj changed: hand a copy to the player
    Compositor::Setup sentSetup;
    std::set<int> sel;
    std::vector<Clip> clipboard;
    std::vector<TrackKind> clipboardKind;
    std::vector<std::string> undoStack, redoStack;
    std::string lastState;
    std::string projectPath, savedState;
    double inPt = -1, outPt = -1;       // export / loop range, -1 = not set
    bool loop = false;

    // ---- lyrics ----
    Transcriber scribe;
    bool lyricPopup = false, scribeTold = false;
    int lyricClip = 0;                  // clip the dialog is about
    int sylSel = -1, lastLine = 0;
    int tapClip = 0;                    // caption being tapped in, 0 = none
    size_t tapNext = 0;
    std::vector<LyBatch> lyBatches;
    const Project* lyricP = nullptr;    // edit and time the next render shows
    double lyricT = 0;
    bool hadLyrics = false;

    // ---- camera ----
    CameraSource camera;
    std::vector<CameraInfo> cams;
    int camIdx = -1;
    bool camsListed = false;

    // ---- outputs ----
    std::unique_ptr<VirtualCam> vcam;
    std::string vcamMsg;
    double vcamNext = 0;
    VcamSetup vcamState = VcamSetup::NotNeeded;
    std::string vcamStateText;
    Encoder rec;
    std::string recPath;
    double recStart = 0;
    int64_t recPushed = 0;
    std::vector<uint8_t> readbuf, flipped;
    bool haveReadback = false;
    ReplayBuffer replay;
    double clipStart = 0;
    int64_t clipPushed = 0;
    float clipCustom = 45.0f;
    bool openClipPopup = false;

    struct ExportJob {
        bool active = false, gif = false;
        Project proj;
        Compositor comp;
        Mixer mix;
        Encoder enc;
        GifWriter gifw;
        double from = 0;
        int64_t done = 0, total = 0, snd = 0;
        int fps = 30;
        double began = 0;
        std::string path;
        std::vector<float> pcm;
        Frame f;
    } exp;
    int exportFormat = 0;               // MP4, GIF, PNG
    int gifFpsIdx = 1, gifWidthIdx = 2;

    // ---- updates ----
    Updater updater;
    bool updatePopup = false, updateQuiet = false;
    std::string pendingInstall;         // installer to start once everything is closed

    // ---- ui ----
    int forceTab = -1, curTab = 0;
    std::string toast;
    double toastUntil = 0;
    std::vector<std::string> askOpen;   // files waiting for "start fresh or add?"
    bool askOpenPopup = false, focusSpeed = false, askNew = false;
    std::vector<std::string> presets;
    bool presetsListed = false;
    ImVec2 tlMin{0, 0}, tlMax{0, 0};    // timeline area, for file drops
    bool hadInput = false;

    struct Timeline {
        double pps = 60;                // pixels per second
        double scrollX = 0;
        float scrollY = 0;
        bool blade = false, fitNext = false;
        enum Mode { None, Move, TrimL, TrimR, Scrub, Marquee } mode = None;
        Project base;
        int anchor = 0;
        double grabT = 0;
        float grabY = 0, ghostY = 0;
        ImVec2 press{0, 0};
        bool moved = false;
        double snapLine = -1;
        std::set<int> selBase;
        bool skimming = false;
        double skimBack = 0;
        int menuClip = 0;
    } tl;

    // ---- logic (app.cpp) ----
    void notify(const std::string& m, double secs = 4.0) { toast = m; toastUntil = glfwGetTime() + secs; }
    float rnd() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) / 16777216.0f; }
    bool camOn() const { return camera.running(); }
    bool hasSource() const { return camOn() || !proj.empty(); }
    bool allStills() const;
    double playT() const { return tl.skimming ? tl.skimBack : player->position(); }
    void seek(double t) { tl.skimming = false; player->seek(std::max(0.0, proj.snapT(t))); }
    void computeOutputSize(int& w, int& h) const;
    void applyOutputSize();
    void startReplay();
    void saveClip(double seconds);
    void refreshVcamState() { vcamState = vcamSetupState(&vcamStateText); }
    void uploadFrame(const Frame& f);
    void renderNow();
    const std::vector<uint8_t>& outputTopFirst();
    std::string exportDir();
    void openFiles(const std::vector<std::string>& paths, bool fresh);
    void requestOpen(const std::vector<std::string>& paths);   // asks first if there is an edit already
    bool loadProjectFile(const std::string& path, bool autosave = false);
    bool saveProject(bool as);
    void newProject();
    std::string stateText() const { return proj.save() + saveLook(params, look); }
    void restoreState(const std::string& s);
    void commit();                      // records an undo step if something changed
    void undo();
    void redo();
    void publish();
    void stopCamera();
    void refreshCameras();
    void startCamera();
    void savePngNow();
    void toggleRecording();
    void startExport();
    void finishExport(bool cancelled);
    void stepExport();
    void tickLive(double dt);
    void feedOutputs();
    void range(double& a, double& b) const;

    // ---- panels.cpp ----
    void drawTopBar(float h);
    void drawSidePanel(float x, float y, float w, float h);
    void tabStyle();
    void tabEffects();
    void tabOutput();
    void tabSettings();
    void presetRow();
    void drawPreview(float x, float y, float w, float h);
    void drawStatusBar(float y, float w, float h);
    void drawClipPopup();
    void drawUpdatePopup();
    void drawOpenPopup();

    // ---- lyrics_ui.cpp ----
    void tabLyrics();
    bool lyricStyleUi(LyricStyle& s);
    void captionInspector(Clip& c, bool& changed);
    void askLyrics(int clip);
    void drawLyricPopup();
    void pollLyrics();
    void startTapping(int id);
    void tapKey();

    // ---- timeline.cpp ----
    void tabMedia();
    void tabTimed();
    float timelineHeight(float avail) const;
    void drawTimeline(float x, float y, float w, float h);
    void drawLanes(float x, float y, float w, float h);
    void drawInspector(float x, float y, float w, float h);
    void clipMenu();
    void shortcuts();
    void splitAt(double t, bool all);
    void trimAt(bool left);
    void deleteSel();
    void copySel();
    void paste(double t);
    void detachAudio();
    void toggleMarker();
    void jumpCut(int dir);
    void setPlaying(bool on);
    void addFxAt(FxType t, double at, int track = -1);
    void afterEdit(bool pack = true);
    std::set<int> target(double t) const;   // selection, or the main clip under t
};
