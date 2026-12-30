#include "ui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

extern "C" {
extern const unsigned char g_font_ttf[];
extern const unsigned int g_font_ttf_size;
extern const unsigned char g_ui_text[], g_ui_text_end[], g_ui_bold[], g_ui_bold_end[], g_ui_title[], g_ui_title_end[], g_ui_icons[], g_ui_icons_end[];
}

static ImFont *gIcons = nullptr, *gIconsBig = nullptr;
static float S = 1;
static const ImWchar kIcons[] = {0xed48,0xed4c,0xf691,0xf690,0xed4b,0xed49,0xeb77,0xeb78,0xf265,0xebdb,0xedb4,0xec8a,0xec89,0xeb41,0xeae3,0xf582,0xeade,0xee94,0xea3a,0xea9a,0xecf0,0xeb51,0xf1c3,0xeae2,0xeae1,0xeb72,0xef37,0xfc95,0xebcb,0xef2c,0xeb01,0xeb20,0xec42,0xea54,0xf692,0xf695,0xebea,0xee76,0xeb47,0xea5f,0xea62,0xea61,0xeb55,0xeb0b,0xeaad,0xeb16,0xeb1c,0xeac5,0xebd6,0xeab1,0xea5e,0xea03,0xf6d7,0xeb0a,0xeafa,0xeb62,0xeb13};   // Tabler Icons, in the order of enum Icon

void drawIcon(ImDrawList* dl, Icon icon, ImVec2 c, float r, ImU32 col) {
    const float size = r * 2.9f;
    ImFont* f = size > 19 * S ? gIconsBig : gIcons;
    const ImFontGlyph* g = f->FindGlyph(kIcons[int(icon)]);
    if (!g) return;
    const float k = size / f->FontSize;
    const ImVec2 mid((g->X0 + g->X1) * 0.5f * k, (g->Y0 + g->Y1) * 0.5f * k), h((g->X1 - g->X0) * 0.5f * k, (g->Y1 - g->Y0) * 0.5f * k);
    const ImVec2 em(f->FontSize * 0.5f * k, (f->Ascent - f->Descent) * 0.5f * k);   // keep each icon where its designer put it
    ImVec2 p(c.x - em.x + mid.x - h.x, c.y - em.y + mid.y - h.y);
    if (k == 1) p = ImVec2(std::floor(p.x + 0.5f), std::floor(p.y + 0.5f));
    dl->PushTextureID(f->ContainerAtlas->TexID);
    dl->PrimReserve(6, 4);
    dl->PrimRectUV(p, ImVec2(p.x + h.x * 2, p.y + h.y * 2), ImVec2(g->U0, g->V0), ImVec2(g->U1, g->V1), col);
    dl->PopTextureID();
}

bool iconButton(const char* id, Icon icon, bool on, const char* tip, float width) {
    const float s = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(s * width, s));
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive(), dis = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    const ImVec2 q = ImGui::GetItemRectMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rd = ImGui::GetStyle().FrameRounding;
    if (on || hov || act) dl->AddRectFilled(p, q, on ? ui::accentU(dis ? 0.15f : hov ? 0.34f : 0.24f) : ui::ink(act ? 0.20f : 0.11f), rd);
    drawIcon(dl, icon, ImVec2((p.x + q.x) * 0.5f, (p.y + q.y) * 0.5f), s * 0.23f, dis ? ui::ink(0.28f) : on ? ui::accentU() : ui::ink(hov ? 1.0f : 0.78f));
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tip);
    return pressed;
}

bool accentButton(const char* label, const ImVec2& size) {
    const bool dis = (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;
    ImGui::PushStyleColor(ImGuiCol_Button, ui::accent(dis ? 0.45f : 1));
    const ImVec4 a = ui::accent();
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(a.x + (1 - a.x) * 0.25f, a.y + (1 - a.y) * 0.25f, a.z + (1 - a.z) * 0.25f, 1));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ui::accent(0.8f));
    ImGui::PushStyleColor(ImGuiCol_Text, dis ? ui::ink() : ui::onAccent());
    ImGui::PushFont(ui::gBoldFont);
    const bool r = ImGui::Button(label, size);
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    return r;
}

namespace ui {

ImFont *gTitleFont = nullptr, *gBoldFont = nullptr, *gSmallFont = nullptr, *gMonoFont = nullptr;
static Theme T;
static unsigned gPage = 0, gGlass = 0;
static float gLabelW = 100;

static float lum(const float* c) { return c[0] * 0.3f + c[1] * 0.59f + c[2] * 0.11f; }
const Theme& theme() { return T; }
float scale() { return S; }
bool light() { return lum(T.back) > 0.45f; }
ImVec4 accent(float a) { return ImVec4(T.accent[0], T.accent[1], T.accent[2], a); }
ImU32 accentU(float a) { return ImGui::GetColorU32(accent(a)); }
ImU32 ink(float a) { return ImGui::GetColorU32(ImVec4(T.text[0], T.text[1], T.text[2], a)); }
ImU32 well(float a) { return light() ? ink(a * 0.16f) : ImGui::GetColorU32(ImVec4(T.back[0] * 0.4f, T.back[1] * 0.4f, T.back[2] * 0.4f, a)); }
ImU32 onAccent() { return lum(T.accent) > 0.42f ? IM_COL32(18, 14, 26, 255) : IM_COL32(255, 255, 255, 255); }
ImVec4 warn() { return light() ? ImVec4(0.72f, 0.33f, 0.02f, 1) : ImVec4(1, 0.78f, 0.45f, 1); }
ImVec4 good() { return light() ? ImVec4(0.05f, 0.5f, 0.25f, 1) : ImVec4(0.5f, 1, 0.65f, 1); }
static ImVec4 inkV(float a) { return ImVec4(T.text[0], T.text[1], T.text[2], a); }

void loadFonts(float scale) {
    S = scale;
    ImFontAtlas* at = ImGui::GetIO().Fonts;
    ImFontConfig fc;
    fc.FontDataOwnedByAtlas = false;
    fc.OversampleH = 2;
    auto add = [&](const unsigned char* a, const unsigned char* b, float px, const ImWchar* rg = nullptr) { return at->AddFontFromMemoryTTF((void*)a, int(b - a), std::floor(px * scale), &fc, rg); };
    add(g_ui_text, g_ui_text_end, 15);
    gSmallFont = add(g_ui_text, g_ui_text_end, 13);
    gBoldFont = add(g_ui_bold, g_ui_bold_end, 15);
    gTitleFont = add(g_ui_title, g_ui_title_end, 17);
    gMonoFont = add(g_font_ttf, g_font_ttf + g_font_ttf_size, 13);
    static ImVector<ImWchar> range;
    ImFontGlyphRangesBuilder rb;
    for (ImWchar c : kIcons) rb.AddChar(c);
    rb.BuildRanges(&range);
    gIcons = add(g_ui_icons, g_ui_icons_end, 18, range.Data);
    gIconsBig = add(g_ui_icons, g_ui_icons_end, 22, range.Data);
}

void applyTheme(const Theme& t, float scale) {
    T = t;
    S = scale;
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    const float r = std::min(t.round, 24.0f);
    s.WindowRounding = 0; s.ChildRounding = r * 0.6f; s.FrameRounding = std::min(13.0f, r * 0.6f); s.GrabRounding = 12;
    s.PopupRounding = std::max(4.0f, r * 0.8f); s.TabRounding = s.FrameRounding; s.ScrollbarRounding = 6;
    s.WindowBorderSize = s.FrameBorderSize = s.PopupBorderSize = s.ChildBorderSize = 0;
    s.WindowPadding = ImVec2(14, 12); s.FramePadding = ImVec2(10, 5); s.ItemSpacing = ImVec2(8, 7);
    s.ItemInnerSpacing = ImVec2(7, 4); s.ScrollbarSize = 8; s.GrabMinSize = 14;
    s.SelectableTextAlign = ImVec2(0, 0.5f);
    s.DisabledAlpha = 0.45f;
    s.HoverDelayNormal = 0.5f;
    ImVec4* c = s.Colors;
    const ImVec4 none(0, 0, 0, 0);
    c[ImGuiCol_Text] = inkV(1);
    ImVec4 d;   // quieter text: part way to the glass
    d.x = T.text[0] * 0.66f + T.glass[0] * 0.34f; d.y = T.text[1] * 0.66f + T.glass[1] * 0.34f; d.z = T.text[2] * 0.66f + T.glass[2] * 0.34f; d.w = 1;
    c[ImGuiCol_TextDisabled] = d;
    c[ImGuiCol_WindowBg] = c[ImGuiCol_ChildBg] = c[ImGuiCol_PopupBg] = none;   // glass is drawn by us
    c[ImGuiCol_Border] = c[ImGuiCol_BorderShadow] = none;
    c[ImGuiCol_FrameBg] = inkV(0.09f); c[ImGuiCol_FrameBgHovered] = inkV(0.15f); c[ImGuiCol_FrameBgActive] = inkV(0.19f);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = c[ImGuiCol_TitleBgCollapsed] = none;
    c[ImGuiCol_MenuBarBg] = none;
    c[ImGuiCol_ScrollbarBg] = none;
    c[ImGuiCol_ScrollbarGrab] = inkV(0.14f); c[ImGuiCol_ScrollbarGrabHovered] = inkV(0.26f); c[ImGuiCol_ScrollbarGrabActive] = inkV(0.36f);
    c[ImGuiCol_CheckMark] = accent();
    c[ImGuiCol_SliderGrab] = accent(0.9f); c[ImGuiCol_SliderGrabActive] = accent();
    c[ImGuiCol_Button] = inkV(0.11f); c[ImGuiCol_ButtonHovered] = inkV(0.19f); c[ImGuiCol_ButtonActive] = inkV(0.27f);
    c[ImGuiCol_Header] = inkV(0.12f); c[ImGuiCol_HeaderHovered] = inkV(0.14f); c[ImGuiCol_HeaderActive] = inkV(0.2f);
    c[ImGuiCol_Separator] = c[ImGuiCol_SeparatorHovered] = c[ImGuiCol_SeparatorActive] = inkV(0.12f);
    c[ImGuiCol_PlotHistogram] = accent();
    c[ImGuiCol_TextSelectedBg] = accent(0.35f);
    c[ImGuiCol_DragDropTarget] = accent();
    c[ImGuiCol_NavCursor] = accent();
    c[ImGuiCol_TableRowBg] = none; c[ImGuiCol_TableRowBgAlt] = inkV(0.05f);
    c[ImGuiCol_ModalWindowDimBg] = none;   // drawn in glassPopups, or it would cover the pop-up's own glass
    s.ScaleAllSizes(scale);
    gLabelW = 100.0f * scale;
}

// ---------------------------------------------------------------------------
void setGlass(unsigned p, unsigned g) { gPage = p; gGlass = g; }

void page(ImDrawList* dl) {
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    if (gPage) dl->AddImage((ImTextureID)(intptr_t)gPage, ImVec2(0, 0), d);
    else dl->AddRectFilled(ImVec2(0, 0), d, ImGui::GetColorU32(ImVec4(T.back[0], T.back[1], T.back[2], 1)));
}

// A soft ring around a rounded box, drawn once: nothing is painted under the box itself.
static void ring(ImDrawList* dl, ImVec2 p, ImVec2 q, float round, ImU32 col, float size, float inset) {
    static constexpr int kArc = 7, kPts = kArc * 4, kLv = 6;
    round = std::min(round, std::min(q.x - p.x, q.y - p.y) * 0.5f);
    const float a = float(col >> IM_COL32_A_SHIFT & 255);
    const ImVec2 c[4] = {{q.x - round, p.y + round}, {q.x - round, q.y - round}, {p.x + round, q.y - round}, {p.x + round, p.y + round}};
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimReserve(kPts * (kLv - 1) * 6, kPts * kLv);
    const unsigned base = dl->_VtxCurrentIdx;
    for (int l = 0; l < kLv; ++l) {
        const float t = l ? float(l - 1) / (kLv - 2) : 0, e = l ? size * t : -inset, k = (1 - t) * (1 - t);
        const ImU32 cc = (col & ~IM_COL32_A_MASK) | (ImU32(a * k + 0.5f) << IM_COL32_A_SHIFT);
        for (int i = 0; i < kPts; ++i) {
            const float an = (float(i / kArc) - 1 + float(i % kArc) / (kArc - 1)) * 1.5707963f, r = std::max(0.0f, round + e), over = std::min(0.0f, round + e);
            const ImVec2 n(std::cos(an), std::sin(an));
            const ImVec2& o = c[i / kArc];
            const float sx = i / kArc < 2 ? 1.0f : -1.0f, sy = i / kArc == 1 || i / kArc == 2 ? 1.0f : -1.0f;
            dl->PrimWriteVtx(ImVec2(o.x + n.x * r + sx * over, o.y + n.y * r + sy * over), uv, cc);
        }
    }
    for (int l = 0; l + 1 < kLv; ++l) for (int i = 0; i < kPts; ++i) {
        const unsigned j = unsigned((i + 1) % kPts), u = base + unsigned(l) * kPts, v = u + kPts;
        for (unsigned x : {u + i, u + j, v + j, u + i, v + j, v + i}) dl->PrimWriteIdx(ImDrawIdx(x));
    }
}
void halo(ImDrawList* dl, ImVec2 p, ImVec2 q, float round, ImU32 col, float size) {
    const ImU32 a = ImU32(float(col >> IM_COL32_A_SHIFT & 255) * 0.62f);
    ring(dl, p, q, round, (col & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT), size, 0);
}

void shadow(ImDrawList* dl, ImVec2 p, ImVec2 q, float round, float alpha, float size, float drop) {
    ring(dl, ImVec2(p.x, p.y + drop), ImVec2(q.x, q.y + drop), round, IM_COL32(0, 0, 0, int(alpha * 255)), size, drop * 2);
}
static float gDim = 0.4f;
void dimBehind(float a) { gDim = a; }

void glass(ImDrawList* dl, ImVec2 p, ImVec2 q, float round, float lift) {
    round = std::min(round, std::min(q.x - p.x, q.y - p.y) * 0.5f);
    const float drop = (3 + 4 * lift) * S;
    ring(dl, ImVec2(p.x, p.y + drop), ImVec2(q.x, q.y + drop), round, IM_COL32(0, 0, 0, int((light() ? 26 : 74) + (light() ? 26 : 60) * lift)), (12 + 14 * lift) * S, drop * 2);
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    if (gGlass) dl->AddImageRounded((ImTextureID)(intptr_t)gGlass, p, q, ImVec2(p.x / d.x, p.y / d.y), ImVec2(q.x / d.x, q.y / d.y), IM_COL32_WHITE, round);
    else {
        const float k = light() ? 1.0f : 1.25f;
        dl->AddRectFilled(p, q, ImGui::GetColorU32(ImVec4(std::min(1.0f, T.glass[0] * k), std::min(1.0f, T.glass[1] * k), std::min(1.0f, T.glass[2] * k), 1)), round);
    }
    if (lift > 0) dl->AddRectFilled(p, q, light() ? IM_COL32(255, 255, 255, int(110 * lift)) : ImGui::GetColorU32(ImVec4(T.glass[0] * 1.25f, T.glass[1] * 1.25f, T.glass[2] * 1.25f, 0.4f * lift)), round);
    // no outline: a soft light along the top edge
    const int v0 = dl->VtxBuffer.Size;
    dl->AddRect(ImVec2(p.x + 0.5f, p.y + 0.5f), ImVec2(q.x - 0.5f, q.y - 0.5f), IM_COL32(255, 255, 255, light() ? 230 : 95), round, 0, std::max(1.0f, S * 0.9f));
    const float fade = std::max(round * 1.1f, 10 * S);
    for (int i = v0; i < dl->VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        const float k = std::max(0.13f, 1 - (v.pos.y - p.y) / fade);
        v.col = (v.col & ~IM_COL32_A_MASK) | (ImU32(float(v.col >> IM_COL32_A_SHIFT & 255) * k) << IM_COL32_A_SHIFT);
    }
}

void glassPopups() {
    static ImVector<ImDrawList*> pool;   // each pop-up's glass goes right under it
    int used = 0;
    ImGuiContext& g = *ImGui::GetCurrentContext();
    ImDrawData* dd = ImGui::GetDrawData();
    for (ImGuiWindow* w : g.Windows) {
        if (!w->Active || w->Hidden || !(w->Flags & (ImGuiWindowFlags_Popup | ImGuiWindowFlags_Tooltip)) || (w->Flags & ImGuiWindowFlags_ChildWindow)) continue;
        int at = -1;
        for (int i = 0; i < dd->CmdLists.Size; ++i) if (dd->CmdLists[i] == w->DrawList) at = i;
        if (at < 0) continue;
        if (used == pool.Size) pool.push_back(IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData()));
        ImDrawList* dl = pool[used++];
        dl->_ResetForNewFrame();
        dl->PushTextureID(g.IO.Fonts->TexID);
        dl->PushClipRectFullScreen();
        if (w->Flags & ImGuiWindowFlags_Modal) dl->AddRectFilled(ImVec2(0, 0), g.IO.DisplaySize, ImGui::GetColorU32(ImVec4(T.back[0] * 0.4f, T.back[1] * 0.4f, T.back[2] * 0.4f, gDim * g.DimBgRatio)));
        const ImVec2 p = w->Pos, q(p.x + w->Size.x, p.y + w->Size.y);
        glass(dl, p, q, g.Style.PopupRounding, 1);
        dl->_PopUnusedDrawCmd();
        dd->CmdLists.insert(dd->CmdLists.Data + at, dl);
        dd->CmdListsCount++;
        dd->TotalVtxCount += dl->VtxBuffer.Size;
        dd->TotalIdxCount += dl->IdxBuffer.Size;
    }
    gDim = 0.4f;
}

// ---------------------------------------------------------------------------
static float ease(ImGuiID id, bool on, float speed = 14) {   // 0..1, follows `on` smoothly
    float* v = ImGui::GetStateStorage()->GetFloatRef(id, on ? 1.0f : 0.0f);
    *v += ((on ? 1.0f : 0.0f) - *v) * (1 - std::exp(-ImGui::GetIO().DeltaTime * speed));
    return *v;
}

bool toggle(const char* id, bool* v) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float fh = ImGui::GetFrameHeight(), h = std::floor(18 * S), w = std::floor(32 * S);
    const ImVec2 at = ImGui::GetCursorScreenPos(), p(at.x, at.y + std::floor((fh - h) * 0.5f));
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, fh));
    if (clicked) *v = !*v;
    const float t = ease(ImGui::GetItemID(), *v);
    const bool hov = ImGui::IsItemHovered();
    const ImVec2 q(p.x + w, p.y + h);
    dl->AddRectFilled(p, q, ink(hov ? 0.26f : 0.19f), h * 0.5f);
    if (t > 0.01f) {
        if (T.glow > 0) halo(dl, p, q, h * 0.5f, accentU(T.glow * t * 0.8f), 7 * S);
        dl->AddRectFilled(p, q, accentU(t), h * 0.5f);
    }
    dl->AddCircleFilled(ImVec2(p.x + h * 0.5f + t * (w - h), p.y + h * 0.5f), h * 0.5f - 2.5f * S, light() ? IM_COL32_WHITE : *v ? onAccent() : ink(0.9f));
    return clicked;
}

bool toggleRow(const char* label, bool* v, const char* note) {
    ImGui::PushID(label);
    ImGui::AlignTextToFramePadding();
    const float x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 32 * S;
    ImGui::TextUnformatted(label);
    if (note && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", note);
    ImGui::SameLine(x);
    const bool c = toggle("##t", v);
    if (note && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", note);
    ImGui::PopID();
    return c;
}

void title(const char* text) {
    ImGui::PushFont(gTitleFont);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 1 * S));
}

void hint(const char* text) {
    ImGui::PushFont(gSmallFont);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

bool section(const char* title, bool* tog, bool open) {
    ImGui::PushID(title);
    const ImGuiID key = ImGui::GetID("open");
    ImGuiStorage* st = ImGui::GetStateStorage();
    bool show = st->GetBool(key, open);
    if (ImGui::GetCursorPosY() > ImGui::GetStyle().WindowPadding.y + 4 * S) ImGui::Dummy(ImVec2(0, 5 * S));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetFrameHeight(), tw = tog ? 32 * S : 0;
    if (ImGui::InvisibleButton("##head", ImVec2(std::max(1.0f, w - tw - (tog ? 6 * S : 0)), h))) { show = !show; st->SetBool(key, show); }
    const bool hov = ImGui::IsItemHovered(), on = !tog || *tog;
    const char* end = std::strstr(title, "##");
    dl->AddText(gBoldFont, gBoldFont->FontSize, ImVec2(p.x, p.y + (h - gBoldFont->FontSize) * 0.5f), ink(on ? 1.0f : 0.7f), title, end);
    const float tx = gBoldFont->CalcTextSizeA(gBoldFont->FontSize, FLT_MAX, 0, title, end).x;
    if (hov || !show) drawIcon(dl, show ? Icon::Down : Icon::Right, ImVec2(p.x + tx + 12 * S, p.y + h * 0.5f + 1), 5 * S, ink(hov ? 0.8f : 0.45f));
    if (tog) {
        ImGui::SameLine(0, 6 * S);
        if (toggle("##sw", tog) && *tog && !show) { show = true; st->SetBool(key, true); }
    }
    ImGui::PopID();
    return show && (!tog || *tog);
}

void rowLabel(const char* label, bool active) {
    const float x = ImGui::GetCursorPosX();
    ImGui::AlignTextToFramePadding();
    const char* end = std::strstr(label, "##");   // hide "##id" suffixes
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(active ? ImGuiCol_Text : ImGuiCol_TextDisabled));
    ImGui::TextUnformatted(label, end);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::SetCursorPosX(x + gLabelW);
    ImGui::SetNextItemWidth(-1);
}

static void resetHint(const char* tip) {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && !ImGui::IsItemActive()) {
        ImGui::BeginTooltip();
        if (tip) ImGui::TextUnformatted(tip);
        ImGui::TextDisabled("Right-click to reset, Ctrl+click to type");
        ImGui::EndTooltip();
    }
}

// Paints a thin track and round knob over an ImGui slider that was drawn see-through.
static void paintSlider(float t, float zero, float grab, bool dim, bool lit = true) {
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const bool hov = ImGui::IsItemHovered() || ImGui::IsItemActive();
    const float pad = 2 + grab * 0.5f, x0 = a.x + pad, x1 = b.x - pad, y = std::floor((a.y + b.y) * 0.5f) + 0.5f, h = 2 * S;
    auto X = [&](float k) { return x0 + (x1 - x0) * std::clamp(k, 0.0f, 1.0f); };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(a.x + 2, y - h), ImVec2(b.x - 2, y + h), ink(hov ? 0.22f : 0.15f), h);
    const float kx = X(t), zx = zero <= 0 ? a.x + 2 : X(zero);
    if (std::fabs(kx - zx) > 1) dl->AddRectFilled(ImVec2(std::min(kx, zx), y - h), ImVec2(std::max(kx, zx), y + h), lit ? accentU(dim ? 0.4f : 1) : ink(0.42f), h);
    const float r = (hov ? 7.0f : 6.0f) * S;
    if (hov && T.glow > 0) halo(dl, ImVec2(kx - r, y - r), ImVec2(kx + r, y + r), r, accentU(T.glow), 9 * S);
    dl->AddCircleFilled(ImVec2(kx, y + 1 * S), r + 0.5f, IM_COL32(0, 0, 0, light() ? 40 : 90));
    dl->AddCircleFilled(ImVec2(kx, y), r, light() ? IM_COL32(255, 255, 255, 255) : ink(1));
    if (light()) dl->AddCircle(ImVec2(kx, y), r, ink(0.18f));
}

template <class F> static bool bareSlider(const char* id, F call) {
    const bool typing = ImGui::TempInputIsActive(ImGui::GetID(id));
    const ImVec4 none(0, 0, 0, 0);
    if (!typing) for (int c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_Text}) ImGui::PushStyleColor(c, none);
    const bool ch = call();
    if (!typing) ImGui::PopStyleColor(6);
    return ch;
}
static float ratio(float v, float lo, float hi, bool log) { return log ? std::log(v / lo) / std::log(hi / lo) : (v - lo) / (hi - lo); }
static bool isDim() { return (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0; }

static void valueText(const char* s, float x1, float y, bool changed) {
    const ImVec2 ts = gSmallFont->CalcTextSizeA(gSmallFont->FontSize, FLT_MAX, 0, s);
    ImGui::GetWindowDrawList()->AddText(gSmallFont, gSmallFont->FontSize, ImVec2(std::floor(x1 - ts.x), std::floor(y - ts.y * 0.5f)), ImGui::GetColorU32(changed ? ImGuiCol_Text : ImGuiCol_TextDisabled), s);
}
static constexpr float kValueW = 46;

bool sliderRow(const char* label, float* v, float lo, float hi, float def, const char* fmt, const char* tip, ImGuiSliderFlags flags) {
    ImGui::PushID(label);
    rowLabel(label, *v != def);
    ImGui::SetNextItemWidth(std::max(30 * S, ImGui::GetContentRegionAvail().x - kValueW * S));
    bool ch = bareSlider("##v", [&] { return ImGui::SliderFloat("##v", v, lo, hi, fmt, flags); });
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { *v = def; ch = true; }
    const ImVec2 b = ImGui::GetItemRectMax();
    if (!ImGui::TempInputIsActive(ImGui::GetItemID())) {
        const bool log = (flags & ImGuiSliderFlags_Logarithmic) != 0;
        paintSlider(ratio(*v, lo, hi, log), log ? ratio(1, lo, hi, true) : lo < 0 ? ratio(0, lo, hi, false) : 0, ImGui::GetStyle().GrabMinSize, isDim(), *v != def);
    }
    char txt[48];
    std::snprintf(txt, sizeof txt, fmt, *v);
    valueText(txt, b.x + kValueW * S, (ImGui::GetItemRectMin().y + b.y) * 0.5f, *v != def);
    resetHint(tip);
    ImGui::PopID();
    return ch;
}

bool sliderRowInt(const char* label, int* v, int lo, int hi, int def, const char* fmt, const char* tip) {
    ImGui::PushID(label);
    rowLabel(label, *v != def);
    const float w = std::max(30 * S, ImGui::GetContentRegionAvail().x - kValueW * S);
    ImGui::SetNextItemWidth(w);
    bool ch = bareSlider("##v", [&] { return ImGui::SliderInt("##v", v, lo, hi, fmt); });
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { *v = def; ch = true; }
    const ImVec2 b = ImGui::GetItemRectMax();
    if (!ImGui::TempInputIsActive(ImGui::GetItemID()))
        paintSlider(float(*v - lo) / float(hi - lo), 0, std::max((w - 4) / float(hi - lo + 1), ImGui::GetStyle().GrabMinSize), isDim(), *v != def);
    char txt[48];
    std::snprintf(txt, sizeof txt, fmt, *v);
    valueText(txt, b.x + kValueW * S, (ImGui::GetItemRectMin().y + b.y) * 0.5f, *v != def);
    resetHint(tip);
    ImGui::PopID();
    return ch;
}

bool slider(const char* id, float* v, float lo, float hi, float w, ImGuiSliderFlags flags) {
    ImGui::SetNextItemWidth(w);
    const bool ch = bareSlider(id, [&] { return ImGui::SliderFloat(id, v, lo, hi, "", flags | ImGuiSliderFlags_NoInput); });
    paintSlider(ratio(*v, lo, hi, false), 0, ImGui::GetStyle().GrabMinSize, isDim());
    return ch;
}

bool rangeRow(const char* label, float* lo, float* hi, float vmin, float vmax, float defLo, float defHi, const char* tip) {
    ImGui::PushID(label);
    const bool edited = *lo != defLo || *hi != defHi;
    rowLabel(label, edited);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float full = ImGui::GetContentRegionAvail().x, w = std::max(40 * S, full - 64 * S), h = ImGui::GetFrameHeight();
    ImGui::InvisibleButton("##range", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    bool changed = false;
    const float pad = 9 * S, x0 = p.x + pad, x1 = p.x + w - pad;
    auto toX = [&](float v) { return x0 + (v - vmin) / (vmax - vmin) * (x1 - x0); };
    auto toV = [&](float x) { return vmin + std::clamp((x - x0) / (x1 - x0), 0.0f, 1.0f) * (vmax - vmin); };
    ImGuiStorage* store = ImGui::GetStateStorage();
    const ImGuiID which = ImGui::GetID("which");
    const float mx = ImGui::GetIO().MousePos.x;
    if (ImGui::IsItemActivated()) store->SetInt(which, std::fabs(mx - toX(*lo)) <= std::fabs(mx - toX(*hi)) ? 0 : 1);
    const float gap = (vmax - vmin) * 0.02f;
    if (active) {
        const float v = toV(mx);
        if (store->GetInt(which) == 0) { const float nv = std::min(v, *hi - gap); changed = nv != *lo; *lo = nv; }
        else { const float nv = std::max(v, *lo + gap); changed = nv != *hi; *hi = nv; }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) { *lo = defLo; *hi = defHi; changed = true; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y = std::floor(p.y + h * 0.5f) + 0.5f, th = 2 * S, a = toX(*lo), b = toX(*hi), r = (hovered || active ? 7.0f : 6.0f) * S;
    dl->AddRectFilled(ImVec2(p.x + 2, y - th), ImVec2(p.x + w - 2, y + th), ink(hovered ? 0.22f : 0.15f), th);
    dl->AddRectFilled(ImVec2(a, y - th), ImVec2(b, y + th), edited ? accentU() : ink(0.42f), th);
    for (float gx : {a, b}) {
        dl->AddCircleFilled(ImVec2(gx, y + 1 * S), r + 0.5f, IM_COL32(0, 0, 0, light() ? 40 : 90));
        dl->AddCircleFilled(ImVec2(gx, y), r, light() ? IM_COL32(255, 255, 255, 255) : ink(1));
        if (light()) dl->AddCircle(ImVec2(gx, y), r, ink(0.18f));
    }
    char txt[48];
    std::snprintf(txt, sizeof txt, "%.2f-%.2f", *lo, *hi);
    valueText(txt, p.x + full, p.y + h * 0.5f, edited);
    if (!active) resetHint(tip);
    ImGui::PopID();
    return changed;
}

static void toHex(const float c[3], char* out) {
    auto b = [](float v) { int i = int(v * 255.0f + 0.5f); return i < 0 ? 0 : (i > 255 ? 255 : i); };
    std::snprintf(out, 8, "#%02X%02X%02X", b(c[0]), b(c[1]), b(c[2]));
}
static bool fromHex(const char* s, float c[3]);
// Hex text field that keeps the user's partial typing while focused.
static bool hexField(const char* id, float col[3]) {
    static ImGuiID activeId = 0;
    static char abuf[16];
    ImGuiID hid = ImGui::GetID(id);
    char tmp[16];
    char* b = tmp;
    if (activeId == hid) b = abuf;
    else toHex(col, tmp);
    bool changed = false;
    if (ImGui::InputText(id, b, 16, ImGuiInputTextFlags_CharsUppercase | ImGuiInputTextFlags_AutoSelectAll))
        if (fromHex(b, col)) changed = true;
    if (ImGui::IsItemActive() && activeId != hid) { activeId = hid; std::memcpy(abuf, b, 16); }
    else if (!ImGui::IsItemActive() && activeId == hid) activeId = 0;
    return changed;
}
static bool fromHex(const char* s, float c[3]) {
    while (*s == ' ' || *s == '#') ++s;
    unsigned v = 0;
    int n = 0;
    for (; s[n] && n < 7; ++n) {
        char ch = s[n];
        int d = (ch >= '0' && ch <= '9') ? ch - '0' : (ch >= 'a' && ch <= 'f') ? ch - 'a' + 10 : (ch >= 'A' && ch <= 'F') ? ch - 'A' + 10 : -1;
        if (d < 0) break;
        v = v * 16 + d;
    }
    if (n == 3) {
        c[0] = ((v >> 8) & 15) / 15.0f; c[1] = ((v >> 4) & 15) / 15.0f; c[2] = (v & 15) / 15.0f;
        return true;
    }
    if (n != 6) return false;
    c[0] = ((v >> 16) & 255) / 255.0f; c[1] = ((v >> 8) & 255) / 255.0f; c[2] = (v & 255) / 255.0f;
    return true;
}

bool colorRow(const char* label, float col[3]) {
    bool changed = false;
    ImGui::PushID(label);
    rowLabel(label);
    const float h = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##sw", ImVec2(h, h))) ImGui::OpenPopup("picker");
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(p.x + h * 0.5f, p.y + h * 0.5f);
    const float r = h * (hov ? 0.44f : 0.40f);
    dl->AddCircleFilled(c, r, ImGui::GetColorU32(ImVec4(col[0], col[1], col[2], 1)), 32);
    dl->AddCircle(c, r, ink(hov ? 0.6f : 0.28f), 32, 1.2f * S);
    if (hov) ImGui::SetTooltip("Pick a color");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if (hexField("##hex", col)) changed = true;
    if (ImGui::BeginPopup("picker")) {
        static int wheel = 0;
        const char* shapes[] = {"Wheel", "Square"};
        ImGui::BeginGroup();
        ImGui::PushItemWidth(h * 8.5f);
        const ImGuiColorEditFlags f = ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoInputs |
                                      (wheel == 0 ? ImGuiColorEditFlags_PickerHueWheel : ImGuiColorEditFlags_PickerHueBar);
        if (ImGui::ColorPicker3("##pick", col, f)) changed = true;
        ImGui::PopItemWidth();
        ImGui::EndGroup();
        const float w = ImGui::GetItemRectSize().x;
        ImGui::BeginChild("##b", ImVec2(w, h), 0, ImGuiWindowFlags_NoScrollbar);
        ImGui::SetNextItemWidth(w * 0.42f);
        if (hexField("##hex2", col)) changed = true;
        ImGui::SameLine();
        segmented("shape", &wheel, shapes, 2);
        ImGui::EndChild();
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return changed;
}

bool segmented(const char* id, int* v, const char* const* items, int count) {
    bool changed = false;
    ImGui::PushID(id);
    const float w = ImGui::GetContentRegionAvail().x, h = ImGui::GetFrameHeight(), bw = w / count, rd = ImGui::GetStyle().FrameRounding, in = 2 * S;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), ink(0.08f), rd);
    float* at = ImGui::GetStateStorage()->GetFloatRef(ImGui::GetID("at"), float(*v));
    *at += (float(*v) - *at) * (1 - std::exp(-ImGui::GetIO().DeltaTime * 18));
    const float sx = p.x + *at * bw;
    if (*v >= 0 && *v < count) dl->AddRectFilled(ImVec2(sx + in, p.y + in), ImVec2(sx + bw - in, p.y + h - in), light() ? IM_COL32(255, 255, 255, 235) : ink(0.20f), std::max(2.0f, rd - in));
    ImFont* f = bw < 62 * S ? gSmallFont : ImGui::GetFont();
    for (int i = 0; i < count; ++i) {
        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(ImVec2(p.x + i * bw, p.y));
        if (ImGui::InvisibleButton("##s", ImVec2(bw, h)) && *v != i) { *v = i; changed = true; }
        const ImVec2 ts = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0, items[i]);
        dl->AddText(f, f->FontSize, ImVec2(std::floor(p.x + i * bw + (bw - ts.x) * 0.5f), std::floor(p.y + (h - ts.y) * 0.5f)), *v == i || ImGui::IsItemHovered() ? ink(1) : ImGui::GetColorU32(ImGuiCol_TextDisabled), items[i]);
        ImGui::PopID();
    }
    ImGui::PopID();
    return changed;
}

bool beginCombo(const char* id, const char* preview, ImGuiComboFlags flags) {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::CalcItemWidth(), h = ImGui::GetFrameHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool open = ImGui::BeginCombo(id, "", flags | ImGuiComboFlags_NoArrowButton);
    const ImGuiStyle& st = ImGui::GetStyle();
    const char* end = std::strstr(preview, "##");
    const ImVec2 tp(p.x + st.FramePadding.x, p.y + st.FramePadding.y), tq(p.x + w - h * 0.95f, p.y + h);
    ImGui::RenderTextEllipsis(dl, tp, tq, tq.x, tq.x, preview, end ? end : preview + std::strlen(preview), nullptr);
    drawIcon(dl, Icon::Down, ImVec2(p.x + w - h * 0.5f, p.y + h * 0.5f), 5 * S, ink(0.6f));
    return open;
}
bool combo(const char* id, int* v, const char* items) {
    const char* cur = "";
    int k = 0;
    for (const char* s = items; *s; s += std::strlen(s) + 1, ++k) if (k == *v) cur = s;
    bool ch = false;
    if (beginCombo(id, cur)) {
        k = 0;
        for (const char* s = items; *s; s += std::strlen(s) + 1, ++k) if (ImGui::Selectable(s, k == *v) && k != *v) { *v = k; ch = true; }
        ImGui::EndCombo();
    }
    return ch;
}

bool quietButton(const char* label, const ImVec2& size) {
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    const bool r = ImGui::Button(label, size);
    ImGui::PopStyleColor(2);
    return r;
}

}  // namespace ui
