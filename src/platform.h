#pragma once
#include <string>

namespace sm {

// Native dialogs. Return "" if cancelled. Paths are UTF-8.
std::string openMediaDialog();
std::string pickFolderDialog(const std::string& start);
void revealFolder(const std::string& path);   // open in Explorer / Finder / file manager

std::string configDir();          // per-user settings folder (created)
std::string defaultExportDir();   // Videos/SMEARMOSH
bool ensureDir(const std::string& path);
std::string joinPath(const std::string& a, const std::string& b);
void openUrl(const std::string& url);
std::string exeDirPath();   // folder containing the running executable

// Crash reporting: writes crash.log (exception, module+offset stack, last stage) next to settings.
void installCrashHandler();
void setStage(const char* stage);           // breadcrumb: what the app was doing
std::string takePreviousCrashNote();        // non-empty once if the last run crashed

std::string timestampName(const char* prefix, const char* ext);   // SMEARMOSH_20261203_115501.png

struct Settings {
    std::string exportDir;
    std::string cameraLabel;
    std::string vcamName = "SMEARMOSH";
    bool vsync = true;
    bool forceCpu = false;
    int recordFps = 30;
    bool clipBuffer = true;
    bool showTimeline = true;   // keep the last 2 minutes ready for Clip
    void load();
    void save() const;
};

}  // namespace sm
