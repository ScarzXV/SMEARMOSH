// The editor: media and timed-effect lists, timeline lanes, clip settings, keyboard.
#include "app.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

static ImU32 rgba(const uint8_t* c, float k, int a = 255) { return IM_COL32(int(c[0] * k), int(c[1] * k), int(c[2] * k), a); }

std::string fmtTime(double t, bool cents) {
    if (t < 0) t = 0;
    const int total = int(t + 1e-6), h = total / 3600, m = (total / 60) % 60, s = total % 60, cs = std::clamp(int((t - total) * 100 + 0.01), 0, 99);
    char b[32];
    if (h > 0) std::snprintf(b, sizeof b, "%d:%02d:%02d", h, m, s);
    else if (cents) std::snprintf(b, sizeof b, "%02d:%02d.%02d", m, s, cs);
    else std::snprintf(b, sizeof b, "%02d:%02d", m, s);
    return b;
}

void drawIcon(ImDrawList* dl, Icon icon, ImVec2 c, float r, ImU32 col) {
    const float th = std::max(1.3f, r * 0.22f);
    auto P = [&](float x, float y) { return ImVec2(c.x + x * r, c.y + y * r); };
    auto line = [&](float a, float b, float x, float y) { dl->AddLine(P(a, b), P(x, y), col, th); };
    auto tri = [&](float x, float d) { dl->AddTriangleFilled(P(x - d * 0.8f, -1), P(x - d * 0.8f, 1), P(x + d * 0.9f, 0), col); };
    auto bar = [&](float x) { dl->AddRectFilled(P(x - 0.18f, -1), P(x + 0.18f, 1), col); };
    auto arc = [&](float x, float y, float rad, float a, float b) { dl->PathArcTo(P(x, y), rad * r, a, b, 14); dl->PathStroke(col, 0, th); };
    const float pi = 3.14159265f;
    switch (icon) {
        case Icon::ToStart: bar(-0.9f); tri(0.25f, -1); break;
        case Icon::PrevFrame: tri(-0.2f, -1); bar(0.85f); break;
        case Icon::Play: tri(0.1f, 1); break;
        case Icon::Pause: bar(-0.45f); bar(0.45f); break;
        case Icon::NextFrame: bar(-0.85f); tri(0.2f, 1); break;
        case Icon::ToEnd: tri(-0.25f, 1); bar(0.9f); break;
        case Icon::Undo: arc(0.1f, 0.25f, 0.8f, -pi * 0.85f, pi * 0.35f); dl->AddTriangleFilled(P(-1.15f, -0.45f), P(-0.15f, -0.45f), P(-0.75f, 0.35f), col); break;
        case Icon::Redo: arc(-0.1f, 0.25f, 0.8f, pi * 0.65f, pi * 1.85f); dl->AddTriangleFilled(P(1.15f, -0.45f), P(0.15f, -0.45f), P(0.75f, 0.35f), col); break;
        case Icon::Select: { const ImVec2 v[] = {P(-0.6f, -1), P(0.75f, 0.25f), P(0.1f, 0.3f), P(-0.6f, 0.95f)}; dl->AddConcavePolyFilled(v, 4, col); } break;
        case Icon::Blade: { const ImVec2 v[] = {P(-0.55f, -1), P(0.55f, -1), P(0.55f, 0.45f), P(-0.55f, 1)}; dl->AddPolyline(v, 4, col, ImDrawFlags_Closed, th); line(-0.55f, -0.45f, 0.55f, -0.45f); } break;
        case Icon::Split: line(0, -1.1f, 0, 1.1f); line(-0.45f, -0.7f, -1, -0.7f); line(-1, -0.7f, -1, 0.7f); line(-1, 0.7f, -0.45f, 0.7f); line(0.45f, -0.7f, 1, -0.7f); line(1, -0.7f, 1, 0.7f); line(1, 0.7f, 0.45f, 0.7f); break;
        case Icon::CutLeft: line(0, -1.1f, 0, 1.1f); dl->AddRectFilled(P(0.4f, -0.75f), P(1.1f, 0.75f), col, 1); for (float y : {-0.7f, 0.0f, 0.7f}) line(-1.0f, y, -0.55f, y); break;
        case Icon::CutRight: line(0, -1.1f, 0, 1.1f); dl->AddRectFilled(P(-1.1f, -0.75f), P(-0.4f, 0.75f), col, 1); for (float y : {-0.7f, 0.0f, 0.7f}) line(0.55f, y, 1.0f, y); break;
        case Icon::Trash: line(-0.9f, -0.65f, 0.9f, -0.65f); line(-0.3f, -1, 0.3f, -1); dl->AddRect(P(-0.65f, -0.65f), P(0.65f, 1), col, 1, 0, th); line(-0.2f, -0.2f, -0.2f, 0.6f); line(0.2f, -0.2f, 0.2f, 0.6f); break;
        case Icon::Magnet: arc(0, 0.1f, 0.75f, 0, pi); line(-0.75f, 0.1f, -0.75f, -0.9f); line(0.75f, 0.1f, 0.75f, -0.9f); line(-1.05f, -0.5f, -0.45f, -0.5f); line(0.45f, -0.5f, 1.05f, -0.5f); break;
        case Icon::Snap: line(0, -1.1f, 0, 1.1f); line(-1.1f, 0, -0.35f, 0); line(1.1f, 0, 0.35f, 0); line(-0.65f, -0.35f, -0.3f, 0); line(-0.65f, 0.35f, -0.3f, 0); line(0.65f, -0.35f, 0.3f, 0); line(0.65f, 0.35f, 0.3f, 0); break;
        case Icon::Link: dl->AddRect(P(-1.15f, -0.4f), P(0.15f, 0.4f), col, 0.4f * r, 0, th); dl->AddRect(P(-0.15f, -0.4f), P(1.15f, 0.4f), col, 0.4f * r, 0, th); break;
        case Icon::Skim: line(0, -1.1f, 0, 1.1f); dl->AddTriangleFilled(P(-0.45f, -1.1f), P(0.45f, -1.1f), P(0, -0.45f), col); for (float x : {-0.95f, 0.95f}) line(x, -0.1f, x, 0.9f); break;
        case Icon::Marker: { const ImVec2 v[] = {P(-0.6f, -1), P(0.6f, -1), P(0.6f, 0.95f), P(0, 0.4f), P(-0.6f, 0.95f)}; dl->AddPolyline(v, 5, col, ImDrawFlags_Closed, th); } break;
        case Icon::Eye: case Icon::EyeOff:
            arc(0, 0.75f, 1.25f, -pi * 0.83f, -pi * 0.17f); arc(0, -0.75f, 1.25f, pi * 0.17f, pi * 0.83f); dl->AddCircleFilled(P(0, 0), r * 0.32f, col);
            if (icon == Icon::EyeOff) line(-0.95f, 0.95f, 0.95f, -0.95f);
            break;
        case Icon::Speaker: case Icon::SpeakerOff: {
            const ImVec2 v[] = {P(-1, -0.35f), P(-0.55f, -0.35f), P(0, -0.85f), P(0, 0.85f), P(-0.55f, 0.35f), P(-1, 0.35f)};
            dl->AddConcavePolyFilled(v, 6, col);
            if (icon == Icon::Speaker) { arc(0.1f, 0, 0.45f, -0.9f, 0.9f); arc(0.1f, 0, 0.9f, -0.9f, 0.9f); }
            else { line(0.35f, -0.4f, 1.05f, 0.4f); line(1.05f, -0.4f, 0.35f, 0.4f); }
        } break;
        case Icon::Lock: case Icon::Unlock:
            dl->AddRectFilled(P(-0.7f, -0.1f), P(0.7f, 0.95f), col, 1.5f);
            if (icon == Icon::Lock) { arc(0, -0.2f, 0.45f, -pi, 0); } else { arc(0.45f, -0.35f, 0.45f, -pi, 0); }
            break;
        case Icon::Loop: arc(0, 0, 0.85f, -pi * 0.3f, pi * 1.35f); dl->AddTriangleFilled(P(-0.1f, -1.25f), P(-0.1f, -0.25f), P(0.65f, -0.8f), col); break;
        case Icon::Fit: line(-1.05f, -0.8f, -1.05f, 0.8f); line(1.05f, -0.8f, 1.05f, 0.8f); line(-0.75f, 0, 0.75f, 0); line(-0.75f, 0, -0.35f, -0.4f); line(-0.75f, 0, -0.35f, 0.4f); line(0.75f, 0, 0.35f, -0.4f); line(0.75f, 0, 0.35f, 0.4f); break;
    }
}

bool iconButton(const char* id, Icon icon, bool on, const char* tip, float width) {
    const float s = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(s * width, s));
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive(), dis = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    const ImVec2 q = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (on || hov || act)
        dl->AddRectFilled(p, q, on ? ImGui::GetColorU32(ui::accent(act ? 0.9f : hov ? 0.65f : 0.45f)) : ImGui::GetColorU32(act ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered), ImGui::GetStyle().FrameRounding);
    drawIcon(dl, icon, ImVec2((p.x + q.x) * 0.5f, (p.y + q.y) * 0.5f), s * 0.23f, ImGui::GetColorU32(dis ? ImGuiCol_TextDisabled : ImGuiCol_Text));
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
    return pressed;
}

// ---------------------------------------------------------------------------
// Editing commands
std::set<int> App::target(double t) const {
    if (!sel.empty()) return sel;
    for (auto& c : proj.tracks[proj.mainTrack()].clips) if (c.covers(t)) return {c.id};
    return {};
}

void App::afterEdit(bool pack) {
    if (pack && settings.magnet) proj.packMain(settings.link);
    proj.followOwners(settings.link);
    proj.dropEmptyTracks();
    std::set<int> keep;
    for (int id : sel) if (proj.find(id)) keep.insert(id);
    sel = keep;
    dirty = hadInput = true;
}

void App::splitAt(double t, bool all) {
    std::set<int> made;
    proj.split(t, target(t), all, &made);
    if (made.empty()) { notify("Move the playhead over a clip to split it.", 2.5); return; }
    if (!all) sel = made;
    afterEdit(false);
}

void App::trimAt(bool left) {
    const double t = playT();
    const std::set<int> ids = target(t);
    double back = -1;   // with the magnet on, Q pulls the clip back: keep the playhead on the same picture
    if (left && settings.magnet)
        for (auto& c : proj.tracks[proj.mainTrack()].clips) if (ids.count(c.id) && c.covers(t)) back = c.start;
    proj.trimTo(t, ids, left);
    if (left && back >= 0) {
        // blocks that start inside the removed part move to the new start instead of getting lost
        for (auto& tr : proj.tracks) if (tr.kind != TrackKind::Video) for (auto& c : tr.clips) if (settings.link && !ids.count(c.id) && !(c.caption() && c.owner) && c.start >= back && c.start < proj.snapT(t)) { const double e = c.end(); c.start = proj.snapT(t); c.dur = std::max(proj.frame(), e - c.start); }
    }
    afterEdit();
    if (back >= 0) seek(back);
}

void App::deleteSel() {
    if (sel.empty()) return;
    proj.erase(sel);
    sel.clear();
    afterEdit();
}

void App::copySel() {
    clipboard.clear(); clipboardKind.clear();
    for (auto& tr : proj.tracks) for (auto& c : tr.clips) if (sel.count(c.id)) { clipboard.push_back(c); clipboardKind.push_back(tr.kind); }
}

void App::paste(double t) {
    if (clipboard.empty()) return;
    double first = 1e18;
    for (auto& c : clipboard) first = std::min(first, c.start);
    sel.clear();
    t = proj.snapT(t);
    const bool intoMain = proj.tracks[proj.mainTrack()].clips.empty();
    for (size_t i = 0; i < clipboard.size(); ++i) {
        Clip c = clipboard[i];
        if (c.media && !proj.findMedia(c.media)) continue;
        c.id = proj.nextId++;
        c.start = t + (c.start - first);
        proj.place(c, clipboardKind[i], intoMain && clipboardKind[i] == TrackKind::Video ? proj.mainTrack() : -1);
        sel.insert(c.id);
    }
    afterEdit();
}

void App::detachAudio() {
    int n = 0;
    for (int id : std::set<int>(sel)) {
        int ti = 0;
        Clip* c = proj.find(id, &ti);
        if (!c || proj.tracks[ti].kind != TrackKind::Video) continue;
        const Media* m = proj.findMedia(c->media);
        if (!m || !m->audio || c->muted) continue;
        Clip a = *c;
        c->muted = true;
        a.id = proj.nextId++;
        a.scale = a.opacity = 1; a.x = a.y = 0; a.blend = 0;
        proj.place(a, TrackKind::Audio);
        ++n;
    }
    if (n) afterEdit(false); else notify("Select a video clip with sound first.", 3);
}

void App::toggleMarker() {
    const double t = proj.snapT(playT());
    auto& m = proj.markers;
    auto it = std::find_if(m.begin(), m.end(), [&](double x) { return std::fabs(x - t) < proj.frame() * 0.5; });
    if (it != m.end()) m.erase(it); else { m.push_back(t); std::sort(m.begin(), m.end()); }
    dirty = hadInput = true;
}

void App::jumpCut(int dir) {
    const double t = playT(), e = proj.frame() * 0.4;
    double best = dir > 0 ? 1e18 : -1;
    auto see = [&](double x) { if (dir > 0 ? x > t + e && x < best : x < t - e && x > best) best = x; };
    see(0);
    for (auto& tr : proj.tracks) for (auto& c : tr.clips) { see(c.start); see(c.end()); }
    for (double m : proj.markers) see(m);
    if (best >= 0 && best < 1e17) seek(best);
}

void App::setPlaying(bool on) {
    if (camOn() || proj.empty()) return;
    double a, b;
    range(a, b);
    if (on) {
        double t = playT();
        if (tl.skimming) seek(t);
        if (t >= b - proj.frame() * 1.5 || (loop && t < a)) seek(a);
        player->play();
    } else player->pause();
}

void App::addFxAt(FxType t, double at, int track) {
    double d = isMosh(t) ? 1.5 : 2.0;
    const double end = proj.duration();
    if (end > 0) {
        at = std::min(at, std::max(0.0, end - proj.frame()));
        if (at + d > end) d = std::max(0.5, end - at);
    }
    sel = {proj.addFx(t, at, d, track)};
    Clip* c = proj.find(*sel.begin());
    if (t == FxType::Ascii) { c->mode = look.charset; c->text = look.custom; c->asTyped = look.asTyped; std::copy_n(params.asciiInk, 3, c->ink); }
    if (t == FxType::Dither) std::copy_n(params.ditherInk, 3, c->ink);
    afterEdit(false);
    if (t == FxType::Ascii && params.asciiOn) notify("ASCII is also on for the whole video. Turn it off in STYLE to see it only here.", 7);
    if (t == FxType::Dither && params.ditherOn) notify("Dither is also on for the whole video. Turn it off in STYLE to see it only here.", 7);
}

// ---------------------------------------------------------------------------
void App::shortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::GetTopMostPopupModal()) return;
    auto key = [&](ImGuiKey k, bool rep = false) { return ImGui::IsKeyPressed(k, rep); };
    const bool c = io.KeyCtrl || io.KeySuper, sh = io.KeyShift, alt = io.KeyAlt;
    const bool idle = !exp.active;
    if (io.KeyMods != 0 || io.InputQueueCharacters.Size) hadInput = true;
    if (c && !sh && idle) {
        if (key(ImGuiKey_O)) { requestOpen(openMediaDialog()); return; }
        if (key(ImGuiKey_I)) { openFiles(openMediaDialog(), false); return; }
        if (key(ImGuiKey_S)) savePngNow();
        if (key(ImGuiKey_E)) startExport();
        if (key(ImGuiKey_N)) askNew = true;
        if (key(ImGuiKey_K) && settings.clipBuffer) openClipPopup = true;
    }
    if (c && sh && idle && key(ImGuiKey_R)) toggleRecording();
    if (!c && !sh && key(ImGuiKey_F)) { zoom = 1; pan = ImVec2(0, 0); }
    if (!idle || camOn() || tl.mode != Timeline::None) return;
    if (c && key(ImGuiKey_Z, true)) { if (sh) redo(); else undo(); return; }
    if (c && key(ImGuiKey_Y, true)) { redo(); return; }
    if (proj.empty()) return;
    const double t = playT(), f = proj.frame();
    if (c) {
        if (key(ImGuiKey_B)) splitAt(t, sh);
        if (sh) { if (key(ImGuiKey_S)) detachAudio(); return; }
        if (key(ImGuiKey_C)) copySel();
        if (key(ImGuiKey_X)) { copySel(); deleteSel(); }
        if (key(ImGuiKey_V)) paste(t);
        if (key(ImGuiKey_D)) {
            copySel();
            double e = 0;
            for (auto& k : clipboard) e = std::max(e, k.end());
            paste(e);
        }
        if (key(ImGuiKey_A)) { sel.clear(); for (auto& tr : proj.tracks) if (!tr.locked) for (auto& k : tr.clips) sel.insert(k.id); }
        if (key(ImGuiKey_R)) { if (sel.empty()) sel = target(t); focusSpeed = true; }
        auto zoomBy = [&](double k) { const double x = (t - tl.scrollX) * tl.pps; tl.pps = std::clamp(tl.pps * k, 0.5, 2000.0); tl.scrollX = std::max(0.0, t - x / tl.pps); };
        if (key(ImGuiKey_Equal, true) || key(ImGuiKey_KeypadAdd, true)) zoomBy(1.25);
        if (key(ImGuiKey_Minus, true) || key(ImGuiKey_KeypadSubtract, true)) zoomBy(0.8);
        const int v = int(key(ImGuiKey_Period, true)) - int(key(ImGuiKey_Comma, true));
        if (v) { for (int id : sel) if (Clip* k = proj.find(id)) k->volume = std::clamp(k->volume + v * 0.1f, 0.0f, 2.0f); dirty = true; }
        return;
    }
    if (key(ImGuiKey_T)) {
        if (tapClip) { tapKey(); return; }
        if (sel.size() == 1) if (const Clip* k = proj.find(*sel.begin())) if (k->caption()) { startTapping(k->id); return; }
    }
    if (tapClip && (key(ImGuiKey_Escape) || key(ImGuiKey_Space))) { tapClip = 0; player->pause(); return; }
    if (key(ImGuiKey_Space)) setPlaying(!player->playing());
    if (key(ImGuiKey_K)) setPlaying(false);
    for (int d : {1, -1})
        if (key(d > 0 ? ImGuiKey_L : ImGuiKey_J)) {
            const double r = player->playing() && player->rate() * d > 0 ? player->rate() * 2 : d;
            if (tl.skimming) seek(t);
            player->play(std::clamp(r, -8.0, 8.0));
        }
    for (int d : {1, -1})
        if (key(d > 0 ? ImGuiKey_RightArrow : ImGuiKey_LeftArrow, true)) { player->pause(); seek(t + d * f * (sh ? 5 : 1)); }
    if (key(ImGuiKey_DownArrow, true)) { player->pause(); jumpCut(1); }
    if (key(ImGuiKey_UpArrow, true)) { player->pause(); jumpCut(-1); }
    double a, b;
    range(a, b);
    if (key(ImGuiKey_Home)) seek(a);
    if (key(ImGuiKey_End)) { player->pause(); seek(std::max(a, b - f)); }
    if (key(ImGuiKey_Delete) || key(ImGuiKey_Backspace)) deleteSel();
    if (key(ImGuiKey_Escape)) { sel.clear(); tl.blade = false; }
    if (sh) { if (key(ImGuiKey_Z)) tl.fitNext = true; return; }
    if (alt) return;
    if (key(ImGuiKey_Q)) trimAt(true);
    if (key(ImGuiKey_W)) trimAt(false);
    if (key(ImGuiKey_A)) tl.blade = false;
    if (key(ImGuiKey_B)) tl.blade = true;
    if (key(ImGuiKey_V)) { for (int id : target(t)) if (Clip* k = proj.find(id)) k->off = !k->off; dirty = true; }
    if (key(ImGuiKey_N)) { settings.snap = !settings.snap; settings.save(); }
    if (key(ImGuiKey_P)) { settings.magnet = !settings.magnet; settings.save(); if (settings.magnet) afterEdit(); }
    if (key(ImGuiKey_GraveAccent)) { settings.link = !settings.link; settings.save(); }
    if (key(ImGuiKey_S)) { settings.skim = !settings.skim; settings.save(); }
    if (key(ImGuiKey_M)) toggleMarker();
    if (key(ImGuiKey_I)) { inPt = t; if (outPt >= 0 && outPt <= inPt) outPt = -1; }
    if (key(ImGuiKey_O)) { outPt = t; if (inPt >= outPt) inPt = -1; }
    if (key(ImGuiKey_X)) inPt = outPt = -1;
    if (key(ImGuiKey_LeftBracket)) { sel.clear(); for (auto& tr : proj.tracks) for (auto& k : tr.clips) if (k.start < t) sel.insert(k.id); }
    if (key(ImGuiKey_RightBracket)) { sel.clear(); for (auto& tr : proj.tracks) for (auto& k : tr.clips) if (k.end() > t) sel.insert(k.id); }
}

// ---------------------------------------------------------------------------
// Left tabs
static unsigned stripTexture(MediaCache::Item& it) {
    if (!it.tex && it.stripReady && !it.strip.empty()) {
        glGenTextures(1, &it.tex);
        glBindTexture(GL_TEXTURE_2D, it.tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, it.strip.w, it.strip.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, it.strip.rgba.data());
        std::vector<uint8_t>().swap(it.strip.rgba);
        it.strip.rgba.push_back(0);
    }
    return it.tex;
}
static void cellUv(const MediaCache::Item& it, int i, ImVec2& a, ImVec2& b) {
    i = std::clamp(i, 0, it.count - 1);
    const float x = float(i % it.cols) * it.cw, y = float(i / it.cols) * it.ch;
    a = ImVec2((x + 0.5f) / it.strip.w, (y + 0.5f) / it.strip.h);
    b = ImVec2((x + it.cw - 0.5f) / it.strip.w, (y + it.ch - 0.5f) / it.strip.h);
}
static void clipText(ImDrawList* dl, ImVec2 a, float maxX, ImU32 col, const char* s) {
    if (maxX - a.x < 8) return;
    dl->PushClipRect(ImVec2(a.x, a.y - 2), ImVec2(maxX, a.y + 40), true);
    dl->AddText(a, col, s);
    dl->PopClipRect();
}

void App::tabMedia() {
    ImGui::BeginDisabled(exp.active);
    if (accentButton("Import files...", ImVec2(-1, 0))) openFiles(openMediaDialog(), false);
    ImGui::EndDisabled();
    if (proj.media.empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("Photos, videos and sounds you add show up here. Drag them onto the timeline, or double-click to add them to the end.");
        ImGui::PopTextWrapPos();
        return;
    }
    const float h = 50 * uiScale;
    int drop = 0;
    for (size_t i = 0; i < proj.media.size(); ++i) {
        const Media m = proj.media[i];
        ImGui::PushID(m.id);
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        ImGui::InvisibleButton("##m", ImVec2(w, h));
        const bool hov = ImGui::IsItemHovered();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ImGui::GetColorU32(hov ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), 5);
        const ImVec2 t0(p.x + 4, p.y + 4), t1(p.x + 4 + (h - 8) * 1.6f, p.y + h - 4);
        dl->AddRectFilled(t0, t1, IM_COL32(12, 9, 18, 255), 3);
        if (m.kind == MediaKind::Audio) drawIcon(dl, Icon::Speaker, ImVec2((t0.x + t1.x) / 2, (t0.y + t1.y) / 2), 8 * uiScale, IM_COL32(110, 220, 190, 255));
        else {
            auto it = cache.get(m);
            if (unsigned tex = stripTexture(*it)) {
                ImVec2 a, b;
                cellUv(*it, it->count / 3, a, b);
                const float k = std::min((t1.x - t0.x) / it->cw, (t1.y - t0.y) / it->ch), iw = it->cw * k, ih = it->ch * k;
                const ImVec2 c((t0.x + t1.x) / 2, (t0.y + t1.y) / 2);
                dl->AddImage((ImTextureID)(intptr_t)tex, ImVec2(c.x - iw / 2, c.y - ih / 2), ImVec2(c.x + iw / 2, c.y + ih / 2), a, b);
            }
        }
        const float line = ImGui::GetTextLineHeight();
        clipText(dl, ImVec2(t1.x + 8, p.y + h / 2 - line), p.x + w - 6, ImGui::GetColorU32(ImGuiCol_Text), m.name.c_str());
        char info[96];
        if (m.kind == MediaKind::Image) std::snprintf(info, sizeof info, "Photo  %d x %d", m.w, m.h);
        else if (m.kind == MediaKind::Audio) std::snprintf(info, sizeof info, "Sound  %s", fmtTime(m.dur, false).c_str());
        else std::snprintf(info, sizeof info, "%s  %d x %d%s", fmtTime(m.dur, false).c_str(), m.w, m.h, m.audio ? "" : "  no sound");
        clipText(dl, ImVec2(t1.x + 8, p.y + h / 2 + 1), p.x + w - 6, ImGui::GetColorU32(ImGuiCol_TextDisabled), info);
        if (hov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !exp.active) { stopCamera(); sel = {proj.addMediaClip(m, m.kind == MediaKind::Audio ? playT() : -1)}; afterEdit(); }
        if (ImGui::BeginDragDropSource()) {
            ImGui::SetDragDropPayload("SM_MEDIA", &m.id, sizeof m.id);
            ImGui::TextUnformatted(m.name.c_str());
            ImGui::EndDragDropSource();
        } else if (hov) ImGui::SetTooltip("%s\nDrag to the timeline, or double-click to add", m.path.c_str());
        if (ImGui::BeginPopupContextItem("##ctx")) {
            bool used = false;
            for (auto& tr : proj.tracks) for (auto& c : tr.clips) used |= c.media == m.id;
            if (ImGui::MenuItem("Remove from list", nullptr, false, !used)) drop = m.id;
            if (used) ImGui::TextDisabled("Used on the timeline");
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (drop) {
        proj.media.erase(std::remove_if(proj.media.begin(), proj.media.end(), [&](const Media& m) { return m.id == drop; }), proj.media.end());
        dirty = hadInput = true;
    }
}

void App::tabTimed() {
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Drag a block onto the part of the video it should change, then trim its ends. Double-click adds it at the playhead.");
    ImGui::PopTextWrapPos();
    for (const char* group : {"DATAMOSH", "STYLE", "LOOK", "MOTION"}) {
        ui::section(group);
        const float gap = 6 * uiScale, w = (ImGui::GetContentRegionAvail().x - gap) / 2, h = ImGui::GetFrameHeight() * 1.35f;
        int col = 0;
        for (int i = 0; i < int(FxType::Count); ++i) {
            const FxDef& d = fxDef(FxType(i));
            if (std::strcmp(d.group, group)) continue;
            if (col++ % 2) ImGui::SameLine(0, gap);
            ImGui::PushID(i);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##fx", ImVec2(w, h));
            const bool hov = ImGui::IsItemHovered();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), rgba(d.rgb, hov ? 0.42f : 0.27f), 5);
            dl->AddRectFilled(p, ImVec2(p.x + 4 * uiScale, p.y + h), rgba(d.rgb, 1), 5, ImDrawFlags_RoundCornersLeft);
            dl->AddText(ImVec2(p.x + 13 * uiScale, p.y + (h - ImGui::GetFontSize()) / 2), ImGui::GetColorU32(ImGuiCol_Text), d.name);
            if (ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("SM_FX", &i, sizeof i);
                ImGui::TextUnformatted(d.name);
                ImGui::EndDragDropSource();
            } else if (hov) {
                ImGui::SetTooltip("%s", d.tip);
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !exp.active) {
                    if (proj.empty()) notify("Add a video or photo first.");
                    else addFxAt(FxType(i), playT());
                }
            }
            ImGui::PopID();
        }
    }
}

// ---------------------------------------------------------------------------
// Clip / block settings (right side)
void App::drawInspector(float x, float y, float w, float h) {
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::Begin("##inspector", nullptr, ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::BeginDisabled(exp.active || tl.mode != Timeline::None);
    int ti = 0;
    Clip* c = proj.find(*sel.begin(), &ti);
    bool ch = false;
    if (sel.size() > 1 || !c) {
        ui::section("SELECTION");
        ImGui::Text("%d clips selected", int(sel.size()));
    } else if (c->caption()) {
        captionInspector(*c, ch);
        c = proj.find(*sel.begin(), &ti);
    } else if (!c->media) {
        const FxDef& d = fxDef(c->fx);
        ui::section(d.name);
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", d.tip);
        ImGui::PopTextWrapPos();
        const FxDef& def = d;
        for (int i = 0; i < d.n; ++i) ch |= ui::sliderRow(d.p[i].name, &c->p[i], d.p[i].lo, d.p[i].hi, def.p[i].def, d.p[i].fmt, d.p[i].tip);
        const char* cm[] = {"Ink", "Source"};
        if (c->fx == FxType::Ascii) {
            const auto& sets = charsets();
            c->mode = std::clamp(c->mode, 0, int(sets.size()) - 1);
            ui::rowLabel("Characters");
            if (ImGui::BeginCombo("##cs", sets[c->mode].name)) {
                for (int i = 0; i < int(sets.size()); ++i) if (ImGui::Selectable(sets[i].name, i == c->mode)) { c->mode = i; ch = true; }
                ImGui::EndCombo();
            }
            if (c->mode == int(sets.size()) - 1) {
                char b[256];
                std::snprintf(b, sizeof b, "%s", c->text.c_str());
                ui::rowLabel("Custom");
                if (ImGui::InputText("##ct", b, sizeof b)) { c->text = b; ch = true; }
            }
            ui::rowLabel("Color");
            ch |= ui::segmented("ac", &c->colorMode, cm, 2);
            if (!c->colorMode) ch |= ui::colorRow("Ink", c->ink);
        } else if (c->fx == FxType::Dither) {
            ui::rowLabel("Pattern");
            if (ImGui::BeginCombo("##dt", ditherTypeName(c->mode))) {
                for (int i = 0; i < int(DitherType::Count); ++i) if (ImGui::Selectable(ditherTypeName(i), i == c->mode)) { c->mode = i; ch = true; }
                ImGui::EndCombo();
            }
            ui::rowLabel("Color");
            ch |= ui::segmented("dc", &c->colorMode, cm, 2);
            if (!c->colorMode) ch |= ui::colorRow("Ink", c->ink);
        } else if (c->fx == FxType::Pulse) {
            ui::rowLabel("Velocity");
            const char* sh[] = {"Smooth", "Bounce", "Hard"};
            ch |= ui::segmented("ps", &c->mode, sh, 3);
        }
        if (c->fx != FxType::Ascii && c->fx != FxType::Dither && c->fx != FxType::Invert) {
            ui::section("EASE");
            const float half = float(std::min(5.0, c->dur));
            ch |= ui::sliderRow("Fade in", &c->fadeIn, 0, half, 0, "%.2f s");
            ch |= ui::sliderRow("Fade out", &c->fadeOut, 0, half, 0, "%.2f s");
        }
    } else {
        const Media* m = proj.findMedia(c->media);
        const bool sound = m && m->audio, pic = m && m->kind != MediaKind::Audio && proj.tracks[ti].kind == TrackKind::Video, still = m && m->kind == MediaKind::Image;
        ui::section(pic ? still ? "PHOTO" : "VIDEO" : "SOUND");
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(m ? m->name.c_str() : "Missing file");
        if (m && !fileExists(m->path)) ImGui::TextColored(ImVec4(1, 0.6f, 0.4f, 1), "This file was moved or deleted.");
        ImGui::PopTextWrapPos();
        if (!still) {
            float sp = c->speed;
            if (focusSpeed) { ImGui::SetKeyboardFocusHere(); }
            ui::rowLabel("Speed", sp != 1);
            if (focusSpeed) { ImGui::SetKeyboardFocusHere(); focusSpeed = false; }
            if (ImGui::SliderFloat("##speed", &sp, 0.1f, 10.0f, "%.2fx", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp)) {}
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) sp = 1;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Right-click for normal speed, Ctrl+click to type\nSound changes pitch with speed");
            if (sp != c->speed) {
                const double zero = c->start - c->in / c->speed, was = c->speed;
                const int cid = c->id;
                const double src = c->dur * c->speed;   // same footage, new length
                c->speed = sp;
                c->dur = std::max(proj.frame(), proj.snapT(src / sp));
                c->dur = std::min(c->dur, std::max(proj.frame(), std::floor(proj.maxDur(*c) * proj.fps + 1e-3) / proj.fps));
                const int mt = proj.mainTrack();
                if (ti == mt && settings.magnet) proj.packMain(settings.link);
                else for (auto& o : proj.tracks[ti].clips) if (o.start > c->start + 1e-6 && o.start < c->end()) c->dur = o.start - c->start;
                proj.rescaleCaptions(cid, zero, was);
                ch = true;
            }
        }
        if (pic) {
            ui::section("PICTURE");
            ch |= ui::sliderRow("Size", &c->scale, 0.05f, 4, 1, "%.2f");
            ch |= ui::sliderRow("Left / right", &c->x, -1, 1, 0, "%.2f");
            ch |= ui::sliderRow("Up / down", &c->y, -1, 1, 0, "%.2f");
            ch |= ui::sliderRow("Opacity", &c->opacity, 0, 1, 1, "%.2f");
            ui::rowLabel("Blend", c->blend != 0);
            ch |= ImGui::Combo("##bl", &c->blend, "Normal\0Screen\0Add\0Multiply\0");
        }
        if (sound) {
            ui::section("VOLUME");
            ch |= ui::sliderRow("Volume", &c->volume, 0, 2, 1, "%.2f");
            ui::rowLabel("Mute", c->muted);
            ch |= ImGui::Checkbox("##mu", &c->muted);
        }
        ui::section("FADE");
        const float half = float(std::min(10.0, c->dur));
        ch |= ui::sliderRow("Fade in", &c->fadeIn, 0, half, 0, "%.2f s", "Picture and sound");
        ch |= ui::sliderRow("Fade out", &c->fadeOut, 0, half, 0, "%.2f s", "Picture and sound");
    }
    if (c && sel.size() == 1) {
        ImGui::Spacing();
        ImGui::TextDisabled("%s  to  %s   (%.2f s)", fmtTime(c->start).c_str(), fmtTime(c->end()).c_str(), c->dur);
        const float hw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) / 2;
        if (ImGui::Button(c->off ? "Turn on" : "Turn off", ImVec2(hw, 0))) { c->off = !c->off; ch = true; }
        ImGui::SameLine();
        if (ImGui::Button("Delete", ImVec2(hw, 0))) { deleteSel(); ch = false; }
    } else if (sel.size() > 1 && ImGui::Button("Delete all", ImVec2(-1, 0))) deleteSel();
    if (ch) dirty = hadInput = true;
    ImGui::EndDisabled();
    ImGui::End();
}

void App::clipMenu() {
    const double t = playT();
    if (sel.size() == 1) {
        const int id = *sel.begin();
        const Clip* c = proj.find(id);
        const Media* m = c && c->media ? proj.findMedia(c->media) : nullptr;
        if (m && m->audio) { if (ImGui::MenuItem("Auto lyrics...")) askLyrics(id); ImGui::Separator(); }
        if (c && c->caption()) { if (ImGui::MenuItem("Tap it in time", "T")) startTapping(id); if (ImGui::MenuItem("Lyric look...")) forceTab = TabLyrics; ImGui::Separator(); }
    }
    if (ImGui::MenuItem("Split at playhead", "Ctrl+B")) splitAt(t, false);
    if (ImGui::MenuItem("Delete left", "Q")) trimAt(true);
    if (ImGui::MenuItem("Delete right", "W")) trimAt(false);
    ImGui::Separator();
    if (ImGui::MenuItem("Copy", "Ctrl+C")) copySel();
    if (ImGui::MenuItem("Cut", "Ctrl+X")) { copySel(); deleteSel(); }
    if (ImGui::MenuItem("Paste at playhead", "Ctrl+V", false, !clipboard.empty())) paste(t);
    if (ImGui::MenuItem("Duplicate", "Ctrl+D")) { copySel(); double e = 0; for (auto& k : clipboard) e = std::max(e, k.end()); paste(e); }
    ImGui::Separator();
    if (ImGui::MenuItem("Separate sound", "Ctrl+Shift+S")) detachAudio();
    if (ImGui::MenuItem("On / off", "V")) { for (int id : sel) if (Clip* k = proj.find(id)) k->off = !k->off; dirty = hadInput = true; }
    if (ImGui::MenuItem("Delete", "Del")) deleteSel();
}

// ---------------------------------------------------------------------------
float App::timelineHeight(float avail) const {
    const float tab = 24 * uiScale;
    return settings.showTimeline ? std::clamp(settings.timelineH * uiScale, 150 * uiScale, std::max(150 * uiScale, avail - 180 * uiScale)) : tab;
}

void App::drawTimeline(float x, float y, float w, float h) {
    tlMin = ImVec2(x, y); tlMax = ImVec2(x + w, y + h);
    ImGui::SetNextWindowPos(ImVec2(x, y));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.04f, 0.032f, 0.055f, 1));
    ImGui::Begin("##timeline", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                 ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float pad = 12 * uiScale, tabH = 24 * uiScale;
    const bool live = camOn(), edit = !live && !exp.active;

    // ---- tab strip: click the tab to hide, drag the strip to resize ----
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + tabH), IM_COL32(14, 11, 20, 255));
    dl->AddLine(ImVec2(x, y), ImVec2(x + w, y), IM_COL32(60, 40, 75, 255));
    ImGui::PushFont(ui::gSmallFont);
    const char* label = settings.showTimeline ? "TIMELINE  v" : "TIMELINE  ^";
    const ImVec2 ts = ImGui::CalcTextSize(label), sz(ts.x + 20 * uiScale, tabH);
    if (settings.showTimeline) {
        ImGui::SetCursorPos(ImVec2(pad * 0.5f + sz.x, 0));
        ImGui::InvisibleButton("##resize", ImVec2(std::max(10.0f, w - sz.x - pad), tabH * 0.8f));
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
            dl->AddLine(ImVec2(x, y), ImVec2(x + w, y), ImGui::GetColorU32(ui::accent()), 2);
        }
        if (ImGui::IsItemActive()) settings.timelineH = std::clamp((h - ImGui::GetIO().MouseDelta.y) / uiScale, 150.0f, 900.0f);
        if (ImGui::IsItemDeactivated()) settings.save();
    }
    ImGui::SetCursorPos(ImVec2(pad * 0.5f, 0));
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##tltab", sz)) { settings.showTimeline = !settings.showTimeline; settings.save(); }
    const bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(ImVec2(p0.x, p0.y + 3), ImVec2(p0.x + sz.x, p0.y + sz.y), ImGui::GetColorU32(hov ? ImGuiCol_TabHovered : ImGuiCol_Tab), 5, ImDrawFlags_RoundCornersTop);
    if (settings.showTimeline) dl->AddLine(ImVec2(p0.x + 4, p0.y + 3), ImVec2(p0.x + sz.x - 4, p0.y + 3), ImGui::GetColorU32(ui::accent()), 2);
    dl->AddText(ImVec2(p0.x + 10 * uiScale, p0.y + (sz.y - ts.y) * 0.5f + 1), ImGui::GetColorU32(ImGuiCol_Text), label);
    if (hov) ImGui::SetTooltip(settings.showTimeline ? "Hide the timeline" : "Show the timeline");
    const std::string info = live ? "LIVE CAMERA" : exp.active ? "EXPORTING" : fmtTime(playT()) + "  /  " + fmtTime(proj.duration());
    const ImVec2 is = ImGui::CalcTextSize(info.c_str());
    dl->AddText(ImVec2(x + w - is.x - pad, y + (tabH - is.y) * 0.5f), ImGui::GetColorU32(live ? ImGuiCol_PlotHistogram : ImGuiCol_TextDisabled), info.c_str());
    ImGui::PopFont();
    if (!settings.showTimeline) { ImGui::End(); ImGui::PopStyleColor(); ImGui::PopStyleVar(2); return; }

    // ---- toolbar ----
    const float fh = ImGui::GetFrameHeight(), g = 2 * uiScale;
    const bool some = edit && !proj.empty();
    const double f = proj.frame();
    ImGui::SetCursorPos(ImVec2(pad * 0.5f, tabH + 5 * uiScale));
    auto next = [&](float gap) { ImGui::SameLine(0, gap); };
    ImGui::BeginDisabled(!edit);
    if (iconButton("##undo", Icon::Undo, false, "Undo (Ctrl+Z)")) undo();
    next(g);
    if (iconButton("##redo", Icon::Redo, false, "Redo (Ctrl+Shift+Z)")) redo();
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!some);
    next(g * 4);
    if (iconButton("##sel", Icon::Select, !tl.blade, "Select (A)")) tl.blade = false;
    next(g);
    if (iconButton("##blade", Icon::Blade, tl.blade, "Split tool (B): click a clip to cut it")) tl.blade = true;
    next(g * 4);
    if (iconButton("##split", Icon::Split, false, "Split at the playhead (Ctrl+B)")) splitAt(playT(), false);
    next(g);
    if (iconButton("##ql", Icon::CutLeft, false, "Delete left of the playhead (Q)")) trimAt(true);
    next(g);
    if (iconButton("##wr", Icon::CutRight, false, "Delete right of the playhead (W)")) trimAt(false);
    next(g);
    ImGui::BeginDisabled(sel.empty());
    if (iconButton("##del", Icon::Trash, false, "Delete (Del)")) deleteSel();
    ImGui::EndDisabled();
    next(g);
    if (iconButton("##mark", Icon::Marker, false, "Marker (M)")) toggleMarker();

    const float bs = fh * 1.15f, midW = bs * 5 + fh * 0.35f + g * 5;
    const float leftEnd = ImGui::GetItemRectMax().x - x, rightW = bs * 5 + 100 * uiScale + g * 10 + pad;
    const float mid = std::max(leftEnd + g * 5, std::min(w * 0.5f - midW * 0.5f, w - rightW - midW - g * 6));
    ImGui::SameLine();
    ImGui::SetCursorPosX(mid);
    double a, b;
    range(a, b);
    if (iconButton("##start", Icon::ToStart, false, "Go to start (Home)")) seek(a);
    next(g);
    if (iconButton("##prev", Icon::PrevFrame, false, "Previous frame (Left)")) { const double t = playT(); player->pause(); seek(t - f); }
    next(g);
    const bool playing = player->playing();
    if (iconButton("##play", playing ? Icon::Pause : Icon::Play, true, "Play / pause (Space)", 1.5f)) setPlaying(!playing);
    next(g);
    if (iconButton("##next", Icon::NextFrame, false, "Next frame (Right)")) { const double t = playT(); player->pause(); seek(t + f); }
    next(g);
    if (iconButton("##end", Icon::ToEnd, false, "Go to end (End)")) { player->pause(); seek(std::max(a, b - f)); }
    next(g);
    if (iconButton("##loop", Icon::Loop, loop, "Loop")) loop = !loop;

    ImGui::SameLine();
    ImGui::SetCursorPosX(std::max(ImGui::GetItemRectMax().x - x + g * 3, w - rightW));
    if (iconButton("##mag", Icon::Magnet, settings.magnet, "Main track magnet (P): clips close gaps by themselves")) { settings.magnet = !settings.magnet; settings.save(); if (settings.magnet) afterEdit(); }
    next(g);
    if (iconButton("##snap", Icon::Snap, settings.snap, "Snapping (N). Hold Ctrl to skip it once")) { settings.snap = !settings.snap; settings.save(); }
    next(g);
    if (iconButton("##link", Icon::Link, settings.link, "Linked (~): blocks above a clip move with it")) { settings.link = !settings.link; settings.save(); }
    next(g);
    if (iconButton("##skim", Icon::Skim, settings.skim, "Preview under the mouse (S)")) { settings.skim = !settings.skim; settings.save(); }
    next(g * 3);
    float lz = float(std::log2(tl.pps));
    ImGui::SetNextItemWidth(90 * uiScale);
    if (ImGui::SliderFloat("##tz", &lz, -1, 11, "", ImGuiSliderFlags_NoInput)) {
        const double t = playT(), px = (t - tl.scrollX) * tl.pps;
        tl.pps = std::exp2(double(lz));
        tl.scrollX = std::max(0.0, t - px / tl.pps);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("Timeline zoom (Ctrl+wheel)");
    next(g);
    if (iconButton("##fit", Icon::Fit, false, "Fit the whole timeline (Shift+Z)")) tl.fitNext = true;
    ImGui::EndDisabled();

    const float top = tabH + 5 * uiScale + fh + 5 * uiScale;
    ImGui::SetCursorPos(ImVec2(0, top));
    drawLanes(x, y + top, w, h - top);
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

// ---------------------------------------------------------------------------
void App::drawLanes(float x, float y, float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiIO& io = ImGui::GetIO();
    const float S = uiScale, headW = 104 * S, rulerH = 22 * S, gapY = 3 * S;
    const float lx = x + headW, lw = w - headW, ly = y + rulerH, lh = h - rulerH;
    const bool edit = !camOn() && !exp.active;
    const double dur = proj.duration();
    if (tl.fitNext && lw > 50 && dur > 0) { tl.pps = std::clamp((lw - 40 * S) / dur, 0.5, 2000.0); tl.scrollX = 0; tl.fitNext = false; }

    // While dragging, rows are measured on the untouched copy so they don't jump under the mouse.
    const Project& lay = tl.mode == Timeline::Move ? tl.base : proj;
    auto rowH = [&](const Project& p, int i) { return (p.tracks[i].kind == TrackKind::Fx ? 26 : p.tracks[i].kind == TrackKind::Lyrics ? 32 : p.tracks[i].kind == TrackKind::Audio ? 40 : i == p.mainTrack() ? 62 : 50) * S; };
    auto rowsOf = [&](const Project& p, std::vector<float>& tops) {
        float t = 0;
        for (int i = 0; i < int(p.tracks.size()); ++i) { tops.push_back(t); t += rowH(p, i) + gapY; }
        return t;
    };
    std::vector<float> tops, layTops;
    const float total = rowsOf(proj, tops);
    rowsOf(lay, layTops);
    // rows sit low, near the main track, when there is room to spare
    const float slack = std::max(0.0f, lh - total) * 0.4f;
    tl.scrollY = std::clamp(tl.scrollY, 0.0f, std::max(0.0f, total - lh + 10 * S));
    const float y0 = ly + slack - tl.scrollY;
    const float layY0 = y0;
    auto X = [&](double t) { return lx + float((t - tl.scrollX) * tl.pps); };
    auto T = [&](float px) { return tl.scrollX + (px - lx) / tl.pps; };
    const double mt = T(io.MousePos.x);

    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(9, 7, 13, 255));

    // ---- input surfaces ----
    ImGui::SetCursorScreenPos(ImVec2(lx, y));
    ImGui::InvisibleButton("##ruler", ImVec2(std::max(1.0f, lw), rulerH));
    const bool rulerHov = ImGui::IsItemHovered();
    if (ImGui::IsItemActivated() && edit && !proj.empty()) tl.mode = Timeline::Scrub;
    ImGui::SetCursorScreenPos(ImVec2(lx, ly));
    ImGui::InvisibleButton("##lanes", ImVec2(std::max(1.0f, lw), std::max(1.0f, lh)), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hov = ImGui::IsItemHovered();
    const bool press = ImGui::IsItemActivated() && ImGui::IsMouseClicked(ImGuiMouseButton_Left);

    // drops from the MEDIA and TIMED FX tabs
    int ghostFx = -1, ghostMedia = 0;
    auto rowAt = [&](const Project& p, const std::vector<float>& tp, float my) {
        for (int i = 0; i < int(p.tracks.size()); ++i) if (my >= layY0 + tp[i] - gapY / 2 && my < layY0 + tp[i] + rowH(p, i) + gapY / 2) return i;
        return my < layY0 ? -1 : int(p.tracks.size());
    };
    std::vector<double> edges;
    auto collect = [&](const Project& p, const std::set<int>& skip) {
        edges.assign({0.0});
        for (auto& tr : p.tracks) for (auto& c : tr.clips) if (!skip.count(c.id)) { edges.push_back(c.start); edges.push_back(c.end()); }
        for (double m : p.markers) edges.push_back(m);
        if (tl.mode != Timeline::Scrub) edges.push_back(playT());
    };
    auto snap = [&](double t, double* line) {
        if (!settings.snap || io.KeyCtrl) return t;
        double best = 9 * S / tl.pps, r = t;
        for (double e : edges) if (std::fabs(e - t) < best) { best = std::fabs(e - t); r = e; if (line) *line = e; }
        return r;
    };
    tl.snapLine = tl.mode == Timeline::None ? -1 : tl.snapLine;
    if (edit && ImGui::BeginDragDropTarget()) {
        const ImGuiDragDropFlags fl = ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect;
        const int row = rowAt(proj, tops, io.MousePos.y);
        collect(proj, {});
        const double at = std::max(0.0, proj.snapT(snap(mt, &tl.snapLine)));
        if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("SM_FX", fl)) {
            ghostFx = *static_cast<const int*>(pl->Data);
            if (pl->IsDelivery()) {
                if (proj.empty()) notify("Add a video or photo first.");
                else addFxAt(FxType(ghostFx), at, row >= 0 && row < int(proj.tracks.size()) ? row : -1);
                ghostFx = -1;
            }
        }
        if (const ImGuiPayload* pl = ImGui::AcceptDragDropPayload("SM_MEDIA", fl)) {
            ghostMedia = *static_cast<const int*>(pl->Data);
            const Media* found = proj.findMedia(ghostMedia);
            if (pl->IsDelivery() && found) {
                const Media m = *found;
                const int main = proj.mainTrack();
                if (m.kind != MediaKind::Audio && (row >= main || proj.tracks[main].clips.empty())) {
                    const int id = proj.addMediaClip(m, -1);
                    if (settings.magnet) proj.moveMain(id, at, settings.link);
                    else { Clip c = *proj.find(id); proj.erase({id}); c.start = at; proj.place(c, TrackKind::Video, main); }
                    sel = {id};
                } else sel = {proj.addMediaClip(m, at, row >= 0 && row < int(proj.tracks.size()) && proj.tracks[row].kind == (m.kind == MediaKind::Audio ? TrackKind::Audio : TrackKind::Video) ? row : -1)};
                afterEdit();
                ghostMedia = 0;
            }
        }
        ImGui::EndDragDropTarget();
    }

    // ---- wheel ----
    if ((hov || rulerHov) && (io.MouseWheel != 0 || io.MouseWheelH != 0)) {
        if (io.KeyCtrl) {
            const double t = mt;
            tl.pps = std::clamp(tl.pps * std::pow(1.2, double(io.MouseWheel)), 0.5, 2000.0);
            tl.scrollX = t - (io.MousePos.x - lx) / tl.pps;
        } else if (io.KeyShift || io.KeyAlt || io.MouseWheelH != 0 || total <= lh) tl.scrollX -= (io.MouseWheel + io.MouseWheelH) * 70 * S / tl.pps;
        else tl.scrollY -= io.MouseWheel * 36 * S;
    }
    // ---- follow the playhead, or scroll when dragging past an edge ----
    if (player->playing() && tl.mode == Timeline::None) {
        const double t = player->position();
        if (X(t) > lx + lw - 20 * S || X(t) < lx) tl.scrollX = t - 20 * S / tl.pps;
    }
    if (tl.mode != Timeline::None && tl.mode != Timeline::Marquee && tl.moved) {
        if (io.MousePos.x > x + w - 14 * S) tl.scrollX += 600 * S * io.DeltaTime / tl.pps;
        if (io.MousePos.x < lx + 4 * S) tl.scrollX -= 600 * S * io.DeltaTime / tl.pps;
    }
    tl.scrollX = std::clamp(tl.scrollX, 0.0, std::max(0.0, std::max(dur, playT()) + lw * 0.5 / tl.pps));

    // ---- what is under the mouse ----
    int hotId = 0, hotEdge = 0;
    const float grip = 7 * S;
    if (hov && tl.mode == Timeline::None) {
        for (int i = 0; i < int(proj.tracks.size()); ++i) {
            const float ry = y0 + tops[i], rb = ry + rowH(proj, i);
            if (io.MousePos.y < ry || io.MousePos.y >= rb || proj.tracks[i].locked) continue;
            for (auto& c : proj.tracks[i].clips) {
                const float ca = X(c.start), cb = X(c.end()), gr = std::min(grip, (cb - ca) * 0.3f);
                if (io.MousePos.x < ca || io.MousePos.x >= cb) continue;
                hotId = c.id;
                hotEdge = io.MousePos.x < ca + gr ? -1 : io.MousePos.x > cb - gr ? 1 : 0;
            }
        }
        if (hotId && edit) {
            if (tl.blade) hotEdge = 0;
            if (hotEdge) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        }
    }

    // ---- start a gesture ----
    if (press && edit) {
        tl.press = io.MousePos;
        tl.moved = false;
        if (tl.blade && hotId) {
            collect(proj, {});
            std::set<int> made;
            proj.split(snap(mt, nullptr), {hotId}, false, &made);
            if (!made.empty()) { sel = made; afterEdit(false); }
        } else if (hotId) {
            if (io.KeyCtrl || io.KeyShift) { if (!sel.insert(hotId).second) sel.erase(hotId); }
            else if (!sel.count(hotId)) sel = {hotId};
            tl.mode = hotEdge < 0 ? Timeline::TrimL : hotEdge > 0 ? Timeline::TrimR : Timeline::Move;
            tl.base = proj;
            tl.anchor = hotId;
            tl.grabT = mt;
        } else {
            tl.mode = Timeline::Marquee;
            tl.grabT = mt;
            tl.grabY = io.MousePos.y + tl.scrollY;
            tl.selBase = io.KeyCtrl || io.KeyShift ? sel : std::set<int>();
        }
    }
    if (hov && edit && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {   // on release: a popup opened on press is closed again
        if (hotId) { if (!sel.count(hotId)) sel = {hotId}; ImGui::OpenPopup("##clipmenu"); }
        else ImGui::OpenPopup("##lanemenu");
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * S, 10 * S));
    if (ImGui::BeginPopup("##clipmenu")) { clipMenu(); ImGui::EndPopup(); }
    if (ImGui::BeginPopup("##lanemenu")) {
        if (ImGui::MenuItem("Import files...", "Ctrl+I")) openFiles(openMediaDialog(), false);
        if (ImGui::MenuItem("Paste at playhead", "Ctrl+V", false, !clipboard.empty())) paste(playT());
        if (ImGui::MenuItem("Select all", "Ctrl+A")) for (auto& tr : proj.tracks) for (auto& c : tr.clips) sel.insert(c.id);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();

    // ---- run the gesture ----
    const bool down = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (std::fabs(io.MousePos.x - tl.press.x) + std::fabs(io.MousePos.y - tl.press.y) > 4 * S) tl.moved = true;
    const double fr = proj.frame();
    switch (tl.mode) {
        case Timeline::None: break;
        case Timeline::Scrub: {
            collect(proj, {});
            tl.snapLine = -1;
            const double t = std::max(0.0, io.KeyShift ? snap(mt, &tl.snapLine) : mt);
            if (player->playing()) player->pause();
            if (std::fabs(proj.snapT(t) - player->position()) > fr * 0.25) seek(t);
            tl.moved = true;
        } break;
        case Timeline::Marquee: {
            sel = tl.selBase;
            if (!tl.moved) break;
            const double a = std::min(tl.grabT, mt), b = std::max(tl.grabT, mt);
            const float ya = std::min(tl.grabY, io.MousePos.y + tl.scrollY) - tl.scrollY, yb = std::max(tl.grabY, io.MousePos.y + tl.scrollY) - tl.scrollY;
            for (int i = 0; i < int(proj.tracks.size()); ++i) {
                if (proj.tracks[i].locked || y0 + tops[i] > yb || y0 + tops[i] + rowH(proj, i) < ya) continue;
                for (auto& c : proj.tracks[i].clips) if (c.start < b && c.end() > a) sel.insert(c.id);
            }
        } break;
        case Timeline::TrimL: case Timeline::TrimR: {
            if (!tl.moved) break;
            proj = tl.base;
            int ti = 0;
            Clip* c = proj.find(tl.anchor, &ti);
            if (!c) break;
            const bool main = ti == proj.mainTrack(), free = main && settings.magnet;
            const Media* m = c->media ? proj.findMedia(c->media) : nullptr;
            const bool limited = m && m->kind != MediaKind::Image;
            collect(tl.base, {tl.anchor});
            tl.snapLine = -1;
            double lo = 0, hi = 1e9;
            if (!free) for (auto& o : proj.tracks[ti].clips) { if (o.end() <= c->start + 1e-6) lo = std::max(lo, o.end()); if (o.id != c->id && o.start >= c->end() - 1e-6) hi = std::min(hi, o.start); }
            else lo = -1e9;
            if (tl.mode == Timeline::TrimL) {
                if (limited) lo = std::max(lo, c->start - c->in / c->speed);
                else if (free) lo = c->start - 3600;
                const double t = std::clamp(proj.snapT(snap(c->start + mt - tl.grabT, &tl.snapLine)), lo, c->end() - fr);
                const double d = t - c->start;
                if (limited) c->in = std::max(0.0, c->in + d * c->speed);
                else if (c->caption()) c->in += d;
                c->start = t; c->dur -= d;
            } else {
                const double t = std::clamp(proj.snapT(snap(c->end() + mt - tl.grabT, &tl.snapLine)), c->start + fr, hi);
                c->dur = std::max(fr, std::min(t - c->start, std::max(fr, std::floor(proj.maxDur(*c) * proj.fps + 1e-3) / proj.fps)));
                if (free) { proj.packMain(settings.link); proj.followOwners(settings.link); }
            }
            dirty = true;
        } break;
        case Timeline::Move: {
            if (!tl.moved) break;
            proj = tl.base;
            tl.snapLine = -1;
            tl.ghostY = io.MousePos.y;
            int ti = 0;
            const Clip* ac = tl.base.find(tl.anchor, &ti);
            if (!ac || !sel.count(tl.anchor)) break;
            const TrackKind kind = tl.base.tracks[ti].kind;
            collect(tl.base, sel);
            double first = 1e18;
            for (auto& tr : tl.base.tracks) for (auto& c : tr.clips) if (sel.count(c.id)) first = std::min(first, c.start);
            double d = mt - tl.grabT;
            double l1 = -1, l2 = -1;
            const double s1 = snap(ac->start + d, &l1), s2 = snap(ac->end() + d, &l2);
            const double d1 = s1 - ac->start - d, d2 = s2 - ac->end() - d;
            if (l1 >= 0 && (l2 < 0 || std::fabs(d1) <= std::fabs(d2))) { d += d1; tl.snapLine = l1; }
            else if (l2 >= 0) { d += d2; tl.snapLine = l2; }
            d = std::max(proj.snapT(d), -first);
            // which row is it over?
            const int row = rowAt(tl.base, layTops, io.MousePos.y), main = tl.base.mainTrack(), nT = int(tl.base.tracks.size());
            int to = ti;
            bool fresh = false;
            if (row >= 0 && row < nT && tl.base.tracks[row].kind == kind && !tl.base.tracks[row].locked) to = row;
            else if (kind == TrackKind::Video) { if (row > main) to = main; else fresh = true; }
            else if (kind != TrackKind::Audio) {
                if (row < 0) fresh = true;
                else if (row >= nT || tl.base.tracks[row].kind != kind) {   // nearest row of its own kind
                    int best = 1 << 20;
                    for (int i = 0; i < nT; ++i) if (tl.base.tracks[i].kind == kind && std::abs(i - row) < best) { best = std::abs(i - row); to = i; }
                }
            }
            else if (row >= nT) fresh = true;
            std::vector<Clip> mv;
            std::vector<int> from;
            for (int i = 0; i < nT; ++i) for (auto& c : tl.base.tracks[i].clips) if (sel.count(c.id) && !tl.base.tracks[i].locked) { mv.push_back(c); from.push_back(i); }
            if (settings.magnet && ti == main && to == main && !fresh && mv.size() == 1) {
                proj.moveMain(tl.anchor, ac->start + d + (d > 0 ? ac->dur : 0) , settings.link);
                tl.snapLine = -1;
            } else {
                const int stepBy = to - ti;
                proj.erase(sel);
                bool touchedMain = false;
                for (int i : from) touchedMain |= i == main;
                if (settings.magnet && touchedMain) proj.packMain(settings.link);
                std::vector<Clip> toMain;
                for (size_t k = 0; k < mv.size(); ++k) {
                    Clip c = mv[k];
                    c.start = std::max(0.0, proj.snapT(c.start + d));
                    const TrackKind ck = tl.base.tracks[from[k]].kind;
                    int dst = from[k] + (ck == kind ? stepBy : 0);
                    if (dst < 0 || dst >= nT || tl.base.tracks[dst].kind != ck) dst = from[k];
                    if (dst == main && settings.magnet) { toMain.push_back(c); continue; }
                    const int id = tl.base.tracks[dst].id;
                    if (fresh && ck == kind) {
                        int t = -1;   // clips dragged to an empty area share one new track if they fit
                        for (int i = 0; i < int(proj.tracks.size()); ++i) {
                            bool old = false;
                            for (auto& q : tl.base.tracks) old |= q.id == proj.tracks[i].id;
                            if (!old && proj.tracks[i].kind == ck && proj.freeAt(i, c.start, c.end(), {})) t = i;
                        }
                        if (t < 0) t = proj.addTrack(ck);
                        proj.tracks[t].clips.push_back(c);
                        proj.sortAll();
                        continue;
                    }
                    int now = -1;
                    for (int i = 0; i < int(proj.tracks.size()); ++i) if (proj.tracks[i].id == id) now = i;
                    proj.place(c, ck, now);
                }
                double at = -1;
                for (auto& c : toMain) {
                    proj.insertMain(c, at < 0 ? c.start : at, settings.link);
                    at = proj.find(c.id)->end() + 1e-4;
                }
            }
            proj.followOwners(settings.link, sel);
            dirty = true;
        } break;
    }
    if (tl.mode != Timeline::None && !down) {
        if (tl.mode == Timeline::Move && !tl.moved && !io.KeyCtrl && !io.KeyShift) sel = {tl.anchor};
        const bool edited = tl.moved && (tl.mode == Timeline::Move || tl.mode == Timeline::TrimL || tl.mode == Timeline::TrimR);
        if (tl.mode == Timeline::Marquee && !tl.moved) { sel = tl.selBase; if (tl.selBase.empty()) { player->pause(); seek(mt); } }
        tl.mode = Timeline::None;
        if (edited) afterEdit();
        tl.base = Project();
        hadInput = true;
    }

    // ---- preview under the mouse ----
    const bool canSkim = settings.skim && edit && (hov || rulerHov) && tl.mode == Timeline::None && !player->playing() && !proj.empty();
    if (canSkim) {
        if (!tl.skimming) { tl.skimBack = player->position(); tl.skimming = true; }
        const double t = std::clamp(proj.snapT(mt), 0.0, std::max(0.0, dur - fr));
        if (std::fabs(t - player->position()) > fr * 0.4) player->seek(t);
    } else if (tl.skimming) { tl.skimming = false; if (!player->playing()) player->seek(tl.skimBack); }

    // ================= drawing =================
    if (tops.size() != proj.tracks.size()) { tops.clear(); rowsOf(proj, tops); }
    dl->PushClipRect(ImVec2(x, y), ImVec2(x + w, y + h), true);
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, ly), IM_COL32(17, 13, 24, 255));
    dl->PushClipRect(ImVec2(lx, y), ImVec2(x + w, y + h), true);
    // ruler
    {
        static const double steps[] = {0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1800, 3600};
        double st = steps[14];
        for (double q : steps) if (q * tl.pps >= 74 * S) { st = q; break; }
        ImGui::PushFont(ui::gSmallFont);
        for (int64_t k = int64_t(tl.scrollX / st); k * st < T(lx + lw); ++k) {
            const float px = X(k * st);
            dl->AddLine(ImVec2(px, ly - 7 * S), ImVec2(px, ly), IM_COL32(120, 95, 140, 200));
            dl->AddText(ImVec2(px + 4 * S, y + 2 * S), IM_COL32(140, 125, 160, 255), fmtTime(k * st, st < 1).c_str());
            for (int q = 1; q < 5; ++q) dl->AddLine(ImVec2(X((k + q / 5.0) * st), ly - 3 * S), ImVec2(X((k + q / 5.0) * st), ly), IM_COL32(90, 70, 105, 160));
        }
        ImGui::PopFont();
    }
    for (double m : proj.markers) {
        const float px = X(m);
        dl->AddTriangleFilled(ImVec2(px - 5 * S, y + 1), ImVec2(px + 5 * S, y + 1), ImVec2(px, y + 9 * S), IM_COL32(90, 220, 255, 255));
        dl->AddLine(ImVec2(px, y), ImVec2(px, y + h), IM_COL32(90, 220, 255, 60));
    }
    if (inPt > 0 || outPt > 0) {
        double a, b;
        range(a, b);
        dl->AddRectFilled(ImVec2(X(a), y), ImVec2(X(b), y + 4 * S), ImGui::GetColorU32(ui::accent(0.8f)));
        dl->AddRectFilled(ImVec2(lx, ly), ImVec2(X(a), y + h), IM_COL32(0, 0, 0, 110));
        dl->AddRectFilled(ImVec2(X(b), ly), ImVec2(x + w, y + h), IM_COL32(0, 0, 0, 110));
    }
    dl->PushClipRect(ImVec2(lx, ly), ImVec2(x + w, y + h), true);
    ImGui::PushFont(ui::gSmallFont);
    const float tH = ImGui::GetTextLineHeight();
    auto drawClip = [&](const Clip& c, TrackKind kind, float ry, float rh, int alpha) {
        const float a = X(c.start), b = X(c.end());
        if (b < lx - 2 || a > lx + lw + 2) return;
        const bool on = sel.count(c.id) > 0;
        const float ra = std::max(a, lx - 8.0f), rb = std::max(ra + 2, std::min(b, lx + lw + 8));
        const ImVec2 p(a, ry), q(std::max(a + 2, b - 1), ry + rh);
        dl->PushClipRect(ImVec2(ra, ry), ImVec2(rb, ry + rh), true);
        const Media* m = c.media ? proj.findMedia(c.media) : nullptr;
        if (kind == TrackKind::Fx) {
            const FxDef& d = fxDef(c.fx);
            dl->AddRectFilled(p, q, rgba(d.rgb, c.off ? 0.2f : 0.5f, alpha), 4 * S);
            dl->AddRectFilled(p, ImVec2(p.x + 3 * S, q.y), rgba(d.rgb, 1, alpha), 4 * S, ImDrawFlags_RoundCornersLeft);
            clipText(dl, ImVec2(std::max(a, lx) + 8 * S, ry + (rh - tH) / 2), b - 4, IM_COL32(255, 250, 255, alpha), d.name);
        } else if (kind == TrackKind::Lyrics) {
            const Clip* o = c.owner ? proj.find(c.owner) : nullptr;
            const bool cut = c.off || (o && (c.end() <= o->start || c.start >= o->end()));
            dl->AddRectFilled(p, q, cut ? IM_COL32(50, 38, 30, alpha) : IM_COL32(118, 74, 30, alpha), 4 * S);
            const int pal = proj.styles[size_t(c.style)].palette;
            for (auto& y : c.syl) {   // a tick per syllable, in its rhyme color
                const float sx = X(c.start - c.in + y.t), sw = std::max(2.0f, float(y.dur * tl.pps) - 1);
                if (sx + sw < ra || sx > rb) continue;
                const float* rc = rhymeColor(pal, std::max(0, y.rhyme));
                dl->AddRectFilled(ImVec2(sx, ry + rh - 6 * S), ImVec2(sx + sw, ry + rh - 2 * S), y.rhyme >= 0 ? ImGui::GetColorU32(ImVec4(rc[0], rc[1], rc[2], alpha / 255.0f)) : IM_COL32(230, 200, 160, alpha / 2), 1);
            }
            clipText(dl, ImVec2(std::max(a, lx) + 6 * S, ry + 3 * S), b - 4, IM_COL32(255, 244, 228, cut ? alpha / 2 : alpha), proj.captionText(c).c_str());
        } else {
            const bool audio = kind == TrackKind::Audio;
            dl->AddRectFilled(p, q, audio ? IM_COL32(20, 78, 72, alpha) : IM_COL32(56, 38, 84, alpha), 4 * S);
            const float bar = audio ? 0 : tH + 3 * S, wave = m && m->audio && !audio ? rh * 0.26f : 0;
            const float s0 = ry + bar, s1 = ry + rh - wave;
            if (m) {
                auto it = cache.get(*m);
                if (!audio) if (unsigned tex = stripTexture(*it)) {
                    const float cw = std::max(8.0f, (s1 - s0) * it->cw / it->ch);
                    for (float px = a + std::floor((ra - a) / cw) * cw; px < rb; px += cw) {
                        const double st = c.in + ((px - a) / tl.pps + cw * 0.5 / tl.pps) * c.speed;
                        ImVec2 u, v;
                        cellUv(*it, int(st / it->step), u, v);
                        dl->AddImage((ImTextureID)(intptr_t)tex, ImVec2(px, s0), ImVec2(px + cw, s1), u, v, IM_COL32(255, 255, 255, alpha));
                    }
                }
                if ((audio || wave > 0) && it->peaksReady && !it->peaks.empty()) {
                    const float w0 = audio ? ry + tH : s1, w1 = ry + rh - 1, wh = w1 - w0;
                    if (!audio) dl->AddRectFilled(ImVec2(ra, w0), ImVec2(rb, ry + rh), IM_COL32(24, 40, 62, alpha));
                    const ImU32 wc = c.muted ? IM_COL32(100, 100, 110, alpha) : audio ? IM_COL32(90, 220, 190, alpha) : IM_COL32(110, 170, 240, alpha);
                    for (float px = std::floor(ra); px < rb; px += 2) {
                        const double t0 = c.in + (px - a) / tl.pps * c.speed, t1 = t0 + 2 / tl.pps * c.speed;
                        const int i0 = std::max(0, int(t0 * 100)), i1 = std::min(int(it->peaks.size()), int(t1 * 100) + 1);
                        int v = 0;
                        for (int i = i0; i < i1; i += std::max(1, (i1 - i0) / 16)) v = std::max<int>(v, it->peaks[size_t(i)]);
                        const float hh = std::max(1.0f, std::min(1.0f, v / 255.0f * std::min(1.5f, c.volume)) * wh);
                        dl->AddRectFilled(ImVec2(px, w1 - hh), ImVec2(px + 1.4f, w1), wc);
                    }
                }
            }
            char name[300];
            if (c.speed != 1) std::snprintf(name, sizeof name, "%.2fx  %s", c.speed, m ? m->name.c_str() : "Missing file");
            else std::snprintf(name, sizeof name, "%s", m ? m->name.c_str() : "Missing file");
            clipText(dl, ImVec2(std::max(a, lx) + 6 * S, ry + 1 * S), b - 4, IM_COL32(240, 232, 250, alpha), name);
            if (c.off) dl->AddRectFilled(p, q, IM_COL32(8, 6, 12, 170), 4 * S);
        }
        if (c.fadeIn > 0) dl->AddTriangleFilled(p, ImVec2(X(c.start + c.fadeIn), ry), ImVec2(a, ry + rh), IM_COL32(0, 0, 0, 120));
        if (c.fadeOut > 0) dl->AddTriangleFilled(ImVec2(X(c.end() - c.fadeOut), ry), ImVec2(q.x, ry), q, IM_COL32(0, 0, 0, 120));
        if (on) {
            dl->AddRect(p, q, IM_COL32(255, 245, 255, 255), 4 * S, 0, 2 * S);
            for (float ex : {p.x + 3 * S, q.x - 3 * S}) dl->AddLine(ImVec2(ex, ry + rh * 0.3f), ImVec2(ex, ry + rh * 0.7f), IM_COL32(255, 245, 255, 255), 2 * S);
        } else if (hotId == c.id) dl->AddRect(p, q, IM_COL32(255, 235, 255, 130), 4 * S);
        dl->PopClipRect();
    };
    for (int i = 0; i < int(proj.tracks.size()); ++i) {
        const float ry = y0 + tops[i], rh = rowH(proj, i);
        dl->AddRectFilled(ImVec2(lx, ry), ImVec2(x + w, ry + rh), i == proj.mainTrack() ? IM_COL32(27, 20, 37, 255) : IM_COL32(18, 14, 25, 255));
        for (auto& c : proj.tracks[i].clips) drawClip(c, proj.tracks[i].kind, ry, rh, proj.tracks[i].hidden ? 90 : 255);
        if (proj.tracks[i].locked) for (float px = lx - std::fmod(float(tl.scrollX * tl.pps), 14 * S); px < x + w; px += 14 * S) dl->AddLine(ImVec2(px, ry + rh), ImVec2(px + rh * 0.5f, ry), IM_COL32(255, 255, 255, 14));
    }
    // dragged clip follows the mouse while the magnet reorders underneath
    if (tl.mode == Timeline::Move && tl.moved) {
        int ti = 0;
        if (const Clip* c = tl.base.find(tl.anchor, &ti)) {
            Clip g = *c;
            g.start += mt - tl.grabT;
            const float rh = rowH(tl.base, ti);
            drawClip(g, tl.base.tracks[ti].kind, tl.ghostY - rh / 2, rh, 120);
        }
    }
    if (ghostFx >= 0) {
        const FxDef& d = fxDef(FxType(ghostFx));
        const double t = tl.snapLine >= 0 ? tl.snapLine : mt;
        const ImVec2 p(X(t), io.MousePos.y - 13 * S), q(X(t + (isMosh(FxType(ghostFx)) ? 1.5 : 2.0)), io.MousePos.y + 13 * S);
        dl->AddRectFilled(p, q, rgba(d.rgb, 0.7f, 190), 4 * S);
        dl->AddRect(p, q, rgba(d.rgb, 1), 4 * S, 0, 2);
    }
    if (ghostMedia) if (const Media* m = proj.findMedia(ghostMedia)) {
        const double t = tl.snapLine >= 0 ? tl.snapLine : mt;
        dl->AddRectFilled(ImVec2(X(t), io.MousePos.y - 22 * S), ImVec2(X(t + (m->kind == MediaKind::Image ? 5 : m->dur)), io.MousePos.y + 22 * S), IM_COL32(150, 100, 220, 120), 4 * S);
    }
    if (tl.mode == Timeline::Marquee && tl.moved) {
        const ImVec2 a(X(tl.grabT), tl.grabY - tl.scrollY);
        const ImVec2 p(std::min(a.x, io.MousePos.x), std::min(a.y, io.MousePos.y)), q(std::max(a.x, io.MousePos.x), std::max(a.y, io.MousePos.y));
        dl->AddRectFilled(p, q, ImGui::GetColorU32(ui::accent(0.12f)));
        dl->AddRect(p, q, ImGui::GetColorU32(ui::accent(0.8f)));
    }
    ImGui::PopFont();
    if (tl.snapLine >= 0) dl->AddLine(ImVec2(X(tl.snapLine), ly), ImVec2(X(tl.snapLine), y + h), IM_COL32(90, 240, 220, 230), 1.5f * S);
    if (proj.empty()) {
        const char* msg = camOn() ? "Live camera - use Record or Clip to capture it" : "Drop photos, videos or music here";
        const ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(ImVec2(lx + (lw - ts.x) / 2, ly + (lh - ts.y) / 2), ImGui::GetColorU32(ImGuiCol_TextDisabled), msg);
    }
    dl->PopClipRect();
    // blade line, skim line, playhead
    if (tl.blade && hotId) dl->AddLine(ImVec2(io.MousePos.x, ly), ImVec2(io.MousePos.x, y + h), IM_COL32(255, 220, 90, 230), 1.5f * S);
    if (tl.skimming) dl->AddLine(ImVec2(X(player->position()), y), ImVec2(X(player->position()), y + h), IM_COL32(255, 210, 110, 200), 1);
    if (!proj.empty()) {
        const float px = X(playT());
        dl->AddLine(ImVec2(px, y), ImVec2(px, y + h), IM_COL32(250, 240, 255, 255), 1.6f * S);
        dl->AddRectFilled(ImVec2(px - 5 * S, y), ImVec2(px + 5 * S, y + 10 * S), IM_COL32(250, 240, 255, 255), 2 * S);
        dl->AddTriangleFilled(ImVec2(px - 5 * S, y + 9 * S), ImVec2(px + 5 * S, y + 9 * S), ImVec2(px, y + 15 * S), IM_COL32(250, 240, 255, 255));
    }
    dl->PopClipRect();

    // ---- track headers ----
    dl->AddRectFilled(ImVec2(x, y), ImVec2(lx, y + h), IM_COL32(14, 11, 20, 255));
    dl->AddLine(ImVec2(lx, y), ImVec2(lx, y + h), IM_COL32(60, 40, 75, 255));
    {   // speaker level and volume
        const float cy = y + rulerH / 2;
        ImGui::SetCursorScreenPos(ImVec2(x + 6 * S, y));
        const bool click = ImGui::InvisibleButton("##mute", ImVec2(20 * S, rulerH));
        if (click) { settings.volume = settings.volume > 0 ? 0.0f : 1.0f; player->setVolume(settings.volume); settings.save(); }
        drawIcon(dl, settings.volume > 0 ? Icon::Speaker : Icon::SpeakerOff, ImVec2(x + 15 * S, cy), 5.5f * S, IM_COL32(190, 175, 205, 255));
        const float bx = x + 30 * S, bw = headW - 40 * S;
        ImGui::SetCursorScreenPos(ImVec2(bx, y));
        ImGui::InvisibleButton("##vol", ImVec2(bw, rulerH));
        if (ImGui::IsItemActive()) { settings.volume = std::clamp((io.MousePos.x - bx) / bw, 0.0f, 1.0f); player->setVolume(settings.volume); }
        if (ImGui::IsItemDeactivated()) settings.save();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(player->hasSound() ? "Listening volume (exports are not changed)" : "No speakers or headphones found");
        dl->AddRectFilled(ImVec2(bx, cy - 3 * S), ImVec2(bx + bw, cy + 3 * S), IM_COL32(40, 30, 52, 255), 3);
        dl->AddRectFilled(ImVec2(bx, cy - 3 * S), ImVec2(bx + bw * settings.volume, cy + 3 * S), IM_COL32(95, 70, 120, 255), 3);
        const float lv = player->playing() ? std::min(1.0f, player->level()) : 0;
        if (lv > 0.01f) dl->AddRectFilled(ImVec2(bx, cy - 1.5f * S), ImVec2(bx + bw * settings.volume * lv, cy + 1.5f * S), lv > 0.95f ? IM_COL32(255, 110, 90, 255) : IM_COL32(110, 230, 170, 255), 2);
    }
    dl->PushClipRect(ImVec2(x, ly), ImVec2(lx, y + h), true);
    ImGui::PushFont(ui::gSmallFont);
    int overlay = 0, sound = 0;
    for (auto& t : proj.tracks) overlay += t.kind == TrackKind::Video;
    --overlay;
    for (int i = 0; i < int(proj.tracks.size()); ++i) {
        Track& t = proj.tracks[i];
        const float ry = y0 + tops[i], rh = rowH(proj, i);
        if (ry + rh < ly || ry > y + h) { if (t.kind == TrackKind::Video) --overlay; continue; }
        char name[32];
        if (t.kind == TrackKind::Fx) std::snprintf(name, sizeof name, "FX");
        else if (t.kind == TrackKind::Lyrics) std::snprintf(name, sizeof name, "Lyrics");
        else if (t.kind == TrackKind::Audio) std::snprintf(name, sizeof name, "Sound %d", ++sound);
        else if (i == proj.mainTrack()) std::snprintf(name, sizeof name, "Main");
        else std::snprintf(name, sizeof name, "Layer %d", overlay--);
        const bool tall = rh > 36 * S;
        dl->AddRectFilled(ImVec2(x, ry), ImVec2(lx - 1, ry + rh), IM_COL32(20, 15, 28, 255));
        dl->AddText(ImVec2(x + 8 * S, tall ? ry + 5 * S : ry + (rh - tH) / 2), ImGui::GetColorU32(ImGuiCol_Text), name);
        ImGui::PushID(t.id);
        const float bs = 18 * S, by = tall ? ry + rh - bs - 3 * S : ry + (rh - bs) / 2;
        float bx = lx - 5 * S - bs;
        auto btn = [&](const char* id, Icon ic, bool lit, const char* tip) {
            if (by < ly - bs || by > y + h) { bx -= bs + 2 * S; return false; }
            ImGui::SetCursorScreenPos(ImVec2(bx, by));
            const bool r = ImGui::InvisibleButton(id, ImVec2(bs, bs)) && edit;
            drawIcon(dl, ic, ImVec2(bx + bs / 2, by + bs / 2), 5 * S, lit ? ImGui::GetColorU32(ui::accent()) : ImGui::IsItemHovered() ? IM_COL32(255, 245, 255, 255) : IM_COL32(140, 125, 155, 255));
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
            bx -= bs + 2 * S;
            return r;
        };
        bool ch = false;
        if (btn("l", t.locked ? Icon::Lock : Icon::Unlock, t.locked, t.locked ? "Unlock track" : "Lock track")) { t.locked = !t.locked; ch = true; }
        if (t.kind != TrackKind::Audio && btn("h", t.hidden ? Icon::EyeOff : Icon::Eye, t.hidden, t.hidden ? "Show track" : "Hide track")) { t.hidden = !t.hidden; ch = true; }
        if (t.kind != TrackKind::Fx && t.kind != TrackKind::Lyrics && btn("m", t.muted ? Icon::SpeakerOff : Icon::Speaker, t.muted, t.muted ? "Unmute track" : "Mute track")) { t.muted = !t.muted; ch = true; }
        if (ch) dirty = hadInput = true;
        ImGui::PopID();
    }
    ImGui::PopFont();
    dl->PopClipRect();
    dl->PopClipRect();
}
