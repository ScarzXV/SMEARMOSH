// LYRICS tab, caption settings, auto-lyrics dialog and tap timing.
#include "app.h"
#include "lyrics.h"
#include "phonetics.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

static void rgb(float* c, float r, float g, float b) { c[0] = r; c[1] = g; c[2] = b; }
struct LyPreset { const char* name; void (*make)(LyricStyle&); };
static const LyPreset kLyPresets[] = {
    {"Neon ink", [](LyricStyle&) {}},
    {"On fire", [](LyricStyle& s) { s.font = "Anton"; s.swaps = "Bangers|Rubik Wet Paint|New Rocker"; s.upper = true; s.fill = int(LyFill::Fire); s.in = int(LyIn::Slam); s.write = false; s.drip = 0; s.swapAmount = 0.3f;
        s.glow = 0.6f; rgb(s.glowCol, 1, 0.35f, 0.05f); s.rhymeTint = 0.3f; s.palette = 1; s.shake = 0.6f; s.outline = 0.2f; s.out = int(LyOut::Explode); }},
    {"Gothic drip", [](LyricStyle& s) { s.font = "Unifraktur Cook"; s.swaps = "Pirata One|New Rocker|Pinyon Script"; s.drip = 1.1f; s.nib = 0.6f; s.swell = 0.6f; s.out = int(LyOut::Melt); s.outTime = 0.5f; s.palette = 1; s.penSpeed = 2; }},
    {"Gold pen", [](LyricStyle& s) { s.font = "Great Vibes"; s.swap = false; s.layout = int(LyLayout::Line); s.size = 1.35f; s.fill = int(LyFill::Chrome); rgb(s.col, 1, 0.8f, 0.3f); s.palette = 3; s.drip = 0; s.nib = 0.7f; s.outline = 0.1f; s.glow = 0.5f; rgb(s.glowCol, 1, 0.7f, 0.2f);
        s.in = int(LyIn::None); s.shake = 0; s.split = 0; s.out = int(LyOut::Unwrite); s.outTime = 0.4f; }},
    {"Graffiti slam", [](LyricStyle& s) { s.font = "Permanent Marker"; s.swaps = "Sedgwick Ave|Rubik Wet Paint|Bangers|Mr Dafoe"; s.in = int(LyIn::Slam); s.inTime = 0.14f; s.shake = 0.8f; s.split = 0.7f; s.tilt = 0.8f; s.swapAmount = 0.6f; s.palette = 5; s.write = false; s.outline = 0.4f; }},
    {"One word", [](LyricStyle& s) { s.layout = int(LyLayout::Word); s.font = "Bangers"; s.swaps = "Anton|Permanent Marker|Unifraktur Cook"; s.swapUnit = 1; s.swapRate = 0; s.write = false; s.in = int(LyIn::Pop); s.inTime = 0.12f; s.drip = 0; s.split = 0.6f; s.bounce = 0.7f; s.upper = true; s.fill = int(LyFill::Gradient); s.outline = 0.45f; }},
    {"Scattered chaos", [](LyricStyle& s) { s.layout = int(LyLayout::Scatter); s.scatter = 1; s.in = int(LyIn::Random); s.swapRate = 1; s.swapAmount = 0.7f; s.out = int(LyOut::Explode); s.shake = 0.6f; s.split = 0.6f; s.write = false; }},
    {"Clean karaoke", [](LyricStyle& s) { s.layout = int(LyLayout::Line); s.font = "Anton"; s.swap = s.write = s.ink = false; s.in = int(LyIn::None); s.shake = s.split = s.tilt = 0; s.bounce = 0.15f; s.y = 0.62f; s.outline = 0.35f; s.glow = 0; }},
};

// ---------------------------------------------------------------------------
static bool fontCombo(const char* id, std::string& v) {
    bool ch = false;
    if (ui::beginCombo(id, v.c_str(), ImGuiComboFlags_HeightLarge)) {
        std::string group;
        for (auto& f : LyricFonts::get().faces()) {
            if (f.group != group) { group = f.group; ImGui::TextDisabled("%s", group.c_str()); }
            if (ImGui::Selectable(f.name.c_str(), f.name == v)) { v = f.name; ch = true; }
        }
        ImGui::EndCombo();
    }
    return ch;
}

static bool fontPool(LyricStyle& s) {
    bool ch = false;
    auto has = [&](const std::string& n) { return ("|" + s.swaps + "|").find("|" + n + "|") != std::string::npos; };
    int n = 0;
    for (auto& f : LyricFonts::get().faces()) n += has(f.name);
    char b[48];
    std::snprintf(b, sizeof b, n == 1 ? "%d font" : "%d fonts", n);
    ui::rowLabel("Mix in");
    if (ui::beginCombo("##pool", b, ImGuiComboFlags_HeightLarge)) {
        std::string group;
        for (auto& f : LyricFonts::get().faces()) {
            if (f.group != group) { group = f.group; ImGui::TextDisabled("%s", group.c_str()); }
            bool on = has(f.name);
            if (ImGui::Checkbox(f.name.c_str(), &on)) {
                std::string o;
                for (auto& q : LyricFonts::get().faces()) if (q.name == f.name ? on : has(q.name)) o += (o.empty() ? "" : "|") + q.name;
                s.swaps = o;
                ch = true;
            }
        }
        ImGui::EndCombo();
    }
    return ch;
}

bool App::lyricStyleUi(LyricStyle& s) {
    const LyricStyle d;
    bool ch = false;
    ui::rowLabel("Font");
    ch |= fontCombo("##font", s.font);
    if (ui::quietButton("Add your own font...", ImVec2(-1, 0))) {
        for (auto& f : openFontDialog()) {
            const std::string dir = joinPath(configDir(), "fonts");
            ensureDir(dir);
            std::string name;
            if (!LyricFonts::get().addFile(f, name)) { notify("That file is not a font SMEARMOSH can read.", 5); continue; }
            copyFileTo(f, joinPath(dir, f.substr(f.find_last_of("/\\") + 1)));
            s.font = name;
            ch = true;
        }
    }

    if (ui::section("Font swaps", &s.swap)) {
        ch |= fontPool(s);
        ui::rowLabel("Swap every");
        const char* r[] = {"Syl", "1/2", "Beat", "2"};
        ch |= ui::segmented("swr", &s.swapRate, r, 4);
        ui::rowLabel("Change");
        const char* u[] = {"Syllables", "Words"};
        ch |= ui::segmented("swu", &s.swapUnit, u, 2);
        ch |= ui::sliderRow("Amount", &s.swapAmount, 0, 1, d.swapAmount, "%.2f", "How many are in another font at once");
        ch |= ui::sliderRow("Morph", &s.morph, 0, 1, d.morph, "%.2f", "0 = hard cut, higher = shapes melt into each other");
    }
    if (ui::section("Writes itself", &s.write)) {
        ch |= ui::sliderRow("Pen speed", &s.penSpeed, 0.3f, 5, d.penSpeed, "%.2fx", "1 = finishes exactly when the syllable ends");
        ch |= ui::sliderRow("Pen tip light", &s.penGlow, 0, 1, d.penGlow);
    }
    if (ui::section("Living ink", &s.ink)) {
        ch |= ui::sliderRow("Swell", &s.swell, 0, 1.5f, d.swell, "%.2f", "Strokes fatten on every syllable and beat");
        ch |= ui::sliderRow("Weight", &s.weight, -1, 1.5f, d.weight, "%.2f", "Thinner or bolder all the time");
        ch |= ui::sliderRow("Nib contrast", &s.nib, 0, 1.5f, d.nib, "%.2f", "Thick and thin strokes, like a calligraphy pen");
        ch |= ui::sliderRow("Nib angle", &s.nibAngle, 0, 180, d.nibAngle, "%.0f deg");
        ch |= ui::sliderRow("Wobble", &s.wobble, 0, 1, d.wobble);
        ch |= ui::sliderRow("Drip", &s.drip, 0, 2, d.drip);
    }
    if (ui::section("Rhymes")) {
        ch |= ui::sliderRow("Rhyme glow", &s.rhyme, 0, 2, d.rhyme);
        ch |= ui::sliderRow("Color letters", &s.rhymeTint, 0, 1, d.rhymeTint, "%.2f", "How much the rhyme color tints the letters");
        ch |= ui::sliderRow("Flare time", &s.rhymeHold, 0.1f, 3, d.rhymeHold, "%.2f s");
        ui::rowLabel("Colors");
        if (ui::beginCombo("##pal", kPalettes[std::clamp(s.palette, 0, kPaletteCount - 1)])) {
            for (int i = 0; i < kPaletteCount; ++i) {
                const ImVec2 p = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable(kPalettes[i], i == s.palette)) { s.palette = i; ch = true; }
                for (int k = 0; k < 8; ++k) {
                    const float* c = rhymeColor(i, k);
                    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x + (70 + k * 13) * uiScale, p.y + ImGui::GetTextLineHeight() * 0.55f), 4.5f * uiScale, ImGui::GetColorU32(ImVec4(c[0], c[1], c[2], 1)));
                }
            }
            ImGui::EndCombo();
        }
        ui::rowLabel("Match");
        int loose = s.rhymeLoose;
        const char* m[] = {"Tight", "Loose"};
        if (ui::segmented("rm", &loose, m, 2)) { s.rhymeLoose = loose; proj.findRhymes(); ch = true; }
        ch |= ui::toggleRow("Earlier rhymes flash again", &s.rhymeEcho);
    }
    if (ui::section("Moves")) {
        ui::rowLabel("Enter");
        ch |= ui::combo("##in", &s.in, "None\0Pop\0Slam\0Drop\0Rise\0Spin\0Whip\0Flicker\0Random mix\0");
        ch |= ui::sliderRow("Enter time", &s.inTime, 0.03f, 1, d.inTime, "%.2f s");
        ui::rowLabel("Leave");
        ch |= ui::combo("##out", &s.out, "Cut\0Fade\0Explode\0Fall\0Melt\0Unwrite\0");
        ch |= ui::sliderRow("Leave time", &s.outTime, 0.03f, 1.5f, d.outTime, "%.2f s");
        ch |= ui::sliderRow("Bounce", &s.bounce, 0, 2, d.bounce, "%.2f", "Pumps on the beat");
        ch |= ui::sliderRow("Shake", &s.shake, 0, 2, d.shake, "%.2f", "Kicks on every word");
        ch |= ui::sliderRow("Color split", &s.split, 0, 2, d.split);
        ch |= ui::sliderRow("Wave", &s.wave, 0, 1.5f, d.wave);
        ch |= ui::sliderRow("Tilt", &s.tilt, 0, 1.5f, d.tilt, "%.2f", "Each word sits a little crooked");
        ch |= ui::sliderRow("Beat lock", &s.beatLock, 0, 1, d.beatLock, "%.2f", "0 = exactly as sung, 1 = snapped to the beat grid");
        ui::rowLabel("Grid");
        const char* gr[] = {"1/8", "Triplet", "1/16"};
        ch |= ui::segmented("grid", &s.grid, gr, 3);
    }
    if (ui::section("Layout")) {
        ui::rowLabel("Shape");
        ch |= ui::combo("##lay", &s.layout, "Stacked build\0One word\0Full line\0Scattered\0");
        ch |= ui::sliderRow("Size", &s.size, 0.2f, 3, d.size);
        ch |= ui::sliderRow("Width", &s.width, 0.2f, 1, d.width);
        ch |= ui::sliderRow("Left / right", &s.x, -1, 1, d.x);
        ch |= ui::sliderRow("Up / down", &s.y, -1, 1, d.y);
        ch |= ui::sliderRow("Angle", &s.angle, -45, 45, d.angle, "%.0f deg");
        if (s.layout == int(LyLayout::Scatter)) ch |= ui::sliderRow("Chaos", &s.scatter, 0, 1.5f, d.scatter);
        else ch |= ui::sliderRow("Row spacing", &s.spacing, 0.6f, 1.6f, d.spacing);
        ch |= ui::sliderRow("Key words", &s.key, 0, 1.5f, d.key, "%.2f", "How much bigger key words get");
        ch |= ui::toggleRow("Capitals", &s.upper);
    }
    if (ui::section("Color")) {
        ui::rowLabel("Fill");
        ch |= ui::combo("##fill", &s.fill, "Solid\0Gradient\0Fire\0Chrome\0");
        if (s.fill != int(LyFill::Fire)) ch |= ui::colorRow("Letters", s.col);
        if (s.fill == int(LyFill::Gradient)) ch |= ui::colorRow("Bottom", s.col2);
        ch |= ui::sliderRow("Outline", &s.outline, 0, 1.5f, d.outline);
        if (s.outline > 0) ch |= ui::colorRow("Outline color", s.outCol);
        ch |= ui::sliderRow("Glow", &s.glow, 0, 2, d.glow);
        ch |= ui::sliderRow("Glow radius", &s.glowRadius, 0.05f, 1, d.glowRadius);
        if (s.glow > 0) ch |= ui::colorRow("Glow color", s.glowCol);
        ui::rowLabel("Draw");
        int un = s.under;
        const char* o[] = {"On top", "In picture"};
        if (ui::segmented("und", &un, o, 2)) { s.under = un; ch = true; }
        if (s.under) ui::hint("ASCII, dither and effects change the words too.");
    }
    return ch;
}

// ---------------------------------------------------------------------------
void App::askLyrics(int clip) {
    const Clip* c = proj.find(clip);
    const Media* m = c && c->media ? proj.findMedia(c->media) : nullptr;
    if (!m || !m->audio) { notify("Pick a clip with sound first.", 3); return; }
    if (scribe.busy()) { notify("Already writing lyrics. Watch it under Lyrics.", 4); forceTab = TabLyrics; return; }
    lyricClip = clip;
    lyricPopup = true;
}

void App::drawLyricPopup() {
    static std::string words;
    static int lang = 0;
    static const char* langs[][2] = {{"Detect", "auto"}, {"English", "en"}, {"Spanish", "es"}, {"French", "fr"}, {"Portuguese", "pt"}, {"German", "de"}, {"Italian", "it"}};
    if (lyricPopup) { ImGui::OpenPopup("Auto lyrics"); lyricPopup = false; words.assign(20000, 0); }
    ImGui::SetNextWindowSize(ImVec2(470 * uiScale, 0));
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x * 0.5f, ImGui::GetIO().DisplaySize.y * 0.4f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal("Auto lyrics", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings)) return;
    ui::title("Auto lyrics");
    const Clip* c = proj.find(lyricClip);
    const Media* m = c ? proj.findMedia(c->media) : nullptr;
    if (!m) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); return; }
    ImGui::PushTextWrapPos(0);
    ImGui::Text("%s   (%s)", m->name.c_str(), fmtTime(c->dur, false).c_str());
    ImGui::TextDisabled("Listens to this clip, writes the words and times every syllable. Trim the clip first to do only part of a song.");
    ui::rowLabel("Language");
    if (ui::beginCombo("##lang", langs[lang][0])) {
        for (int i = 0; i < int(sizeof langs / sizeof langs[0]); ++i) if (ImGui::Selectable(langs[i][0], i == lang)) lang = i;
        ImGui::EndCombo();
    }
    ImGui::Spacing();
    ImGui::TextUnformatted("Have the lyrics? Paste them (optional)");
    ImGui::InputTextMultiline("##words", &words[0], words.size(), ImVec2(-1, 130 * uiScale));
    ImGui::TextDisabled("With pasted lyrics the spelling is exactly yours and only the timing is heard. One line = one caption.");
    bool old = false;
    for (auto& tr : proj.tracks) for (auto& q : tr.clips) old |= q.caption() && q.owner == lyricClip;
    if (old) ImGui::TextColored(ui::warn(), "Replaces the lyrics this clip already has.");
    const bool ready = Transcriber::modelReady();
    if (!ready) ImGui::TextColored(ui::accent(), "First time only: downloads the lyrics model (%.0f MB). It runs on your PC; your music is never uploaded.", Transcriber::kModelMB);
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    if (accentButton(ready ? "Write lyrics" : "Download and write lyrics", ImVec2(-1, 0))) {
        Transcriber::Job j;
        j.clip = c->id; j.media = m->id; j.path = m->path; j.name = m->name; j.language = langs[lang][1];
        j.from = c->in; j.to = c->in + c->dur * c->speed;
        if (m->dur > 0) j.to = std::min(j.to, m->dur);
        j.lyrics = words.c_str();
        scribe.start(j);
        forceTab = TabLyrics;
        ImGui::CloseCurrentPopup();
    }
    if (ImGui::Button("Cancel", ImVec2(-1, 0)) || (ImGui::IsKeyPressed(ImGuiKey_Escape) && !escUsed)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void App::pollLyrics() {
    if (exp.active || tl.mode != Timeline::None) return;
    if (scribe.state() == Transcriber::State::Failed && !scribeTold) { notify(scribe.error(), 9); scribeTold = true; }
    if (scribe.busy()) scribeTold = false;
    Transcriber::Result r;
    if (!scribe.take(r)) return;
    const Clip* found = proj.find(r.job.clip);
    if (!found || found->media != r.job.media) { notify("The lyrics are done, but that clip is gone.", 6); return; }
    const Clip owner = *found;
    std::set<int> old;
    for (auto& tr : proj.tracks) for (auto& q : tr.clips) if (q.caption() && q.owner == owner.id) old.insert(q.id);
    proj.erase(old);
    proj.dropEmptyTracks();
    for (auto& m : proj.media) if (m.id == owner.media) m.beats = r.beats;
    int n = 0, track = -1;
    std::set<int> made;
    for (auto& c : makeCaptions(r.words, owner, proj.fps)) {
        const int id = proj.addCaption(c, track);
        proj.find(id, &track);
        made.insert(id);
        ++n;
    }
    proj.findRhymes();
    sel.clear();
    dirty = true;
    commit();
    forceTab = TabLyrics;
    notify(std::to_string(r.words.size()) + " words in " + std::to_string(n) + " captions. Click a line to fix it.", 8);
}

// ---------------------------------------------------------------------------
void App::tabLyrics() {
    // ---- progress / start ----
    using St = Transcriber::State;
    const St st = scribe.state();
    if (scribe.busy()) {
        const float p = scribe.progress();
        char b[64];
        if (st == St::Downloading) std::snprintf(b, sizeof b, "Downloading model  %d%%", int(p * 100));
        else if (st == St::Listening) std::snprintf(b, sizeof b, "Finding the beat...");
        else std::snprintf(b, sizeof b, p > 0 ? "Listening  %d%%" : "Listening...", int(p * 100));
        ImGui::ProgressBar(st == St::Listening || (st == St::Writing && p <= 0) ? -float(glfwGetTime()) * 0.4f : p, ImVec2(-1, 0), b);
        ImGui::TextDisabled("You can keep editing.");
        ImGui::SameLine();
        if (ImGui::SmallButton("Stop")) scribe.cancel();
    } else {
        int src = 0;
        for (int id : sel) { const Clip* c = proj.find(id); const Media* m = c && c->media ? proj.findMedia(c->media) : nullptr; if (m && m->audio) src = id; }
        if (!src) for (auto& tr : proj.tracks) if (tr.kind == TrackKind::Audio) for (auto& c : tr.clips) if (!src) src = c.id;
        if (!src) for (auto& tr : proj.tracks) for (auto& c : tr.clips) { const Media* m = c.media ? proj.findMedia(c.media) : nullptr; if (!src && m && m->audio && !c.muted) src = c.id; }
        ImGui::BeginDisabled(!src || exp.active);
        if (accentButton("Auto lyrics...", ImVec2(-1, 0))) askLyrics(src);
        ImGui::EndDisabled();
        ImGui::PushTextWrapPos(0);
        if (st == St::Failed) ImGui::TextColored(ui::warn(), "%s", scribe.error().c_str());
        else ImGui::TextDisabled(src ? "Or right-click any clip with sound." : "Add a song or a video with sound first.");
        ImGui::PopTextWrapPos();
    }
    if (proj.empty()) return;

    // ---- all lines ----
    struct Ln { int id; double t; };
    std::vector<Ln> lines;
    for (auto& tr : proj.tracks) for (auto& c : tr.clips) if (c.caption()) lines.push_back({c.id, c.start});
    std::sort(lines.begin(), lines.end(), [](const Ln& a, const Ln& b) { return a.t < b.t; });
    const double t = playT();
    if (!lines.empty() && ui::section("Words")) {
        static int editing = 0;
        static char buf[512];
        ImGui::BeginChild("##lines", ImVec2(0, std::min(210.0f * uiScale, (float(lines.size()) + 0.5f) * ImGui::GetFrameHeightWithSpacing())), ImGuiChildFlags_None);
        for (auto& l : lines) {
            Clip* c = proj.find(l.id);
            if (!c) continue;
            ImGui::PushID(l.id);
            const bool now = c->covers(t);
            if (now) {
                const ImVec2 p = ImGui::GetCursorScreenPos();
                ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + 2), ImVec2(p.x + 3 * uiScale, p.y + ImGui::GetFrameHeight() - 2), ImGui::GetColorU32(ui::accent()));
                if (player->playing() && lastLine != l.id) { ImGui::SetScrollHereY(0.4f); lastLine = l.id; }
            }
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 7 * uiScale);
            {
                const float bw = 44 * uiScale, bh = ImGui::GetFrameHeight();
                const ImVec2 p = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton("##go", ImVec2(bw, bh))) { sel = {l.id}; sylSel = -1; seek(c->start + 0.02); }
                const bool hov = ImGui::IsItemHovered(), on = sel.count(l.id) > 0;
                ImDrawList* dl = ImGui::GetWindowDrawList();
                if (on || hov) dl->AddRectFilled(p, ImVec2(p.x + bw, p.y + bh), on ? ui::accentU(0.24f) : ui::ink(0.11f), ImGui::GetStyle().FrameRounding);
                const std::string at = fmtTime(c->start, false);
                const ImVec2 ts = ui::gSmallFont->CalcTextSizeA(ui::gSmallFont->FontSize, FLT_MAX, 0, at.c_str());
                dl->AddText(ui::gSmallFont, ui::gSmallFont->FontSize, ImVec2(std::floor(p.x + (bw - ts.x) * 0.5f), std::floor(p.y + (bh - ts.y) * 0.5f)), on ? ui::accentU() : ImGui::GetColorU32(ImGuiCol_TextDisabled), at.c_str());
            }
            ImGui::SameLine();
            if (editing != l.id) std::snprintf(buf, sizeof buf, "%s", proj.captionText(*c).c_str());
            char show[512];
            std::memcpy(show, buf, sizeof show);
            ImGui::SetNextItemWidth(-1);
            const bool enter = ImGui::InputText("##t", editing == l.id ? buf : show, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue);
            if (ImGui::IsItemActivated()) { editing = l.id; std::snprintf(buf, sizeof buf, "%s", proj.captionText(*c).c_str()); sel = {l.id}; sylSel = -1; }
            if (editing == l.id && (enter || ImGui::IsItemDeactivated())) {
                if (!splitWords(buf).empty() && proj.captionText(*c) != buf) { proj.retext(*c, buf); proj.findRhymes(); sylSel = -1; dirty = hadInput = true; }
                editing = 0;
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
    }
    if (ImGui::Button(lines.empty() ? "Type a caption yourself" : "Add a caption at the playhead", ImVec2(-1, 0))) {
        Clip c;
        c.start = proj.snapT(t); c.dur = 2;
        for (auto& tr : proj.tracks) if (tr.kind == TrackKind::Audio || tr.kind == TrackKind::Video) for (auto& q : tr.clips) { const Media* m = q.media ? proj.findMedia(q.media) : nullptr; if (!c.owner && m && m->audio && q.covers(t)) c.owner = q.id; }
        Syl y;
        y.text = "New"; y.dur = 0.5; c.syl.push_back(y);
        y.text = "words"; y.t = 0.5; c.syl.push_back(y);
        sel = {proj.addCaption(c)};
        dirty = hadInput = true;
    }

    if (!lines.empty()) ui::hint("Click a time to jump there, or a line to fix its words. The look is on the right.");
}

void App::tabLyricStyle() {
    int which = 0;
    if (sel.size() == 1) if (const Clip* c = proj.find(*sel.begin())) if (c->caption()) which = c->style;
    which = std::clamp(which, 0, int(proj.styles.size()) - 1);
    LyricStyle& s = proj.styles[size_t(which)];
    ui::hint(which ? "Changing only the picked caption." : "Changing every caption.");
    const std::string dir = joinPath(configDir(), "lyric presets");
    static std::vector<std::string> mine;
    static bool listed = false;
    if (!listed) { mine = listFiles(dir, "smlyric"); listed = true; }
    ui::rowLabel("Preset");
    const float bw = ImGui::GetFrameHeight();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - bw - ImGui::GetStyle().ItemSpacing.x);
    if (ui::beginCombo("##lp", "Choose a look", ImGuiComboFlags_HeightLarge)) {
        for (auto& p : kLyPresets) if (ImGui::Selectable(p.name)) { s = LyricStyle(); p.make(s); proj.findRhymes(); dirty = hadInput = true; }
        if (!mine.empty()) ImGui::Separator();
        std::string gone;
        for (auto& n : mine) {
            ImGui::PushID(n.c_str());
            if (ImGui::Selectable(n.c_str(), false, 0, ImVec2(ImGui::GetContentRegionAvail().x - 30 * uiScale, 0))) {
                std::string x;
                if (readTextFile(joinPath(dir, n + ".smlyric"), x)) { s = LyricStyle(); loadStyle(x, s); proj.findRhymes(); dirty = hadInput = true; }
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("x")) gone = n;
            ImGui::PopID();
        }
        if (!gone.empty()) { removeFile(joinPath(dir, gone + ".smlyric")); listed = false; }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    static char name[64];
    if (iconButton("##savelb", Icon::Save, false, "Save this lyric look", 1)) { name[0] = 0; ImGui::OpenPopup("##savelp"); }
    if (ImGui::BeginPopup("##savelp")) {
        ImGui::TextUnformatted("Name this lyric look");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(200 * uiScale);
        const bool enter = ImGui::InputText("##pn", name, sizeof name, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SameLine();
        if ((accentButton("Save") || enter) && name[0]) {
            std::string n;
            for (const char* q = name; *q; ++q) if (!std::strchr("<>:\"/\\|?*", *q) && uint8_t(*q) >= 32) n += *q;
            while (!n.empty() && (n.back() == '.' || n.back() == ' ')) n.pop_back();
            ensureDir(dir);
            if (!n.empty() && writeTextFile(joinPath(dir, n + ".smlyric"), saveStyle(s))) notify("Lyric look saved: " + n);
            else notify("Could not save that look. Try another name.", 5);
            listed = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (lyricStyleUi(s)) dirty = hadInput = true;
}

// ---------------------------------------------------------------------------
// Right-hand panel for one caption
void App::captionInspector(Clip& c, bool& ch) {
    ImGui::PushFont(ui::gBoldFont); ImGui::TextUnformatted("Caption"); ImGui::PopFont();
    static int editing = 0;
    static char buf[512];
    if (editing != c.id) std::snprintf(buf, sizeof buf, "%s", proj.captionText(c).c_str());
    ImGui::SetNextItemWidth(-1);
    const bool enter = ImGui::InputText("##cap", buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::IsItemActivated()) editing = c.id;
    if (enter || (editing == c.id && ImGui::IsItemDeactivated())) {
        if (!splitWords(buf).empty() && proj.captionText(c) != buf) { proj.retext(c, buf); proj.findRhymes(); sylSel = -1; ch = true; }
        editing = 0;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Enter to apply. Words that stay keep their timing.\nUse | to cut a word into syllables: ev|ery");

    // ---- syllable strip: click to pick, drag to retime ----
    sylSel = std::min(sylSel, int(c.syl.size()) - 1);
    const LyricStyle& st = proj.styles[size_t(c.style)];
    const float w = ImGui::GetContentRegionAvail().x, h = 46 * uiScale;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##strip", ImVec2(w, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiIO& io = ImGui::GetIO();
    const double span = std::max(0.1, c.dur), z = c.start - c.in;
    auto X = [&](double t) { return p.x + float((t - c.start) / span) * w; };
    static int drag = -1;
    static double grab = 0;
    if (ImGui::IsItemActivated()) {
        drag = -1;
        for (int i = 0; i < int(c.syl.size()); ++i) if (io.MousePos.x >= X(z + c.syl[size_t(i)].t) - 3 * uiScale) drag = i;
        if (drag >= 0) { sylSel = drag; grab = (io.MousePos.x - p.x) / w * span - c.syl[size_t(drag)].t; }
    }
    if (ImGui::IsItemActive() && drag >= 0 && drag < int(c.syl.size()) && std::fabs(ImGui::GetMouseDragDelta(0, 0).x) > 3) {
        const size_t i = size_t(drag);
        const double lo = i ? c.syl[i - 1].t + 0.02 : c.in, hi = i + 1 < c.syl.size() ? c.syl[i + 1].t - 0.02 : c.in + c.dur - 0.03;
        const double nt = std::clamp((io.MousePos.x - p.x) / w * span - grab, lo, std::max(lo, hi)), d = nt - c.syl[i].t;
        if (std::fabs(d) > 1e-5) {
            if (i && std::fabs(c.syl[i - 1].t + c.syl[i - 1].dur - c.syl[i].t) < 0.03) c.syl[i - 1].dur = std::max(0.02, c.syl[i - 1].dur + d);
            c.syl[i].t = nt;
            c.syl[i].dur = std::max(0.03, c.syl[i].dur - d);
            ch = true;
        }
    }
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ui::well(0.5f), 6 * uiScale);
    dl->PushClipRect(p, ImVec2(p.x + w, p.y + h), true);
    const double b0 = proj.beatAt(c, c.start);
    for (double b = std::ceil(b0); proj.beatTime(c, b) < c.end() && b < b0 + 200; b += 1) dl->AddLine(ImVec2(X(proj.beatTime(c, b)), p.y), ImVec2(X(proj.beatTime(c, b)), p.y + h), ui::ink(0.15f));
    ImGui::PushFont(ui::gSmallFont);
    for (size_t i = 0; i < c.syl.size(); ++i) {
        const Syl& y = c.syl[i];
        const float a = X(z + y.t), b = std::max(a + 3, X(z + y.t + y.dur) - 1);
        const float* rc = rhymeColor(st.palette, std::max(0, y.rhyme));
        const ImVec4 col = y.rhyme >= 0 ? ImVec4(rc[0] * 0.55f, rc[1] * 0.55f, rc[2] * 0.55f, 1) : ImVec4(0.34f, 0.31f, 0.40f, 1);
        dl->AddRectFilled(ImVec2(a, p.y + (y.word ? 4 : 9) * uiScale), ImVec2(b, p.y + h - 4 * uiScale), ImGui::GetColorU32(col), 3);
        if (int(i) == sylSel) dl->AddRect(ImVec2(a, p.y + (y.word ? 4 : 9) * uiScale), ImVec2(b, p.y + h - 4 * uiScale), IM_COL32(255, 245, 255, 255), 3, 0, 1.6f * uiScale);
        dl->PushClipRect(ImVec2(a, p.y), ImVec2(b, p.y + h), true);
        dl->AddText(ImVec2(a + 3, p.y + h * 0.36f), IM_COL32_WHITE, y.text.c_str());
        dl->PopClipRect();
    }
    ImGui::PopFont();
    const float px = X(playT());
    dl->AddLine(ImVec2(px, p.y), ImVec2(px, p.y + h), ui::ink(0.9f), 1.4f * uiScale);
    dl->PopClipRect();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && !ImGui::IsItemActive()) ImGui::SetTooltip("Click a syllable to change it, drag it to retime it");

    if (tapClip == c.id) {
        ImGui::TextColored(ui::accent(), "Tap T on: %s", tapNext < c.syl.size() ? c.syl[tapNext].text.c_str() : "");
        if (ImGui::Button("Stop tapping", ImVec2(-1, 0))) { tapClip = 0; player->pause(); }
    } else if (ImGui::Button("Tap it in time (T)", ImVec2(-1, 0))) startTapping(c.id);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("Plays from just before this line.\nPress T on every syllable to set its exact time.");

    if (sylSel >= 0) {
        Syl& y = c.syl[size_t(sylSel)];
        ui::section("Syllable");
        char s[64];
        std::snprintf(s, sizeof s, "%s", y.text.c_str());
        ui::rowLabel("Text");
        if (ImGui::InputText("##st", s, sizeof s) && s[0]) { std::string q; for (char k : std::string(s)) if (k != ' ' && k != '|') q += k; if (!q.empty()) { y.text = q; ch = true; } }
        ui::rowLabel("Rhyme", y.fixed);
        const float sz = 15 * uiScale;
        for (int g = -1; g < 8; ++g) {
            ImGui::PushID(g);
            if (g >= 0) ImGui::SameLine(0, 3 * uiScale);
            const ImVec2 q = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("##rc", ImVec2(sz, ImGui::GetFrameHeight()))) { y.rhyme = g; y.fixed = true; ch = true; }
            const ImVec2 ce(q.x + sz / 2, q.y + ImGui::GetFrameHeight() / 2);
            const float* rc = rhymeColor(st.palette, std::max(0, g));
            if (g < 0) dl->AddCircle(ce, sz * 0.36f, ui::ink(0.5f), 0, 1.5f); else dl->AddCircleFilled(ce, sz * 0.40f, ImGui::GetColorU32(ImVec4(rc[0], rc[1], rc[2], 1)));
            if (y.rhyme == g) dl->AddCircle(ce, sz * 0.5f, ui::ink(), 0, 1.6f);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(g < 0 ? "No rhyme" : "Rhyme color");
            ImGui::PopID();
        }
        size_t a = size_t(sylSel), e = a + 1;
        while (a > 0 && !c.syl[a].word) --a;
        while (e < c.syl.size() && !c.syl[e].word) ++e;
        bool key = y.key;
        if (ui::toggleRow("Key word", &key, "Key words are drawn bigger")) { for (size_t i = a; i < e; ++i) c.syl[i].key = key; ch = true; }
        if (y.fixed && ImGui::SmallButton("Find this rhyme automatically")) { y.fixed = false; proj.findRhymes(); ch = true; }
    }

    if (ui::section("Placement")) {
        bool own = c.style != 0;
        if (ui::toggleRow("Own style", &own, "Give this caption its own look")) {
            if (own) { const LyricStyle copy = proj.styles[size_t(c.style)]; proj.styles.push_back(copy); c.style = int(proj.styles.size()) - 1; }
            else c.style = 0;
            ch = true;
        }
        if (ui::quietButton("Edit its look", ImVec2(-1, 0))) forceTab = TabLyricStyle;
        ch |= ui::sliderRow("Size", &c.scale, 0.2f, 3, 1, "%.2f");
        ch |= ui::sliderRow("Left / right", &c.x, -1, 1, 0, "%.2f");
        ch |= ui::sliderRow("Up / down", &c.y, -1, 1, 0, "%.2f");
        ch |= ui::sliderRow("Opacity", &c.opacity, 0, 1, 1, "%.2f");
    }
}

// ---------------------------------------------------------------------------
void App::startTapping(int id) {
    const Clip* c = proj.find(id);
    if (!c) return;
    tapClip = id;
    tapNext = 0;
    seek(std::max(0.0, c->start - 1.5));
    player->play();
}

void App::tapKey() {
    Clip* c = proj.find(tapClip);
    if (!c) { tapClip = 0; return; }
    const double t = playT() - (c->start - c->in);
    auto& y = c->syl;
    if (tapNext >= y.size()) return;
    if (t < c->in - 0.4) return;   // still counting in
    if (tapNext == 0 && t < c->in) { const double d = c->in - t; c->start -= d; c->in -= d; c->dur += d; }
    y[tapNext].t = std::max(t, tapNext ? y[tapNext - 1].t + 0.03 : c->in);
    if (tapNext) y[tapNext - 1].dur = y[tapNext].t - y[tapNext - 1].t;
    for (size_t i = tapNext + 1; i < y.size(); ++i) y[i].t = std::max(y[i].t, y[i - 1].t + 0.05);
    if (++tapNext == y.size()) {
        y.back().dur = std::clamp(y.back().dur, 0.1, 0.8);
        c->dur = std::max(c->dur, y.back().t + 0.3 - c->in);
        tapClip = 0;
        player->pause();
        notify("Timing saved. Undo with Ctrl+Z.", 3);
        hadInput = true;
    }
    dirty = true;
}
