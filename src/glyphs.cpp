#include "glyphs.h"
#include "imgui.h"
#include <algorithm>
#include <cmath>
#include <memory>

extern "C" {
extern const unsigned char g_font_ttf[];
extern const unsigned int g_font_ttf_size;
}

namespace sm {

const std::vector<Charset>& charsets() {
    static const std::vector<Charset> sets = {
        {"Classic", " .:-=+*#%@"},
        {"Detailed", " .'`^\",:;Il!i><~+_-?][}{1)(|\\/tfjrxnuvczXYUJCLQ0OZmwqpdbkhao*#MW&8%B@$"},
        {"Blocks", " ░▒▓█"},
        {"Braille", "⠀⠁⠃⠇⡇⣇⣧⣷⣿"},
        {"Binary", " 01"},
        {"Symbols", " .,-~:;=!*#$@"},
        {"Lines", " .-_/\\|+x#"},
        {"Shapes", " ·▫▪□■○●"},
        {"Letters", " ilIrcsvxzunoeaqdbpkhmwXSMW"},
        {"Custom", ""},
    };
    return sets;
}

static std::vector<uint32_t> decodeUtf8(const std::string& s) {
    std::vector<uint32_t> cps;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        uint32_t cp = 0;
        int n = 0;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c >> 5) == 6) { cp = c & 0x1F; n = 2; }
        else if ((c >> 4) == 14) { cp = c & 0x0F; n = 3; }
        else if ((c >> 3) == 30) { cp = c & 0x07; n = 4; }
        else { ++i; continue; }
        if (i + n > s.size()) break;
        for (int k = 1; k < n; ++k) cp = (cp << 6) | (s[i + k] & 0x3F);
        i += n;
        if (std::find(cps.begin(), cps.end(), cp) == cps.end()) cps.push_back(cp);
    }
    return cps;
}

// One font atlas for the whole app lifetime, rasterized at a size good for upscaling.
struct FontRaster {
    ImFontAtlas atlas;
    ImFont* font = nullptr;
    unsigned char* tex = nullptr;
    int texW = 0, texH = 0;
    FontRaster() {
        static const ImWchar ranges[] = {0x0020, 0x00FF, 0x2500, 0x25FF, 0};
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;
        cfg.OversampleH = 1;   // 1:1 texels so glyphs copy straight into cells
        cfg.OversampleV = 1;
        cfg.PixelSnapH = true;
        font = atlas.AddFontFromMemoryTTF((void*)g_font_ttf, int(g_font_ttf_size), 40.0f, &cfg, ranges);
        atlas.Build();
        atlas.GetTexDataAsAlpha8(&tex, &texW, &texH);
    }
};
static FontRaster& raster() {
    static std::unique_ptr<FontRaster> r(new FontRaster);
    return *r;
}

void buildGlyphSet(const std::string& utf8, bool sortByDensity, GlyphSet& out) {
    FontRaster& R = raster();
    const ImFontGlyph* m = R.font->FindGlyphNoFallback('M');
    const int cw = int(m ? m->AdvanceX + 0.5f : 24.0f);
    const int ch = int(R.font->FontSize + 0.5f);

    struct G { std::vector<uint8_t> px; float cover; };
    std::vector<G> glyphs;
    std::vector<uint32_t> cps = decodeUtf8(utf8);
    if (cps.empty()) cps = decodeUtf8(" .:-=+*#%@");

    for (uint32_t cp : cps) {
        G g;
        g.px.assign(size_t(cw) * ch, 0);
        if (cp >= 0x2800 && cp <= 0x28FF) {
            // Braille isn't in the font: draw the 2x4 dot pattern.
            static const int bitX[8] = {0, 0, 0, 1, 1, 1, 0, 1};
            static const int bitY[8] = {0, 1, 2, 0, 1, 2, 3, 3};
            int bits = cp - 0x2800;
            float rad = cw * 0.16f;
            for (int b = 0; b < 8; ++b) {
                if (!(bits & (1 << b))) continue;
                float cx = cw * (0.3f + 0.4f * bitX[b]), cy = ch * (0.17f + 0.22f * bitY[b]);
                for (int y = 0; y < ch; ++y)
                    for (int x = 0; x < cw; ++x) {
                        float d = std::sqrt((x + 0.5f - cx) * (x + 0.5f - cx) + (y + 0.5f - cy) * (y + 0.5f - cy));
                        float a = std::clamp(rad - d + 0.5f, 0.0f, 1.0f);
                        uint8_t& o = g.px[size_t(y) * cw + x];
                        o = std::max<uint8_t>(o, uint8_t(a * 255));
                    }
            }
        } else if (cp != ' ' && cp != 0x00A0) {
            const ImFontGlyph* fg = R.font->FindGlyphNoFallback(ImWchar(cp));
            if (!fg) continue;   // glyph missing from the font: skip it
            int gx0 = int(fg->X0 + 0.5f), gy0 = int(fg->Y0 + 0.5f);
            int u0 = int(fg->U0 * R.texW + 0.5f), v0 = int(fg->V0 * R.texH + 0.5f);
            int u1 = int(fg->U1 * R.texW + 0.5f), v1 = int(fg->V1 * R.texH + 0.5f);
            for (int y = v0; y < v1; ++y)
                for (int x = u0; x < u1; ++x) {
                    int dx = gx0 + (x - u0), dy = gy0 + (y - v0);
                    if (dx < 0 || dy < 0 || dx >= cw || dy >= ch) continue;
                    g.px[size_t(dy) * cw + dx] = R.tex[size_t(y) * R.texW + x];
                }
        }
        double sum = 0;
        for (uint8_t v : g.px) sum += v;
        g.cover = float(sum / (255.0 * g.px.size()));
        glyphs.push_back(std::move(g));
    }
    if (sortByDensity)
        std::stable_sort(glyphs.begin(), glyphs.end(), [](const G& a, const G& b) { return a.cover < b.cover; });

    out.count = int(glyphs.size());
    out.cellW = cw;
    out.cellH = ch;
    out.pixels.assign(size_t(out.count) * cw * ch, 0);
    for (int i = 0; i < out.count; ++i)
        for (int y = 0; y < ch; ++y)
            std::copy_n(&glyphs[i].px[size_t(y) * cw], cw, &out.pixels[size_t(y) * out.stripW() + i * cw]);
    static int counter = 0;
    out.version = ++counter;   // unique across sets, so switching between cached sets re-uploads
}

}  // namespace sm
