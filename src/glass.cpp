#include "glass.h"
#include <glad/gl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

static const char* kVs = R"(#version 330 core
out vec2 uv;
void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0, 1); }
)";
// Shrinks the art to a few pixels, cropped to fill the window. Turned over so v=0 is the top row.
static const char* kGrab = R"(#version 330 core
in vec2 uv; out vec4 o; uniform sampler2D src; uniform vec2 d;
void main() {
    vec2 c = (vec2(uv.x, 1.0 - uv.y) - 0.5) * d + 0.5, px = d / vec2(160, 90);
    vec3 s = vec3(0);
    for (int y = 0; y < 5; ++y) for (int x = 0; x < 5; ++x) s += texture(src, c + (vec2(x, y) - 2.0) * 0.2 * px).rgb;
    s /= 25.0;
    o = vec4(s * s, 1);
}
)";
static const char* kBlur = R"(#version 330 core
in vec2 uv; out vec4 o; uniform sampler2D src; uniform vec2 d;
void main() {
    vec3 s = vec3(0); float n = 0.0;
    for (int i = -10; i <= 10; ++i) { float w = exp(-float(i * i) / 32.0); s += texture(src, uv + d * float(i)).rgb * w; n += w; }
    o = vec4(s / n, 1);
}
)";
static const char* kMix = R"(#version 330 core
in vec2 uv; out vec4 o; uniform sampler2D src;
uniform vec3 back, tint, ink, c1, c2; uniform vec4 k;   // k: art amount, light, see-through, is this the glass?
uniform float time, aspect;
float blob(vec2 p, vec2 at, float r) { vec2 q = (p - at) * vec2(aspect, 1); return exp(-dot(q, q) / (r * r)); }
float hash(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
void main() {
    vec3 art = sqrt(max(texture(src, uv).rgb, 0.0)) * 1.55;
    float l = dot(art, vec3(0.3, 0.59, 0.11));
    art = max(mix(vec3(l), art, 1.45), 0.0);
    l = dot(art, vec3(0.3, 0.59, 0.11));
    art *= k.y / (1.0 + 1.7 * l);                    // bright art never washes the text out
    vec2 w = vec2(sin(time * 0.05), cos(time * 0.037)) * 0.08;
    float g = mix(1.0, 0.42, k.x) * k.y;
    vec3 glow = c1 * blob(uv, vec2(0.12, 0.1) + w, 0.75) * 0.30 + c2 * blob(uv, vec2(0.92, 0.95) - w, 0.95) * 0.42 + mix(c1, c2, 0.5) * blob(uv, vec2(0.85, 0.0) + w.yx, 0.6) * 0.18;
    vec3 c;
    if (dot(back, vec3(0.3, 0.59, 0.11)) > 0.45) {   // light theme: color the paper instead of lighting the dark
        float m = max(max(art.r, art.g), max(art.b, 1e-3)), gm = max(max(glow.r, glow.g), max(glow.b, 1e-3));
        c = back * mix(vec3(1), art / m, min(1.0, m * 1.6) * 0.42 * k.x) * mix(vec3(1), glow / gm, min(1.0, gm) * 0.55);
    } else {
        vec3 add = glow * g * (k.w > 0.5 ? 1.0 : 0.62) + art * k.x * (k.w > 0.5 ? 1.12 : 0.6);
        c = 1.0 - (1.0 - back) * (1.0 - clamp(add, 0.0, 0.9));
    }
    if (k.w > 0.5) c = mix(mix(tint, c, mix(0.12, 0.82, k.z)), dot(back, vec3(1)) > 1.35 ? vec3(1) : ink, dot(back, vec3(1)) > 1.35 ? 0.16 : 0.022);
    float n = hash(gl_FragCoord.xy) - 0.5;
    c += n * (k.w > 0.5 ? 0.014 : 0.008);            // frost grain, also hides banding
    o = vec4(c, 1);
}
)";

static unsigned build(const char* fs) {
    auto sh = [](unsigned type, const char* s) {
        unsigned x = glCreateShader(type);
        glShaderSource(x, 1, &s, nullptr);
        glCompileShader(x);
        int ok = 0;
        glGetShaderiv(x, GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[1024]; glGetShaderInfoLog(x, sizeof log, nullptr, log); std::fprintf(stderr, "glass: %s\n", log); }
        return x;
    };
    const unsigned v = sh(GL_VERTEX_SHADER, kVs), f = sh(GL_FRAGMENT_SHADER, fs), p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    int ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { glDeleteProgram(p); return 0; }
    return p;
}

Backdrop::~Backdrop() {}   // the GL context is already gone by then

bool Backdrop::make(Target& t, int w, int h, bool hdr) {
    if (t.tex && t.w == w && t.h == h) return true;
    if (!t.tex) { glGenTextures(1, &t.tex); glGenFramebuffers(1, &t.fbo); }
    t.w = w; t.h = h;
    glBindTexture(GL_TEXTURE_2D, t.tex);
    if (hdr) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    else glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
    const bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return ok;
}

bool Backdrop::init() {
    grab_ = build(kGrab); blur_ = build(kBlur); mix_ = build(kMix);
    glGenVertexArrays(1, &vao_);
    ok_ = grab_ && blur_ && mix_;
    for (Target* t : {&shot_, &slow_, &a_, &b_, &wide_}) ok_ = ok_ && make(*t, 160, 90, true);
    return ok_;
}

void Backdrop::pass(unsigned prog, unsigned src, const Target& dst, float dx, float dy) {
    glBindFramebuffer(GL_FRAMEBUFFER, dst.fbo);
    glViewport(0, 0, dst.w, dst.h);
    glUseProgram(prog);
    glBindTexture(GL_TEXTURE_2D, src);
    glUniform1i(glGetUniformLocation(prog, "src"), 0);
    glUniform2f(glGetUniformLocation(prog, "d"), dx, dy);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

void Backdrop::render(unsigned art, float artAspect, bool hasArt, int w, int h, const ui::Theme& t, double time, float dt) {
    if (!ok_ || w < 8 || h < 8) return;
    // soft shapes only: half size, 30 times a second, looks the same and leaves the graphics card to the art
    wait_ += dt;
    if (!first_ && wait_ < 1.0f / 31) return;
    dt = std::min(wait_, 0.5f);
    wait_ = 0;
    w = (w + 1) / 2; h = (h + 1) / 2;
    if (!make(page_, w, h, false) || !make(glass_, w, h, false)) return;
    glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST);
    glBindVertexArray(vao_);
    glActiveTexture(GL_TEXTURE0);
    const float win = float(w) / h, r = win / std::max(0.05f, artAspect);
    pass(grab_, art, shot_, r > 1 ? 1.0f : r, r > 1 ? 1.0f / r : 1.0f);
    // the glass follows the art gently, so flashes and glitches in the art don't flicker the whole window
    if (!first_) { glEnable(GL_BLEND); glBlendColor(0, 0, 0, 1.0f - std::exp(-dt / 0.28f)); glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA); }
    pass(blur_, shot_.tex, slow_, 0, 0);
    glDisable(GL_BLEND);
    first_ = false;
    art_ += ((hasArt ? 1.0f : 0.0f) - art_) * (1.0f - std::exp(-dt / 0.35f));
    const float s1 = 0.35f + t.blur * 0.9f, s2 = 0.3f + t.blur * 2.4f;
    pass(blur_, slow_.tex, a_, s1 / 160, 0);
    pass(blur_, a_.tex, b_, 0, s1 / 90);
    pass(blur_, b_.tex, a_, s2 / 160, 0);
    pass(blur_, a_.tex, wide_, 0, s2 / 90);
    glUseProgram(mix_);
    auto col = [&](const char* n, const float* c) { glUniform3f(glGetUniformLocation(mix_, n), c[0], c[1], c[2]); };
    col("back", t.back); col("tint", t.glass); col("ink", t.text); col("c1", t.accent); col("c2", t.second);
    glUniform1f(glGetUniformLocation(mix_, "time"), float(std::fmod(time, 3600.0)));
    glUniform1f(glGetUniformLocation(mix_, "aspect"), win);
    for (int g = 0; g < 2; ++g) {
        glUniform4f(glGetUniformLocation(mix_, "k"), art_, t.light, t.clear, float(g));
        pass(mix_, g ? wide_.tex : b_.tex, g ? glass_ : page_, 0, 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glBindVertexArray(0);
}
