#pragma once
#include <cstdio>
#include <string>
#include <vector>

namespace sm {

// Native dialogs. Return "" if cancelled. Paths are UTF-8.
std::vector<std::string> openMediaDialog();   // photos, videos, sounds, projects
std::string saveFileDialog(const std::string& name, const char* ext, const char* what);
FILE* openFileUtf8(const std::string& path, const char* mode);
bool readTextFile(const std::string& path, std::string& out);
bool writeTextFile(const std::string& path, const std::string& text);   // replaces the file in one step
bool fileExists(const std::string& path);
void removeFile(const std::string& path);
bool renameFile(const std::string& from, const std::string& to);
bool copyFileTo(const std::string& from, const std::string& to);
std::vector<std::string> openFontDialog();
std::vector<std::string> listFiles(const std::string& dir, const char* ext);
// Runs the downloaded installer (asks for admin) and tells it to reopen SMEARMOSH when done.
bool runInstaller(const std::string& setupExe, std::string& err);
std::string httpUserAgent();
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
    bool showTimeline = true;
    float timelineH = 270;
    bool snap = true, magnet = true, link = true, skim = false;
    bool checkUpdates = true;   // look for a new version at startup
    float volume = 1;
    int exportQuality = 1;
    std::string theme = "Smear Purple", themeOwn;   // preset name or "Yours"; themeOwn = the user's colors
    bool leftOpen = true;
    void load();
    void save() const;
};

}  // namespace sm
