// Headless check of the CPU renderer: gradient -> several looks -> PPMs.
#include "glyphs.h"
#include "renderer_cpu.h"
#include <cstdio>
using namespace sm;
static void save(const char* name, const CpuRenderer& r) {
    FILE* f = fopen(name, "wb");
    fprintf(f, "P6\n%d %d\n255\n", r.width(), r.height());
    for (int y = r.height() - 1; y >= 0; --y)
        for (int x = 0; x < r.width(); ++x) fwrite(&r.output()[(size_t(y) * r.width() + x) * 4], 1, 3, f);
    fclose(f);
}
int main() {
    Frame src; src.w = 320; src.h = 180; src.rgba.resize(320 * 180 * 4);
    for (int y = 0; y < 180; ++y) for (int x = 0; x < 320; ++x) {
        uint8_t* p = &src.rgba[(y * 320 + x) * 4];
        p[0] = uint8_t(x * 255 / 319); p[1] = uint8_t(y * 255 / 179); p[2] = 128; p[3] = 255;
    }
    GlyphSet g; buildGlyphSet(charsets()[0].chars, true, g);
    printf("glyphs %d cell %dx%d\n", g.count, g.cellW, g.cellH);
    CpuRenderer r; r.resize(640, 360); r.setSource(src);
    Params p;
    r.render(p, g); save("t_ascii.ppm", r);
    p.asciiOn = false; p.ditherOn = true; p.ditherType = int(DitherType::Halftone); p.ditherScale = 1;
    r.render(p, g); save("t_dither.ppm", r);
    p.asciiOn = true; p.ditherColor = 1; p.glow = 1; p.glitch = 0.5f; p.time = 3.3f;
    buildGlyphSet(charsets()[2].chars, true, g);
    r.render(p, g); save("t_both.ppm", r);
    puts("ok");
}
