LY_CODE(
float lyH(float n) { return fract(sin(n * 12.9898) * 43758.5453); }
float lyN(vec2 p) {
    float ix = floor(p.x); float iy = floor(p.y); float fx = p.x - ix; float fy = p.y - iy;
    fx = fx * fx * (3.0 - 2.0 * fx); fy = fy * fy * (3.0 - 2.0 * fy);
    float a = lyH(ix + iy * 57.0); float b = lyH(ix + 1.0 + iy * 57.0);
    float c = lyH(ix + iy * 57.0 + 57.0); float d = lyH(ix + 58.0 + iy * 57.0);
    return mix(mix(a, b, fx), mix(c, d, fx), fy);
}
vec2 lyS(vec2 q, vec4 A, vec4 Ab) {
    if (q.x < Ab.x || q.y < Ab.y || q.x > Ab.z || q.y > Ab.w) return vec2(0.0, 1.0);
    return lyTex(vec2(A.x + q.x * A.z, A.y + q.y * A.w));
}
vec2 lyD(vec2 q, vec4 A, vec4 Ab, vec4 B, vec4 Bb, float m) {
    vec2 a = lyS(q, A, Ab);
    if (m > 0.001) { vec2 b = lyS(q, B, Bb); a = vec2(mix(a.x, b.x, m), mix(a.y, b.y, m)); }
    return vec2((a.x - 0.5) * 2.0 * LY_SPREAD, a.y);
}
vec3 lyHeat(float h) {
    h = clamp(h, 0.0, 1.0);
    return vec3(clamp(h * 2.6, 0.0, 1.0), clamp(h * 2.2 - 0.55, 0.0, 1.0), clamp(h * 2.6 - 1.7, 0.0, 1.0));
}
vec4 lyShade(vec2 e, vec4 A, vec4 Ab, vec4 B, vec4 Bb, vec4 col, vec4 glow, vec4 P, vec4 Q) {
    vec2 q = e;
    if (Q.z > 0.001) q = vec2(q.x + Q.z * 0.05 * sin(e.y * 8.0 + uTime * 3.1 + P.w * 6.0), q.y + Q.z * 0.04 * sin(e.x * 7.0 + uTime * 2.3 + P.w * 9.0));
    vec2 s = lyD(q, A, Ab, B, Bb, P.z);
    float d = s.x; float ord = s.y; float raw = s.x;
    if (raw < -LY_SPREAD * 0.97 && Q.y < 0.001 && uFill != 2) return vec4(0.0, 0.0, 0.0, 0.0);
    if (uPass == 1 && raw < -0.13 && Q.y < 0.001) return vec4(0.0, 0.0, 0.0, 0.0);
    if (uNib > 0.001 && raw > -0.16) {
        float g = 0.014;
        float gx = lyD(vec2(q.x + g, q.y), A, Ab, B, Bb, P.z).x - lyD(vec2(q.x - g, q.y), A, Ab, B, Bb, P.z).x;
        float gy = lyD(vec2(q.x, q.y + g), A, Ab, B, Bb, P.z).x - lyD(vec2(q.x, q.y - g), A, Ab, B, Bb, P.z).x;
        float gl = sqrt(gx * gx + gy * gy) + 0.0005;
        d += uNib * 0.055 * (abs(gx * uNibX + gy * uNibY) / gl - 0.55);
    }
    d += P.x;
    if (Q.y > 0.001) {
        float cx = (e.x + P.w * 3.0) * 15.0; float ci = floor(cx); float cf = abs(cx - ci - 0.5) / 15.0;
        float r = lyH(ci + P.w * 7.0); float len = Q.y * max(0.0, r - 0.45) * 1.15;
        if (len > 0.015) for (int k = 1; k <= 7; ++k) {
            float t = float(k) / 7.0;
            vec2 u = lyD(vec2(q.x, q.y - len * t), A, Ab, B, Bb, P.z);
            float w = 0.021 * (1.0 - 0.55 * t) + (k > 5 ? 0.006 : 0.0);
            float c = min(u.x + P.x, w - cf);
            if (c > d) { d = c; ord = min(1.0, u.y + 0.15 * t); }
        }
    }
    float R = P.y; float vis = 1.0; float tip = 0.0;
    if (R < 0.999) {
        float edge = R * 1.08 - 0.04;
        vis = 1.0 - smoothstep(edge - 0.015, edge + 0.025, ord);
        tip = exp(-abs(ord - edge) * 22.0) * smoothstep(0.0, 0.03, R);
    }
    float px = Q.x;
    if (uPass == 0) {
        float a = 0.0; vec3 c = vec3(0.0, 0.0, 0.0);
        if (glow.w > 0.001) {
            float fall = exp(-max(-d, 0.0) / (0.012 + uGlowR * 0.13)) * smoothstep(-LY_SPREAD * 0.97, -LY_SPREAD * 0.45, raw);
            float g = glow.w * fall * fall * vis;
            c = vec3(glow.x * g, glow.y * g, glow.z * g); a = clamp(g * 0.45, 0.0, 0.85);
        }
        if (uFill == 2) {
            float f = 0.0;
            for (int k = 1; k <= 6; ++k) {
                float t = float(k) / 6.0;
                float sway = (lyN(vec2(e.x * 5.0 + P.w * 9.0, e.y * 4.0 + uTime * 3.4)) - 0.5) * 0.22 * t;
                float hi = 0.42 * t * (0.35 + lyN(vec2(e.x * 7.0 + P.w * 5.0, uTime * 2.6)));
                float u = lyD(vec2(q.x + sway, q.y + hi), A, Ab, B, Bb, P.z).x;
                f = max(f, smoothstep(-0.05, 0.03, u) * (1.0 - t * 0.85));
            }
            f *= vis * (0.7 + 0.6 * lyN(vec2(e.x * 9.0, e.y * 9.0 + uTime * 5.0)));
            vec3 h = lyHeat(f * 0.85);
            c = vec3(max(c.x, h.x * f), max(c.y, h.y * f), max(c.z, h.z * f)); a = max(a, clamp(f * 0.8, 0.0, 1.0));
        }
        if (uOutline > 0.0005) {
            float o = clamp((d + uOutline) * px + 0.5, 0.0, 1.0) * vis;
            c = vec3(mix(c.x, uOutR, o), mix(c.y, uOutG, o), mix(c.z, uOutB, o)); a = mix(a, 1.0, o);
        }
        return vec4(c.x * col.w, c.y * col.w, c.z * col.w, a * col.w);
    }
    float cov = clamp(d * px + 0.5, 0.0, 1.0) * vis * col.w;
    if (cov <= 0.002) return vec4(0.0, 0.0, 0.0, 0.0);
    vec3 c = vec3(col.x, col.y, col.z);
    float gy = clamp((e.y + 0.62) / 0.75, 0.0, 1.0);
    if (uFill == 1) c = vec3(mix(c.x, uC2R, gy), mix(c.y, uC2G, gy), mix(c.z, uC2B, gy));
    if (uFill == 2) {
        float h = 0.26 + 0.46 * gy + 0.50 * (lyN(vec2(e.x * 6.0 + P.w * 4.0, e.y * 5.0 + uTime * 2.8)) - 0.4) + Q.w * 0.12;
        vec3 f = lyHeat(h);
        c = vec3(mix(f.x, c.x, 0.12), mix(f.y, c.y, 0.12), mix(f.z, c.z, 0.12));
    }
    if (uFill == 3) {
        float b = gy < 0.52 ? mix(1.0, 0.62, gy / 0.52) : mix(0.30, 1.0, (gy - 0.52) / 0.48);
        float sh = exp(-abs(fract(e.x * 0.35 + e.y * 0.25 - uTime * 0.45 + P.w) - 0.5) * 26.0);
        b = b + sh * 0.9 + 0.25 * smoothstep(0.05, 0.0, d);
        c = vec3(clamp(b * mix(1.0, c.x, 0.55), 0.0, 1.0), clamp(b * mix(1.0, c.y, 0.55), 0.0, 1.0), clamp(b * mix(1.0, c.z, 0.55), 0.0, 1.0));
    }
    float lit = clamp(tip * uPen + Q.w * (uFill == 2 ? 0.08 : 0.35), 0.0, 1.0);
    c = vec3(mix(c.x, 1.0, lit), mix(c.y, 1.0, lit), mix(c.z, 1.0, lit));
    return vec4(c.x * cov, c.y * cov, c.z * cov, cov);
}
)
