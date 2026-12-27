#include "app.h"
#include "image_io.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

static const int kResShort[] = {360, 540, 720, 1080, 1440};
static const float kAspects[] = {0.0f, 16.f / 9, 9.f / 16, 4.f / 3, 3.f / 4, 1.0f, 21.f / 9};

bool App::allStills() const {
    bool any = false;
    for (auto& t : proj.tracks)
        for (auto& c : t.clips) if (c.media) {
            const Media* m = proj.findMedia(c.media);
            if (m && m->kind != MediaKind::Image) return false;
            any = true;
        }
    return any;
}

void App::computeOutputSize(int& w, int& h) const {
    float a = kAspects[aspectIdx];
    if (a <= 0) {
        a = 16.f / 9;
        if (camOn()) { if (!frame.empty()) a = float(frame.w) / frame.h; }
        else {   // the first clip sets the shape
            const Media* m = nullptr;
            for (int i = int(proj.tracks.size()) - 1; i >= 0 && !m; --i)
                if (proj.tracks[i].kind == TrackKind::Video && !proj.tracks[i].clips.empty()) m = proj.findMedia(proj.tracks[i].clips[0].media);
            if (m && m->w > 0 && m->h > 0) a = float(m->w) / m->h;
        }
    }
    const int s = kResShort[resIdx];
    if (a >= 1) { h = s; w = int(s * a + 0.5f); }
    else { w = s; h = int(s / a + 0.5f); }
    w = std::min(4096, std::max(16, w & ~1));
    h = std::min(4096, std::max(16, h & ~1));
}

void App::applyOutputSize() {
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

void App::startReplay() {
    replay.stop();
    if (!settings.clipBuffer) return;
    std::string err;
    if (replay.start(outW, outH, kClipFps, kClipMaxSeconds, err)) { player->takeTap(); clipStart = glfwGetTime(); clipPushed = 0; }
    else notify("Clip buffer: " + err, 6);
}

void App::saveClip(double seconds) {
    if (!replay.running()) { notify("Turn on the clip buffer in Settings first."); return; }
    std::string path = joinPath(exportDir(), timestampName("SMEARMOSH_clip", "mp4"));
    std::string err;
    if (replay.saveClip(seconds, path, err)) notify("Saving clip...");
    else notify("Clip: " + err, 5);
}

void App::uploadFrame(const Frame& f) {
    if (useGpu) gpu.upload(f);
    else cpu.setSource(f);
    cpuNeedsRender = true;
}

void App::renderNow() {
    const double t0 = glfwGetTime();
    const auto& sets = charsets();
    const int ci = std::clamp(effLook.charset, 0, int(sets.size()) - 1);
    const std::string chars = ci == int(sets.size()) - 1 ? effLook.custom : std::string(sets[ci].chars);
    const std::string key = (effLook.asTyped ? "t" : "d") + chars;
    auto it = glyphSets.find(key);
    if (it == glyphSets.end()) {
        if (glyphSets.size() > 24) glyphSets.clear();
        it = glyphSets.emplace(key, GlyphSet()).first;
        buildGlyphSet(chars, !effLook.asTyped, it->second);
    }
    if (key != lastGlyphKey) { lastGlyphKey = key; cpuNeedsRender = true; }
    if (lyricP && !camOn()) buildLyrics(*lyricP, lyricT, outW, outH, lyBatches);
    else lyBatches.clear();
    if (useGpu) gpu.render(eff, it->second, lyBatches);
    else {
        bool under = false;
        for (auto& b : lyBatches) under |= b.under;
        if (under) {
            Frame f = lyricP == &proj ? frame : exp.f;
            drawLyricsCpu(lyBatches, true, f.rgba.data(), f.w, f.h, false);
            cpu.setSource(f);
        } else if (hadLyrics) cpu.setSource(lyricP == &proj ? frame : exp.f);
        const bool words = !lyBatches.empty() || hadLyrics;
        hadLyrics = !lyBatches.empty();
        const bool animated = words || eff.glitch > 0 || eff.noise > 0 || eff.sparkle > 0 || eff.pulse > 0;
        Params cmp = eff, prev = lastParams;
        cmp.time = prev.time = 0;
        if (cpuNeedsRender || animated || std::memcmp(&cmp, &prev, sizeof(Params)) != 0) {
            cpu.render(eff, it->second);
            drawLyricsCpu(lyBatches, false, cpu.canvas().data(), outW, outH, true);
            glBindTexture(GL_TEXTURE_2D, cpuTex);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, outW, outH, GL_RGBA, GL_UNSIGNED_BYTE, cpu.output().data());
            cpuNeedsRender = false;
        }
        lastParams = eff;
    }
    haveReadback = false;
    renderMs = renderMs * 0.9 + (glfwGetTime() - t0) * 1000.0 * 0.1;
}

const std::vector<uint8_t>& App::outputTopFirst() {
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

std::string App::exportDir() {
    if (settings.exportDir.empty()) settings.exportDir = defaultExportDir();
    ensureDir(settings.exportDir);
    return settings.exportDir;
}

// ---------------------------------------------------------------------------
// Files and projects
static bool isProject(const std::string& p) { return p.size() > 6 && p.compare(p.size() - 6, 6, ".smosh") == 0; }

void App::requestOpen(const std::vector<std::string>& paths) {
    if (paths.empty() || exp.active) return;
    if (proj.empty() || (paths.size() == 1 && isProject(paths[0]) && stateText() == savedState)) openFiles(paths, true);
    else { askOpen = paths; askOpenPopup = true; }
}

void App::openFiles(const std::vector<std::string>& paths, bool fresh) {
    if (exp.active) return;
    for (auto& p : paths) if (isProject(p)) { loadProjectFile(p); return; }
    std::vector<Media> got;
    std::string err;
    for (auto& p : paths) {
        Media m;
        if (probeMedia(p, m, err)) got.push_back(m);
    }
    if (got.empty()) { if (!err.empty()) notify(err, 6); return; }
    stopCamera();
    if (fresh && !proj.empty()) { proj = Project(); inPt = outPt = -1; projectPath.clear(); }
    const bool first = proj.empty();
    if (first)
        for (auto& m : got) if (m.kind == MediaKind::Video && m.fps > 0) { proj.fps = std::clamp(int(m.fps + 0.5), 1, 60); break; }
    const double at = playT();
    sel.clear();
    int added = 0;
    for (auto& m : got) {
        const Media* have = nullptr;
        for (auto& e : proj.media) if (e.path == m.path) have = &e;
        if (!have) { m.id = proj.nextId++; proj.media.push_back(m); have = &proj.media.back(); }
        const Media use = *have;
        added = proj.addMediaClip(use, use.kind == MediaKind::Audio ? (first ? 0 : at) : -1);
    }
    if (!first) sel.insert(added);
    dirty = true;
    if (first) {
        zoom = 1; pan = ImVec2(0, 0);
        tl.fitNext = true;
        loop = allStills() || loop;
        seek(0);
        publish();
        player->play();
    }
    notify(got.size() == 1 ? "Added " + got[0].name : "Added " + std::to_string(got.size()) + " files");
    if (got.size() < paths.size()) notify(err, 6);
    commit();
}

void App::restoreState(const std::string& s) {
    Project p;
    if (!p.load(s)) return;
    proj = p;
    loadLook(s, params, look);
    std::set<int> keep;
    for (int id : sel) if (proj.find(id)) keep.insert(id);
    sel = keep;
    dirty = true;
}

bool App::loadProjectFile(const std::string& path, bool autosave) {
    std::string s;
    Project test;
    if (!readTextFile(path, s) || !test.load(s)) { notify("Could not read that project.", 6); return false; }
    stopCamera();
    player->pause();
    restoreState(s);
    sel.clear();
    inPt = outPt = -1;
    projectPath = autosave ? "" : path;
    savedState = autosave ? "" : stateText();
    tl.fitNext = true;
    seek(0);
    int missing = 0;
    for (auto& m : proj.media) missing += !fileExists(m.path);
    if (missing) notify(std::to_string(missing) + (missing == 1 ? " file was" : " files were") + " moved or deleted since this project was saved.", 8);
    else notify(autosave ? "Last project restored" : "Project opened");
    commit();
    return true;
}

bool App::saveProject(bool as) {
    std::string p = projectPath;
    if (as || p.empty()) p = saveFileDialog(p.empty() ? joinPath(exportDir(), "My project.smosh") : p, "smosh", "SMEARMOSH project");
    if (p.empty()) return false;
    const std::string s = stateText();
    if (!writeTextFile(p, s)) { notify("Could not write " + p, 6); return false; }
    projectPath = p; savedState = s;
    notify("Project saved: " + p, 5);
    return true;
}

void App::newProject() {
    stopCamera();
    player->pause();
    proj = Project();
    sel.clear();
    projectPath.clear(); savedState.clear();
    inPt = outPt = -1;
    dirty = true;
    seek(0);
    commit();
}

void App::commit() {
    const std::string s = stateText();
    if (s == lastState) return;
    if (!lastState.empty()) undoStack.push_back(lastState);
    if (undoStack.size() > 200) undoStack.erase(undoStack.begin());
    redoStack.clear();
    lastState = s;
    if (!proj.empty()) writeTextFile(joinPath(configDir(), "autosave.smosh"), s);
}
void App::undo() {
    commit();
    if (undoStack.empty()) { notify("Nothing to undo", 2); return; }
    redoStack.push_back(lastState);
    lastState = undoStack.back();
    undoStack.pop_back();
    restoreState(lastState);
    if (!proj.empty()) writeTextFile(joinPath(configDir(), "autosave.smosh"), lastState);
}
void App::redo() {
    if (redoStack.empty()) { notify("Nothing to redo", 2); return; }
    undoStack.push_back(lastState);
    lastState = redoStack.back();
    redoStack.pop_back();
    restoreState(lastState);
    if (!proj.empty()) writeTextFile(joinPath(configDir(), "autosave.smosh"), lastState);
}

// Gives the player a private copy, so editing never races playback.
void App::publish() {
    Compositor::Setup s;
    s.outW = outW; s.outH = outH; s.fill = params.fill != 0; s.stutter = params.stutter;
    if (!dirty && s.outW == sentSetup.outW && s.outH == sentSetup.outH && s.fill == sentSetup.fill && s.stutter == sentSetup.stutter) return;
    sentSetup = s;
    dirty = false;
    player->setProject(std::make_shared<Project>(proj), s);
}

// ---------------------------------------------------------------------------
void App::refreshCameras() {
    setStage("listing cameras");
    cams = listCameras();
    setStage("ui");
    camIdx = -1;
    for (int i = 0; i < int(cams.size()); ++i)
        if (cams[i].label == settings.cameraLabel) camIdx = i;
    if (camIdx < 0 && !cams.empty()) camIdx = 0;
}
void App::stopCamera() {
    if (!camOn()) return;
    camera.close();
    frame = Frame();
    dirty = true;
}
void App::startCamera() {
    if (exp.active) return;
    if (camOn()) { stopCamera(); return; }
    if (!camsListed) { refreshCameras(); camsListed = true; }
    if (camIdx < 0 || camIdx >= int(cams.size())) {
        notify("No camera found. Pick one in Settings.", 5);
        forceTab = TabSettings;
        return;
    }
    std::string err;
    player->pause();
    if (camera.open(cams[camIdx], err)) { frame = Frame(); notify("Camera: " + cams[camIdx].label); }
    else notify(err, 6);
}

void App::savePngNow() {
    renderNow();
    const auto& px = outputTopFirst();
    std::string path = joinPath(exportDir(), timestampName("SMEARMOSH", "png"));
    if (savePng(path, outW, outH, px.data())) notify("Saved " + path, 5);
    else notify("Could not write " + path, 6);
}

void App::toggleRecording() {
    if (rec.isOpen()) {
        rec.close();
        notify("Recording saved: " + recPath, 6);
        return;
    }
    recPath = joinPath(exportDir(), timestampName("SMEARMOSH_rec", "mp4"));
    std::string err;
    if (rec.open(recPath, outW, outH, settings.recordFps, player->hasSound() && !camOn(), settings.exportQuality, err)) {
        if (!replay.running()) { player->tap(true); player->takeTap(); }
        recStart = glfwGetTime();
        recPushed = 0;
        notify("Recording (" + rec.codecName() + ")...");
    } else notify("Record failed: " + err, 6);
}

// ---------------------------------------------------------------------------
// Export: renders frame by frame, exactly, with its own decoders.
void App::range(double& a, double& b) const {
    const double d = proj.duration();
    a = inPt > 0 ? std::min(inPt, d) : 0;
    b = outPt > 0 ? std::min(outPt, d) : d;
    if (b <= a) { a = 0; b = d; }
}

void App::startExport() {
    if (exp.active) return;
    if (camOn()) { notify("Camera input: use Record or Clip instead."); return; }
    if (proj.empty()) return;
    if (rec.isOpen()) { notify("Stop recording before exporting."); return; }
    if (exportFormat == 2) { savePngNow(); return; }
    double a, b;
    range(a, b);
    if (b - a < proj.frame() * 0.5) { notify("There is nothing to export yet."); return; }
    player->pause();
    exp.gif = exportFormat == 1;
    exp.proj = proj;
    exp.fps = proj.fps;
    exp.from = proj.snapT(a);
    exp.total = std::max<int64_t>(1, int64_t((b - a) * exp.fps + 0.5));
    exp.done = exp.snd = 0;
    bool sound = false;
    for (auto& t : proj.tracks) if (!t.muted)
        for (auto& c : t.clips) { const Media* m = c.media ? proj.findMedia(c.media) : nullptr; sound |= m && m->audio && !c.muted && !c.off && c.volume > 0; }
    static const int kGifFps[] = {10, 15, 20, 25};
    static const int kGifW[] = {320, 480, 640, 0};
    std::string err;
    exp.path = joinPath(exportDir(), timestampName("SMEARMOSH_export", exp.gif ? "gif" : "mp4"));
    const bool ok = exp.gif ? exp.gifw.open(exp.path, outW, outH, exp.fps, std::min(exp.fps, kGifFps[gifFpsIdx]), kGifW[gifWidthIdx], err)
                            : exp.enc.open(exp.path, outW, outH, exp.fps, sound, settings.exportQuality, err);
    if (!ok) { notify("Export: " + err, 6); return; }
    exp.began = glfwGetTime();
    exp.active = true;
}

void App::finishExport(bool cancelled) {
    exp.enc.close();
    exp.gifw.close();
    exp.comp.clear();
    exp.mix.clear();
    exp.active = false;
    if (cancelled) removeFile(exp.path);
    if (!frame.empty()) uploadFrame(frame);
    if (replay.running()) startReplay();
    dirty = true;
    notify(cancelled ? "Export cancelled" : "Exported " + exp.path, 7);
}

void App::stepExport() {   // a slice per UI frame keeps the window responsive
    const double budget = glfwGetTime() + 0.040;
    Compositor::Setup s;
    s.outW = outW; s.outH = outH; s.fill = params.fill != 0; s.stutter = params.stutter; s.exact = true;
    do {
        if (exp.done >= exp.total) { finishExport(false); return; }
        const double t = exp.from + (double(exp.done) + 0.01) / exp.fps;
        if (exp.comp.render(exp.proj, 1, t, s, exp.f)) uploadFrame(exp.f);
        eff = params; effLook = look;
        evalLook(exp.proj, t, eff, effLook);
        eff.time = float(stutterTime(t, stutterAt(exp.proj, t, params.stutter)));
        lyricP = &exp.proj; lyricT = t;
        renderNow();
        if (exp.gif) exp.gifw.push(outputTopFirst().data());
        else {
            const int64_t to = (exp.done + 1) * kRate / exp.fps;
            exp.pcm.resize(size_t(to - exp.snd) * 2);
            exp.mix.mix(exp.proj, exp.from + double(exp.snd) / kRate, exp.pcm.data(), int(to - exp.snd));
            exp.enc.pushAudio(exp.pcm.data(), int(to - exp.snd));
            exp.snd = to;
            exp.enc.push(outputTopFirst().data(), true);
        }
        exp.done++;
    } while (glfwGetTime() < budget);
}

// ---------------------------------------------------------------------------
void App::tickLive(double dt) {
    eff = params; effLook = look;
    lyricP = &proj; lyricT = frameT;
    if (camOn()) {
        // Live stutter: a 30 Hz clock decides when to freeze the picture and the effect clock.
        stutterAcc += dt;
        while (stutterAcc >= 1.0 / 30.0) {
            stutterAcc -= 1.0 / 30.0;
            if (holdTicks > 0) holdTicks--;
            else if (params.stutter > 0 && rnd() < params.stutter * 0.35f) holdTicks = 1 + int(rnd() * params.stutter * 8);
        }
        const bool holding = params.stutter > 0 && holdTicks > 0;
        Frame fresh;
        if (camera.poll(fresh) && (!holding || frame.empty())) { frame = std::move(fresh); uploadFrame(frame); }
        std::string e = camera.lastError();
        if (!e.empty()) notify(e, 6);
        if (!holding) effTime += dt;
        eff.time = float(effTime);
        return;
    }
    effTime += dt;
    double a, b;
    range(a, b);
    player->tick(a, b, loop);
    if (player->poll(frame, frameT)) uploadFrame(frame);
    lyricT = frameT;
    evalLook(proj, frameT, eff, effLook);
    // a photo keeps shimmering while paused; video effects are tied to the playhead
    eff.time = float(allStills() && !player->playing() ? effTime : stutterTime(frameT, stutterAt(proj, frameT, params.stutter)));
}

void App::feedOutputs() {
    const double now = glfwGetTime();
    player->tap(rec.isOpen() || replay.running());
    if (rec.isOpen() || replay.running()) {
        const std::vector<float> snd = player->takeTap();
        const int n = int(snd.size() / 2);
        if (n && rec.isOpen()) rec.pushAudio(snd.data(), n);
        if (n && replay.running()) replay.pushAudio(snd.data(), n);
    }
    if (rec.isOpen()) {
        const int64_t due = int64_t((now - recStart) * settings.recordFps);
        if (due >= recPushed) { rec.push(outputTopFirst().data(), false, due); recPushed = due + 1; }
    }
    if (vcam->running() && now >= vcamNext) {
        vcamNext = now + 1.0 / 30.0;
        vcam->send(outputTopFirst().data());
    }
    if (replay.running()) {
        const int64_t due = int64_t((now - clipStart) * kClipFps);
        if (due >= clipPushed) { replay.push(outputTopFirst().data(), due); clipPushed = due + 1; }
    }
    std::string r = replay.takeResult();
    if (!r.empty()) notify(r, 7);
}
