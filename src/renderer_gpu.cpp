#include "renderer_gpu.h"
#include <glad/gl.h>
#include <cmath>

namespace sm {

static const char* kVert = R"(#version 330 core
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);   // fullscreen triangle
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

// Shared GLSL helpers (must match common.h / dither.h).
static const char* kCommon = R"(#version 330 core
out vec4 fragColor;
float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
float hash3(uint x, uint y, uint z) {
    uint h = x * 374761393u + y * 668265263u + z * 2147483647u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    h ^= h >> 16u;
    return float(h & 0xFFFFFFu) / 16777216.0;
}
float pulseEnv(float t, float bpm, int shape) {
    float ph = fract(t * bpm / 60.0);
    if (shape == 0) return 0.5 - 0.5 * cos(6.2831853 * ph);
    if (shape == 1) return exp(-ph * 3.0) * abs(cos(ph * 3.14159265 * 2.5));
    return exp(-ph * 6.0);
}
vec3 hueRotate(vec3 c, float deg) {
    float Y = dot(c, vec3(0.299, 0.587, 0.114));
    float I = dot(c, vec3(0.596, -0.274, -0.322));
    float Q = dot(c, vec3(0.211, -0.523, 0.312));
    float a = radians(deg), cs = cos(a), sn = sin(a);
    float I2 = I * cs - Q * sn, Q2 = I * sn + Q * cs;
    return clamp(vec3(Y + 0.956 * I2 + 0.621 * Q2, Y - 0.272 * I2 - 0.647 * Q2, Y - 1.106 * I2 + 1.703 * Q2), 0.0, 1.0);
}
)";

static const char* kFragCopy = R"(
uniform sampler2D uSrc;
uniform vec4 uRect;
void main() { vec4 c = texture(uSrc, (gl_FragCoord.xy - uRect.xy) / uRect.zw); fragColor = vec4(c.rgb * c.a, c.a); }
)";

static const char* kFragA = R"(
uniform int uPre;
uniform sampler2D uSrc;
uniform vec2 uSize;
uniform float uTime, uBright, uContrast, uGamma, uSat, uLumLo, uLumHi, uThresh, uNoise, uGlitch, uPulse, uBpm;
uniform int uPulseShape;
void main() {
    vec2 uv = gl_FragCoord.xy / uSize;            // v = 0 is the top row (source orientation)
    uint tick = uint(max(uTime, 0.0) * 12.0);
    if (uGlitch > 0.0) {
        uint band = uint(uv.y * 24.0);
        if (hash3(band, tick, 1u) < uGlitch * 0.6) uv.x += (hash3(band, tick, 2u) - 0.5) * 0.25 * uGlitch;
    }
    float split = uGlitch * 0.012;
    vec3 c;
    if (split > 0.0) {
        c = vec3(texture(uSrc, uv + vec2(split, 0)).r, texture(uSrc, uv).g, texture(uSrc, uv - vec2(split, 0)).b);
    } else c = texture(uSrc, uv).rgb;

    float pe = uPulse * pulseEnv(uTime, uBpm, uPulseShape);
    c = (c + uBright + pe * 0.25 - 0.5) * uContrast + 0.5;
    float l = luma(c);
    c = l + (c - l) * uSat;
    c = pow(clamp(c, 0.0, 1.0), vec3(1.0 / max(0.05, uGamma)));
    c = clamp((c - uLumLo) / max(0.01, uLumHi - uLumLo), 0.0, 1.0);
    if (uNoise > 0.0) {
        uvec2 ip = uvec2(gl_FragCoord.xy);
        c = clamp(c + (hash3(ip.x, ip.y, tick) - 0.5) * uNoise * 0.5, 0.0, 1.0);
    }
    if (uThresh > 0.0 && luma(c) < uThresh) c = vec3(0.0);
    float al = texture(uSrc, uv).a;               // 0 where the timeline has no picture
    fragColor = vec4(uPre == 1 ? c : c * al, al);
}
)";

static const char* kFragB = R"(
uniform sampler2D uA;
uniform vec2 uSize;
uniform float uBlur, uSharpen;
void main() {
    vec2 uv = gl_FragCoord.xy / uSize;
    vec2 tx = 1.0 / uSize;
    vec4 c = texture(uA, uv);
    if (uBlur > 0.0) {
        float lod = uBlur * 5.0;
        vec2 o = tx * exp2(lod) * 0.75;
        c = (textureLod(uA, uv, lod) * 2.0 + textureLod(uA, uv + vec2(o.x, o.y), lod) +
             textureLod(uA, uv + vec2(-o.x, o.y), lod) + textureLod(uA, uv + vec2(o.x, -o.y), lod) +
             textureLod(uA, uv + vec2(-o.x, -o.y), lod)) / 6.0;
    }
    if (uSharpen > 0.0) {
        vec3 s = textureLod(uA, uv, 1.2).rgb;
        c.rgb = clamp(c.rgb + uSharpen * (c.rgb - s), 0.0, 1.0);
    }
    fragColor = c;
}
)";

static const char* kFragC = R"(
uniform sampler2D uB;
uniform sampler2D uGlyphs;
uniform vec2 uOut, uSrcSize, uBSize;
uniform int uFill, uAscii, uDither, uInvert;
uniform int uCellH, uCellW, uGlyphCount, uGlyphCellW;
uniform float uAsciiBlack;
uniform int uAsciiColor, uDitherColor, uDitherType, uDitherScale, uLevels;
uniform vec3 uAsciiInk, uDitherInk, uBg;

float bayerN(ivec2 p, int bits) {
    int v = 0;
    for (int i = 0; i < bits; ++i) {
        int xb = (p.x >> i) & 1, yb = (p.y >> i) & 1;
        v |= (((xb ^ yb) << 1) | yb) << (2 * (bits - 1 - i));
    }
    return (float(v) + 0.5) / float(1 << (2 * bits));
}
float ditherThreshold(int type, ivec2 p) {
    if (type == 0) return bayerN(p, 1);
    if (type == 1) return bayerN(p, 2);
    if (type == 2) return bayerN(p, 3);
    if (type == 3) {
        float P = 6.0;
        float rx = float(p.x + p.y) * 0.70710678 / P, ry = float(p.x - p.y) * 0.70710678 / P;
        vec2 l = fract(vec2(rx, ry)) - 0.5;
        return min(3.14159265 * dot(l, l), 0.999);
    }
    if (type == 4) return abs(fract((float(p.y) + 0.5) / 4.0) - 0.5) * 2.0 * 0.98 + 0.01;
    if (type == 5) {
        float P = 6.0;
        float t1 = abs(fract((float(p.x + p.y) + 0.5) / P) - 0.5) * 2.0;
        float t2 = abs(fract((float(p.x - p.y) + 0.5) / P) - 0.5) * 2.0;
        return min(t1, t2) * 0.98 + 0.01;
    }
    return hash3(uint(p.x), uint(p.y), 4242u) * 0.98 + 0.01;
}

void main() {
    vec2 sc = uOut / uSrcSize;
    float s = (uFill == 1) ? max(sc.x, sc.y) : min(sc.x, sc.y);
    vec2 rsize = uSrcSize * s;
    vec2 rpos = (uOut - rsize) * 0.5;
    vec2 pf = floor(gl_FragCoord.xy);
    if (pf.x < rpos.x || pf.y < rpos.y || pf.x >= rpos.x + rsize.x || pf.y >= rpos.y + rsize.y) {
        fragColor = vec4(uBg, 0.0); return;   // alpha = subject mask (none outside the picture)
    }
    vec2 origin = floor(rpos);
    ivec2 q = ivec2(pf - origin);
    float srcPerOut = uBSize.x / rsize.x;
    // output px (bottom-left) -> B uv (top-left)
    #define TO_UV(P) vec2(((P).x - rpos.x) / rsize.x, 1.0 - ((P).y - rpos.y) / rsize.y)

    if (uAscii == 0 && uDither == 0) {
        vec4 c0 = textureLod(uB, TO_UV(pf + 0.5), max(0.0, log2(srcPerOut)));
        fragColor = vec4(c0.rgb + uBg * (1.0 - c0.a), luma(c0.rgb));
        return;
    }
    vec3 outc = uBg;
    float mask = 0.0;
    if (uDither == 1) {
        int ds = max(1, uDitherScale);
        ivec2 d = q / ds;
        vec2 ctr = origin + (vec2(d) + 0.5) * float(ds);
        vec4 t = textureLod(uB, TO_UV(ctr), max(0.0, log2(float(ds) * srcPerOut)));
        vec3 c = t.rgb;
        float l = luma(c);
        if (uInvert == 1) l = max(0.0, t.a - l);
        float L = float(max(2, uLevels));
        float v = l * (L - 1.0), f = floor(v);
        float a = min(L - 1.0, f + (v - f > ditherThreshold(uDitherType, d) ? 1.0 : 0.0)) / (L - 1.0);
        vec3 ink = (uDitherColor == 1) ? c : uDitherInk;
        outc = mix(uBg, ink, a);
        mask = max(mask, l);
    }
    if (uAscii == 1 && uGlyphCount > 0) {
        ivec2 cs = ivec2(uCellW, uCellH);
        ivec2 cell = q / cs;
        ivec2 local = q - cell * cs;
        vec2 ctr = origin + (vec2(cell) + 0.5) * vec2(cs);
        vec4 t = textureLod(uB, TO_UV(ctr), max(0.0, log2(float(max(uCellW, uCellH)) * srcPerOut)));
        vec3 c = t.rgb;
        float l = luma(c);
        if (uInvert == 1) l = max(0.0, t.a - l);
        float lr = (l - uAsciiBlack) / max(0.001, 1.0 - uAsciiBlack);   // black stays empty
        float cov = 0.0;
        if (lr > 0.0) {
            int gi = min(uGlyphCount - 1, int(lr * float(uGlyphCount)));
            float gw = float(uGlyphCellW);
            float gx = clamp((float(local.x) + 0.5) / float(uCellW) * gw, 0.5, gw - 0.5);
            float gy = 1.0 - (float(local.y) + 0.5) / float(uCellH);
            cov = texture(uGlyphs, vec2((float(gi) * gw + gx) / (gw * float(uGlyphCount)), gy)).r;
        }
        vec3 ink = (uAsciiColor == 1) ? c : uAsciiInk;
        outc = mix(outc, ink, cov);
        mask = max(mask, l);
    }
    fragColor = vec4(outc, mask);
}
)";

// Post: neon glow + sparkles on the finished art.
static const char* kFragD = R"(
uniform sampler2D uC;                  // rgb = art, a = subject mask (source brightness)
uniform vec2 uSize;
uniform float uTime, uGlow, uGlowRadius, uSparkle, uSparkleSize, uPulse, uBpm, uHue;
uniform int uPulseShape;
void main() {
    vec2 uv = gl_FragCoord.xy / uSize;
    vec3 c = texture(uC, uv).rgb;
    float pe = uPulse * pulseEnv(uTime, uBpm, uPulseShape);
    float glowAmt = uGlow * (1.0 + pe);
    if (glowAmt > 0.0) {
        float l0 = 1.0 + uGlowRadius * 4.5;
        vec3 g = vec3(0.0);
        for (int i = 0; i < 4; ++i) g += textureLod(uC, uv, l0 + float(i) * 0.8).rgb;
        g = max(g * 0.25 - 0.10, 0.0) / 0.9;
        // keep the glow on the subject: mask from source brightness, softened slightly
        float m = textureLod(uC, uv, max(0.0, l0 - 1.0)).a;
        m = smoothstep(0.10, 0.45, m);
        g = clamp(g * glowAmt * 2.5 * m, 0.0, 1.0);
        c = 1.0 - (1.0 - c) * (1.0 - g);   // screen blend
    }
    if (uSparkle > 0.0) {
        float blk = max(4.0, floor(uSize.y / 40.0 * (0.35 + uSparkleSize * 1.65)));
        uint stick = uint(max(uTime, 0.0) * 10.0);
        vec2 px = gl_FragCoord.xy;
        ivec2 b0 = ivec2(floor(px / blk));
        for (int j = -2; j <= 2; ++j)
            for (int i = -2; i <= 2; ++i) {
                ivec2 b = b0 + ivec2(i, j);
                if (b.x < 0 || b.y < 0) continue;
                if (hash3(uint(b.x), uint(b.y), stick + 77u) >= uSparkle * 0.06) continue;
                vec2 ctr = vec2(b) * blk + floor(blk * 0.5);
                if (textureLod(uC, ctr / uSize, log2(blk)).a < 0.45) continue;   // only on bright subject
                float amp = 0.6 + 0.4 * hash3(uint(b.x), uint(b.y), stick + 9u);
                vec2 d = abs(px - ctr - 0.5) / blk;
                if (max(d.x, d.y) > 2.0) continue;
                float sp = amp * (exp(-d.x * 1.2) * exp(-d.y * 8.0) + exp(-d.y * 1.2) * exp(-d.x * 8.0));
                c = clamp(c + sp, 0.0, 1.0);
            }
    }
    if (uHue != 0.0) c = hueRotate(c, uHue);   // last, so it recolours ink, dither and source alike
    fragColor = vec4(c, 1.0);
}
)";

static unsigned compile(unsigned type, const char* a, const char* b, std::string& err) {
    unsigned s = glCreateShader(type);
    const char* srcs[2] = {a, b};
    glShaderSource(s, b ? 2 : 1, srcs, nullptr);
    glCompileShader(s);
    int ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        err = log;
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static unsigned link(const char* frag, std::string& err) {
    unsigned vs = compile(GL_VERTEX_SHADER, kVert, nullptr, err);
    if (!vs) return 0;
    unsigned fs = compile(GL_FRAGMENT_SHADER, kCommon, frag, err);
    if (!fs) { glDeleteShader(vs); return 0; }
    unsigned p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    int ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof log, nullptr, log);
        err = log;
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

GpuRenderer::~GpuRenderer() {
    if (!progC_) return;
    glDeleteProgram(progA_); glDeleteProgram(progB_); glDeleteProgram(progC_); glDeleteProgram(progD_);
    glDeleteVertexArrays(1, &vao_);
    unsigned tex[] = {srcTex_, glyphTex_, outTex_, a_.tex, b_.tex, c_.tex};
    glDeleteTextures(6, tex);
    unsigned fbos[] = {outFbo_, a_.fbo, b_.fbo, c_.fbo};
    glDeleteFramebuffers(4, fbos);
}

bool GpuRenderer::init(int outW, int outH, std::string& err) {
    progA_ = link(kFragA, err); if (!progA_) return false;
    progB_ = link(kFragB, err); if (!progB_) return false;
    progC_ = link(kFragC, err); if (!progC_) return false;
    progD_ = link(kFragD, err); if (!progD_) return false;
    progCopy_ = link(kFragCopy, err); if (!progCopy_) return false;
    if (!lyr_.init(err)) return false;
    glGenVertexArrays(1, &vao_);
    glGenTextures(1, &glyphTex_);
    glGenTextures(1, &srcTex_);
    glGenTextures(1, &outTex_);
    glGenFramebuffers(1, &outFbo_);
    w_ = outW; h_ = outH;
    makeTarget(c_, w_, h_, true);
    glBindTexture(GL_TEXTURE_2D, outTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w_, h_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, outFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, outTex_, 0);
    bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!ok) { err = "Framebuffer incomplete"; return false; }
    return true;
}

void GpuRenderer::makeTarget(Target& t, int w, int h, bool mips) {
    if (t.w == w && t.h == h && t.tex) return;
    if (!t.tex) { glGenTextures(1, &t.tex); glGenFramebuffers(1, &t.fbo); }
    t.w = w; t.h = h;
    glBindTexture(GL_TEXTURE_2D, t.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (mips) glGenerateMipmap(GL_TEXTURE_2D);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void GpuRenderer::resize(int outW, int outH) {
    if (outW == w_ && outH == h_) return;
    w_ = outW; h_ = outH;
    makeTarget(c_, w_, h_, true);
    glBindTexture(GL_TEXTURE_2D, outTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w_, h_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
}

void GpuRenderer::upload(const Frame& src) {
    if (src.empty()) return;
    glBindTexture(GL_TEXTURE_2D, srcTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (src.w != srcW_ || src.h != srcH_) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, src.w, src.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, src.rgba.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        srcW_ = src.w; srcH_ = src.h;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, src.w, src.h, GL_RGBA, GL_UNSIGNED_BYTE, src.rgba.data());
    }
}

void GpuRenderer::render(const Params& p, const GlyphSet& g, const std::vector<LyBatch>& lyrics) {
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glBindVertexArray(vao_);
    if (g.version != glyphVersion_ && g.count > 0) {
        glBindTexture(GL_TEXTURE_2D, glyphTex_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, g.stripW(), g.cellH, 0, GL_RED, GL_UNSIGNED_BYTE, g.pixels.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glyphVersion_ = g.version;
    }
    if (srcW_ == 0) {
        glBindFramebuffer(GL_FRAMEBUFFER, outFbo_);
        glViewport(0, 0, w_, h_);
        glClearColor(p.bg[0], p.bg[1], p.bg[2], 1);
        glClear(GL_COLOR_BUFFER_BIT);
        lyr_.draw(lyrics, false, w_, h_, true);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return;
    }
    auto U = [](unsigned prog, const char* n) { return glGetUniformLocation(prog, n); };
    glActiveTexture(GL_TEXTURE0);

    // Lyrics that belong to the picture go in first, on a copy framed like the output.
    bool under = false;
    for (auto& b : lyrics) under |= b.under;
    unsigned srcTex = srcTex_;
    int sw = srcW_, sh = srcH_;
    if (under) {
        makeTarget(canvas_, w_, h_, false);
        glBindFramebuffer(GL_FRAMEBUFFER, canvas_.fbo);
        glViewport(0, 0, w_, h_);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        const FitRect r = fitRect(srcW_, srcH_, w_, h_, p.fill != 0);
        glEnable(GL_SCISSOR_TEST);
        glScissor(int(r.x), int(r.y), int(r.w + 0.5f), int(r.h + 0.5f));
        glUseProgram(progCopy_);
        glBindTexture(GL_TEXTURE_2D, srcTex_);
        glUniform1i(U(progCopy_, "uSrc"), 0);
        glUniform4f(U(progCopy_, "uRect"), r.x, r.y, r.w, r.h);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDisable(GL_SCISSOR_TEST);
        lyr_.draw(lyrics, true, w_, h_, false);
        glBindVertexArray(vao_);
        srcTex = canvas_.tex; sw = w_; sh = h_;
    }
    makeTarget(a_, sw, sh, true);
    makeTarget(b_, sw, sh, true);

    // ---- A ----
    glBindFramebuffer(GL_FRAMEBUFFER, a_.fbo);
    glViewport(0, 0, a_.w, a_.h);
    glUseProgram(progA_);
    glBindTexture(GL_TEXTURE_2D, srcTex);
    glUniform1i(U(progA_, "uPre"), under ? 1 : 0);
    glUniform1i(U(progA_, "uSrc"), 0);
    glUniform2f(U(progA_, "uSize"), float(a_.w), float(a_.h));
    glUniform1f(U(progA_, "uTime"), p.time);
    glUniform1f(U(progA_, "uBright"), p.brightness);
    glUniform1f(U(progA_, "uContrast"), p.contrast);
    glUniform1f(U(progA_, "uGamma"), p.gamma);
    glUniform1f(U(progA_, "uSat"), p.saturation);
    glUniform1f(U(progA_, "uLumLo"), p.lumLo);
    glUniform1f(U(progA_, "uLumHi"), p.lumHi);
    glUniform1f(U(progA_, "uThresh"), p.threshold);
    glUniform1f(U(progA_, "uNoise"), p.noise);
    glUniform1f(U(progA_, "uGlitch"), p.glitch);
    glUniform1f(U(progA_, "uPulse"), p.pulse);
    glUniform1f(U(progA_, "uBpm"), p.pulseBpm);
    glUniform1i(U(progA_, "uPulseShape"), p.pulseShape);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTexture(GL_TEXTURE_2D, a_.tex);
    glGenerateMipmap(GL_TEXTURE_2D);

    // ---- B ----
    glBindFramebuffer(GL_FRAMEBUFFER, b_.fbo);
    glViewport(0, 0, b_.w, b_.h);
    glUseProgram(progB_);
    glBindTexture(GL_TEXTURE_2D, a_.tex);
    glUniform1i(U(progB_, "uA"), 0);
    glUniform2f(U(progB_, "uSize"), float(b_.w), float(b_.h));
    glUniform1f(U(progB_, "uBlur"), p.blur);
    glUniform1f(U(progB_, "uSharpen"), p.sharpen);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindTexture(GL_TEXTURE_2D, b_.tex);
    glGenerateMipmap(GL_TEXTURE_2D);

    // ---- C ----
    glBindFramebuffer(GL_FRAMEBUFFER, c_.fbo);
    glViewport(0, 0, w_, h_);
    glUseProgram(progC_);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, b_.tex);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, glyphTex_);
    const int cellH = cellHeightFromDetail(p.detail);
    const int cellW = int(cellH * g.aspect() + 0.5f) < 2 ? 2 : int(cellH * g.aspect() + 0.5f);
    glUniform1i(U(progC_, "uB"), 0);
    glUniform1i(U(progC_, "uGlyphs"), 1);
    glUniform2f(U(progC_, "uOut"), float(w_), float(h_));
    glUniform2f(U(progC_, "uSrcSize"), float(sw), float(sh));
    glUniform2f(U(progC_, "uBSize"), float(b_.w), float(b_.h));
    glUniform1i(U(progC_, "uFill"), p.fill);
    glUniform1i(U(progC_, "uAscii"), p.asciiOn ? 1 : 0);
    glUniform1i(U(progC_, "uDither"), p.ditherOn ? 1 : 0);
    glUniform1i(U(progC_, "uInvert"), p.invert ? 1 : 0);
    glUniform1i(U(progC_, "uCellH"), cellH);
    glUniform1i(U(progC_, "uCellW"), cellW);
    glUniform1i(U(progC_, "uGlyphCount"), g.count);
    glUniform1i(U(progC_, "uGlyphCellW"), g.cellW);
    glUniform1f(U(progC_, "uAsciiBlack"), p.asciiBlack);
    glUniform1i(U(progC_, "uAsciiColor"), p.asciiColor);
    glUniform1i(U(progC_, "uDitherColor"), p.ditherColor);
    glUniform1i(U(progC_, "uDitherType"), p.ditherType);
    glUniform1i(U(progC_, "uDitherScale"), p.ditherScale);
    glUniform1i(U(progC_, "uLevels"), p.ditherLevels);
    glUniform3fv(U(progC_, "uAsciiInk"), 1, p.asciiInk);
    glUniform3fv(U(progC_, "uDitherInk"), 1, p.ditherInk);
    glUniform3fv(U(progC_, "uBg"), 1, p.bg);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, c_.tex);
    glGenerateMipmap(GL_TEXTURE_2D);

    // ---- D (post) ----
    glBindFramebuffer(GL_FRAMEBUFFER, outFbo_);
    glViewport(0, 0, w_, h_);
    glUseProgram(progD_);
    glUniform1i(U(progD_, "uC"), 0);
    glUniform2f(U(progD_, "uSize"), float(w_), float(h_));
    glUniform1f(U(progD_, "uTime"), p.time);
    glUniform1f(U(progD_, "uGlow"), p.glow);
    glUniform1f(U(progD_, "uGlowRadius"), p.glowRadius);
    glUniform1f(U(progD_, "uSparkle"), p.sparkle);
    glUniform1f(U(progD_, "uSparkleSize"), p.sparkleSize);
    glUniform1f(U(progD_, "uPulse"), p.pulse);
    glUniform1f(U(progD_, "uBpm"), p.pulseBpm);
    glUniform1i(U(progD_, "uPulseShape"), p.pulseShape);
    glUniform1f(U(progD_, "uHue"), p.hueShift);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    lyr_.draw(lyrics, false, w_, h_, true);

    glBindVertexArray(0);
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void GpuRenderer::readback(std::vector<uint8_t>& dst) {
    dst.resize(size_t(w_) * h_ * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, outFbo_);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w_, h_, GL_RGBA, GL_UNSIGNED_BYTE, dst.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

}  // namespace sm
