#pragma once

namespace fw {

/// Picture effects, one pixel shader each: compiled with EFFECT set to the number in core/Effects.h. The picture comes in
/// premultiplied, with smaller versions of itself for blurs. Distances are relative to its height, so that an effect looks
/// the same in a small preview and in a 4K export, and time is the only source of change, so both show the same.
/// The source is kEffectTools, then kEffects or kMoreEffects, then kEffectEnd; in pieces, because the compiler limits the
/// length of one string.
inline constexpr char kEffectTools[] = R"hlsl(
cbuffer Params : register(b0) {
    float4 yuvR, yuvG, yuvB;  // not used here
    float4 adjust;            // x: amount, 0 to 1
    float4 color;
    float4 misc;              // seconds since the start of the effect, aspect ratio, 1/width, 1/height
    int4   mode;
};
Texture2D tex0 : register(t0);
SamplerState samp : register(s0);
struct VS { float4 pos : SV_Position; float2 uv : TEXCOORD0; };

#define amount adjust.x
#define time   misc.x
#define aspect misc.y

float4 at(float2 uv) { return tex0.SampleLevel(samp, uv, 0); }
float4 mirrored(float2 uv) { return at(1 - abs(1 - fmod(abs(uv), 2))); }
float3 plain(float4 c) { return c.a > 0 ? c.rgb / c.a : 0; }
float luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
float3 screened(float3 a, float3 b) { return 1 - (1 - saturate(a)) * (1 - saturate(b)); }

float2 square(float2 uv) { return (uv - 0.5) * float2(aspect, 1); }   // centred, 1 = the height
float2 back(float2 d) { return d / float2(aspect, 1) + 0.5; }
float2 turned(float2 d, float angle)
{
    float s, c;
    sincos(angle, s, c);
    return float2(d.x * c - d.y * s, d.x * s + d.y * c);
}

float rnd(float2 p)
{
    float3 q = frac(float3(p.xyx) * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return frac((q.x + q.y) * q.z);
}
float3 rnd3(float2 p) { return float3(rnd(p), rnd(p + 41.7), rnd(p + 93.1)); }
float noise(float2 p)
{
    float2 i = floor(p), f = frac(p);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(rnd(i), rnd(i + float2(1, 0)), f.x), lerp(rnd(i + float2(0, 1)), rnd(i + 1), f.x), f.y);
}
float clouds(float2 p) { return 0.5 * noise(p) + 0.27 * noise(p * 2.1 + 7) + 0.15 * noise(p * 4.3 + 3) + 0.08 * noise(p * 8.7 + 1); }
float tick(float rate) { return floor(time * rate + 0.001); }

float lodFor(float distance) { return log2(max(1, distance / misc.w)); }   // the size at which samples this far apart miss nothing
float4 small(float2 uv, float size) { return tex0.SampleLevel(samp, uv, lodFor(size)); }
float4 blurred(float2 uv, float radius)
{
    float lod = lodFor(radius * 0.28);
    float4 sum = 0;
    [loop] for (int k = 0; k < 32; ++k) {
        float a = k * 2.399963, r = radius * sqrt((k + 0.5) / 32);
        sum += tex0.SampleLevel(samp, uv + r * float2(cos(a) / aspect, sin(a)), lod);
    }
    return sum / 32;
}
/// Dark lines across the picture, 0 to 1. Too fine to show at this size, they become their average instead of a pattern.
float scanlines(float y, float count) { return lerp(0.5, 0.5 + 0.5 * sin(y * count * 6.2831853), smoothstep(1.3, 2.6, 1 / (count * misc.w))); }
float corners(float2 uv) { return smoothstep(0.35, 1.05, length((uv - 0.5) * 1.41421)); }

/// Distance to a heart that stands on (0, 0) and is about 1 high, y up; negative inside.
float heart(float2 p)
{
    p.x = abs(p.x);
    if (p.x + p.y > 1) return length(p - float2(0.25, 0.75)) - 0.35355;
    float2 a = p - float2(0, 1), b = p - 0.5 * max(p.x + p.y, 0);
    return sqrt(min(dot(a, a), dot(b, b))) * sign(p.x - p.y);
}
/// Where a hand-held camera is at a time: x and y, and its angle.
float3 wiggle(float t)
{
    return float3(0.030 * sin(t * 7.1) + 0.070 * (noise(float2(t * 4.3, 1.3)) - 0.5),
                  0.022 * sin(t * 9.3 + 1) + 0.070 * (noise(float2(t * 4.9, 7.7)) - 0.5),
                  0.030 * sin(t * 5.7 + 2) + 0.050 * (noise(float2(t * 3.7, 4.2)) - 0.5));
}
/// Distance to the edge of the picture; negative inside.
float outside(float2 d)
{
    float2 e = abs(d) - 0.5 * float2(aspect, 1);
    return length(max(e, 0)) + min(max(e.x, e.y), 0);
}
)hlsl"
R"hlsl(
static const float PI2 = 6.2831853;

float ease(float x) { return smoothstep(0, 1, x); }
float cover(float gap) { return saturate(0.5 - gap / misc.w); }        // of a shape, from the distance to its edge
float4 onto(float4 below, float4 above) { return above + below * (1 - above.a); }
float3 rainbow(float h) { return saturate(abs(frac(h + float3(0, 2.0 / 3, 1.0 / 3)) * 6 - 3) - 1); }
/// A soft point and a soft line. Too fine to show at this size, they become fainter instead of flickering.
float spot(float far, float size) { float r = max(size, misc.w); return exp(-far * far / (r * r)) * size * size / (r * r); }
float thread(float gap, float size) { float r = max(size, 0.8 * misc.w); return exp(-gap * gap / (r * r)) * size / r; }
float box(float2 p, float2 size, float r)
{
    float2 e = abs(p) - size + r;
    return length(max(e, 0)) + min(max(e.x, e.y), 0) - r;
}
/// The middle of the picture, as large as fits a box that reaches `size` to each side.
float4 filling(float2 p, float2 size, float zoom)
{
    float k = 0.5 * min(aspect / size.x, 1 / size.y) / zoom;
    return small(back(p * k), misc.w * k);
}
/// What lies behind frames: the picture, dark and out of focus.
float4 backdrop(float2 d) { return blurred(back(d / 1.2), 0.06) * float4(0.5, 0.5, 0.5, 1); }

#if EFFECT == 19 || EFFECT == 32
/// An instant photo of width w around (0, 0), with its shadow.
float4 polaroid(float2 p, float w, float zoom)
{
    float2 size = float2(0.5, 0.6) * w, q = p + float2(0, 0.10 * w);
    float whole = cover(box(p, size, 0.015 * w));
    float shade = 0.50 * exp(-max(box(p - float2(0.01, 0.025) * w, size, 0.03 * w), 0) * 22 / w);
    float4 print = filling(q, 0.44 * w, zoom);
    float3 paper = float3(0.97, 0.96, 0.92) * (0.96 + 0.04 * noise(p / w * 40));
    float3 face = lerp(paper, print.rgb + 0.10 * (1 - print.a), cover(box(q, 0.44 * w, 0.005 * w)));
    return float4(face * whole, whole + shade * (1 - whole));
}
#endif

#if EFFECT == 12
/// A phone of height h around (0, 0), with the picture on its screen.
float4 phone(float2 p, float h, float zoom)
{
    float2 size = float2(0.24, 0.5) * h;
    float gap = box(p, size, 0.055 * h), whole = cover(gap);
    float shade = 0.45 * exp(-max(box(p - float2(0, 0.02) * h, size, 0.055 * h), 0) * 18 / h);
    float4 shown = filling(p, size - 0.016 * h, zoom);
    float3 face = lerp(0.03, 0.62, smoothstep(-0.008 * h, -0.002 * h, gap));                                        // the metal edge
    float3 glass = shown.rgb + 0.10 * saturate(1 - abs(p.x + 0.6 * p.y + 0.12 * h) / (0.10 * h));                  // with a reflection
    face = lerp(face, glass, cover(gap + 0.016 * h));
    face *= 1 - cover(box(p + float2(0, 0.452 * h), float2(0.055, 0.013) * h, 0.013 * h));
    return float4(face * whole, whole + shade * (1 - whole));
}
#endif

#if EFFECT == 11
float4 cube(float2 d, float size, float angle)
{
    float3 from = float3(0, 0, -2.4), way = normalize(float3(d, 2.4));
    from.yz = turned(from.yz, -0.42);
    way.yz = turned(way.yz, -0.42);
    from.xz = turned(from.xz, angle);
    way.xz = turned(way.xz, angle);
    float3 lean = sign(way), first = (-lean * size - from) / way, last = (lean * size - from) / way;
    float enter = max(first.x, max(first.y, first.z));
    if (enter > min(last.x, min(last.y, last.z))) return 0;
    float3 hit = from + way * enter, n = -lean * step(enter, first);
    float2 face = n.y != 0 ? hit.xz : float2(hit.z * n.x - hit.x * n.z, hit.y);
    float4 print = filling(face, size, 1);
    float light = 0.45 + 0.65 * saturate(dot(-way, n));
    float rim = smoothstep(0.03, 0.0, 1 - max(abs(face.x), abs(face.y)) / size);
    return float4(saturate(print.rgb * light + 0.06 * (1 - print.a) + 0.35 * rim), 1);
}
#endif

#if EFFECT == 34
/// Distance to a skull about 1 wide around (0, 0), y down.
float skull(float2 p)
{
    float head = length((p - float2(0, -0.18)) * float2(1, 1.08)) - 0.48, jaw = box(p - float2(0, 0.30), float2(0.27, 0.24), 0.10);
    float mix = saturate(0.5 + 0.5 * (jaw - head) / 0.12);
    return lerp(jaw, head, mix) - 0.12 * mix * (1 - mix);
}
#endif
)hlsl"
R"hlsl(
#if EFFECT >= 35
static const float PI1 = 3.14159265;

/// Distance to a heart of this size with its middle at (0, 0), y down.
float heartAt(float2 p, float size) { return heart(float2(p.x, 0.52 * size - p.y) / size) * size; }
/// A heart with a glint, painted over a colour.
float3 withHeart(float3 below, float2 p, float size, float3 tint, float share)
{
    float3 skin = tint * (0.78 + 0.34 * saturate(0.5 - p.y / size)) + 0.55 * smoothstep(0.17, 0.03, length((p / size + float2(0.27, 0.30)) * float2(1, 1.3)));
    return lerp(below, saturate(skin), cover(heartAt(p, size)) * share);
}
float3 pinks(float k) { return lerp(float3(0.96, 0.13, 0.32), float3(1.00, 0.55, 0.72), k); }
/// Distance to a stroke from a to b.
float stroke(float2 p, float2 a, float2 b)
{
    float2 q = p - a, w = b - a;
    return length(q - w * saturate(dot(q, w) / dot(w, w)));
}
/// 1 on the lines between the cells of a grid, given the place in a cell (0 to 1) and the size of the cells.
float gridLines(float2 f, float2 cell, float wide)
{
    float2 g = min(f, 1 - f) * cell;
    return saturate(thread(g.x, wide) + thread(g.y, wide));
}
/// How far something has got that goes out and comes back once in a while; still at both ends.
float outAndBack(float go) { return smoothstep(0.03, 0.42, go) * smoothstep(0.97, 0.62, go); }
float star4(float2 p, float size) { return spot(length(p), size) * 1.4 + 0.8 * spot(p.x, size * 0.35) * spot(p.y, size * 3.2) + 0.8 * spot(p.y, size * 0.35) * spot(p.x, size * 3.2); }
#endif

#if EFFECT == 39
/// A sweet about 1 high, premultiplied: wrapped in paper, or on a stick.
float4 sweet(float2 p, float kind, float3 tint, float px)
{
    float3 white = float3(1, 0.97, 0.95);
    if (kind < 0.5) {
        float ball = length(p) - 0.24, side = abs(p.x);
        float paper = max(max(side - 0.47 - 0.02 * cos(p.y * 60), 0.20 - side), abs(p.y) - (side - 0.16) * 0.85);
        float3 skin = lerp(tint, white, smoothstep(-0.1, 0.1, sin(atan2(p.y, p.x) * 4 + length(p) * 16)));
        skin = skin * (0.80 + 0.9 * saturate(-p.y)) + 0.6 * smoothstep(0.08, 0.02, length(p - float2(-0.08, -0.11)));
        float a = saturate(0.5 - paper / px), b = saturate(0.5 - ball / px);
        float3 wrap = tint * (0.75 + 0.3 * cos(p.y / max(side, 0.1) * 14));
        return float4(saturate(lerp(wrap, skin, b)), 1) * max(a, b);
    }
    float2 q = p + float2(0, 0.16);
    float disc = length(q) - 0.29, stick = box(p - float2(0, 0.30), float2(0.022, 0.20), 0.01);
    float3 skin = lerp(tint, white, smoothstep(-0.12, 0.12, sin(atan2(q.y, q.x) * 2 + length(q) * 42)));
    skin = skin * (0.85 + 0.6 * saturate(-q.y)) + 0.5 * smoothstep(0.09, 0.02, length(q - float2(-0.10, -0.13)));
    float a = saturate(0.5 - stick / px), b = saturate(0.5 - disc / px);
    return float4(saturate(lerp(float3(0.95, 0.93, 0.88), skin, b)), 1) * max(a, b);
}
#endif

#if EFFECT == 40
/// A digit in a box of 1 by 2, made of seven bars.
float digit(float2 p, int n)
{
    static const int BARS[10] = {63, 6, 91, 79, 102, 109, 125, 7, 127, 111};
    int b = BARS[n];
    float g = 9;
    if (b & 1) g = min(g, stroke(p, float2(0.2, 0.2), float2(0.8, 0.2)));
    if (b & 2) g = min(g, stroke(p, float2(0.8, 0.2), float2(0.8, 1)));
    if (b & 4) g = min(g, stroke(p, float2(0.8, 1), float2(0.8, 1.8)));
    if (b & 8) g = min(g, stroke(p, float2(0.2, 1.8), float2(0.8, 1.8)));
    if (b & 16) g = min(g, stroke(p, float2(0.2, 1), float2(0.2, 1.8)));
    if (b & 32) g = min(g, stroke(p, float2(0.2, 0.2), float2(0.2, 1)));
    if (b & 64) g = min(g, stroke(p, float2(0.2, 1), float2(0.8, 1)));
    return g;
}
#endif

#if EFFECT == 46
/// A pumpkin with a lit face, about 1 wide, premultiplied.
float4 pumpkin(float2 p, float px, float flame)
{
    float body = 9, rib = 0;
    [loop] for (int i = 0; i < 5; ++i) {
        float side = abs(i - 2), x = (i - 2) * (0.165 - 0.012 * side), g = (length((p - float2(x, 0.01 * side)) / float2(0.17, 0.37 - 0.022 * side * side - 0.012 * side)) - 1) * 0.17;
        if (g < body) { body = g; rib = (p.x - x) / 0.13; }
    }
    float stem = max(abs(p.x - 0.10 * (p.y + 0.36) * (p.y + 0.36) * 8) - 0.045 + 0.05 * (p.y + 0.50), max(-0.50 - p.y, p.y + 0.30));
    float2 m = float2(abs(p.x), p.y);
    float eye = max(-m.y - 0.17 + 0.9 * abs(m.x - 0.17), m.y + 0.03);                                              // triangles
    float nose = max(-p.y - 0.01 + 1.5 * m.x, p.y - 0.065);
    float smile = max(abs(p.y - 0.17 + 0.9 * m.x * m.x + 0.022 * (abs(frac(p.x * 7) * 4 - 2) - 1)) - 0.052 * (1 - pow(m.x / 0.33, 2)), m.x - 0.32);
    float face = min(eye, min(nose, smile));
    float3 skin = float3(1, 0.47, 0.06) * (0.58 + 0.42 * saturate(1 - rib * rib) - 0.45 * p.y);
    float3 lit = lerp(float3(1, 0.93, 0.45), float3(1, 0.62, 0.10), saturate(length(p - float2(0, 0.1)) * 3)) * flame;
    skin = lerp(skin, float3(0.45, 0.14, 0.02), 0.85 * saturate(0.5 - (face - 0.016) / max(px, 0.01)));            // the cut edge
    skin = lerp(skin, lit, saturate(0.5 - face / px));
    float a = saturate(0.5 - body / px), b = saturate(0.5 - stem / px);
    return float4(saturate(lerp(float3(0.30, 0.42, 0.12), skin, a)), 1) * max(a, b);
}
#endif

)hlsl"
R"hlsl(
#if EFFECT == 52
/// A rose seen from above, 1 in radius, premultiplied. `open` from 0 to 1.
float4 rose(float2 p, float open, float px, float turn)
{
    float4 sum = 0;
    float way = atan2(p.y, p.x), far = length(p);
    [loop] for (int l = 0; l < 6; ++l) {
        float r = (1 - 0.155 * l) * saturate(open * 1.9 - 0.16 * (5 - l)), petals = l < 3 ? 2.5 : 1.5;
        float a = way + turn + l * 1.1, rim = r * (0.80 + 0.20 * sqrt(abs(cos(a * petals)))) + 1e-4;
        float3 skin = lerp(float3(0.38, 0.0, 0.03), float3(0.95, 0.08, 0.13), pow(saturate(far / rim), 2.5));
        skin *= (0.74 + 0.26 * abs(cos(a * petals))) * (1.05 - 0.06 * l);
        skin += float3(0.30, 0.10, 0.10) * smoothstep(0.90, 1, far / rim);
        float in1 = saturate(0.5 - (far - rim) / px) * step(0.01, r);
        sum = onto(sum, float4(0, 0, 0, 0.40) * exp(-max(far - rim, 0) * 14) * step(0.01, r) * (l ? 1 : 0.6) * smoothstep(1.5, 1, far));
        sum = onto(sum, float4(saturate(skin), 1) * in1);
    }
    return sum;
}
#endif

#if EFFECT == 58
float pentagon(float2 p)      // the distance of its side from the middle
{
    float a = atan2(p.x, -p.y), k = PI2 / 5;
    return cos(a - round(a / k) * k) * length(p);
}
#endif

#if EFFECT == 61
/// Distance to the strokes of a small drawing about 1 high.
float doodle(float2 p, int kind)
{
    float g = 9;
    float2 m = float2(abs(p.x), p.y);
    if (kind == 0) {                               // a tree
        [unroll] for (int i = 0; i < 3; ++i) {
            float y = -0.42 + 0.22 * i, w = 0.16 + 0.08 * i;
            g = min(g, min(stroke(m, float2(0.03 * i, y), float2(w, y + 0.26)), stroke(m, float2(w, y + 0.26), float2(0.03 * (i + 1), y + 0.24))));
        }
        g = min(g, min(stroke(m, float2(0.06, 0.28), float2(0.06, 0.44)), stroke(m, float2(0, 0.44), float2(0.06, 0.44))));
        g = min(g, min(abs(length(p - float2(0.07, 0.10)) - 0.025), abs(length(p - float2(-0.06, -0.12)) - 0.025)));
    } else if (kind == 1) {                        // a cane
        float2 q = p - float2(0, -0.22);
        g = q.y < 0 ? abs(abs(length(q) - 0.17) - 0.055) : min(abs(abs(q.x + 0.17) - 0.055) + max(q.y - 0.62, 0), abs(abs(q.x - 0.17) - 0.055) + max(q.y - 0.08, 0));
        [unroll] for (int i = 0; i < 5; ++i) g = min(g, stroke(p, float2(-0.225, -0.10 + 0.11 * i), float2(-0.115, -0.15 + 0.11 * i)));
    } else if (kind == 2) {                        // a star
        float a = atan2(p.x, -p.y), k = PI2 / 5, r = length(p);
        a = abs(a - round(a / k) * k);
        g = stroke(r * float2(sin(a), cos(a)), float2(0, 0.42), 0.19 * float2(sin(k / 2), cos(k / 2)));
    } else if (kind == 3) {                        // a present
        g = min(abs(box(p - float2(0, 0.12), float2(0.32, 0.26), 0.01)), min(abs(p.x) + max(abs(p.y - 0.12) - 0.26, 0), abs(p.y - 0.02) + max(m.x - 0.32, 0)));
        g = min(g, abs(length((m - float2(0.12, -0.24)) * float2(0.8, 1.2)) - 0.10));
    } else if (kind == 4) {                        // his hat
        g = min(abs(box(p - float2(0, 0.24), float2(0.36, 0.07), 0.07)), abs(length(p - float2(0.34, -0.06)) - 0.07));
        g = min(g, min(stroke(p, float2(-0.28, 0.17), float2(-0.06, -0.32)), stroke(p, float2(-0.06, -0.32), float2(0.16, -0.30))));
        g = min(g, min(stroke(p, float2(0.16, -0.30), float2(0.33, -0.13)), min(stroke(p, float2(0.28, 0.17), float2(0.14, -0.12)), stroke(p, float2(0.14, -0.12), float2(0.28, -0.03)))));
    } else {                                       // a snowflake
        float a = atan2(p.y, p.x), k = PI2 / 6, r = length(p);
        a = abs(a - round(a / k) * k);
        float2 q = r * float2(cos(a), sin(a));
        g = min(stroke(q, 0, float2(0.42, 0)), min(stroke(q, float2(0.20, 0), float2(0.29, 0.09)), stroke(q, float2(0.30, 0), float2(0.37, 0.07))));
    }
    return g;
}
#endif

#if EFFECT == 64
/// The inside of a long box whose sides all show the picture, turned about its upright axis; at rest one side fills the view.
float4 revolving(float2 d, float angle, float back1, float tilt)
{
    static const float FOCUS = 1.5;
    float3 size = float3(aspect, 1, aspect) / 2, from = float3(0, 0, -size.z - FOCUS - back1), way = normalize(float3(d, FOCUS));
    from.z += size.z;                              // tilted about its front, so that it stays in the middle
    from.yz = turned(from.yz, -tilt);
    way.yz = turned(way.yz, -tilt);
    from.z -= size.z;
    from.xz = turned(from.xz, angle);
    way.xz = turned(way.xz, angle);
    float3 lean = float3(way.x < 0 ? -1 : 1, way.y < 0 ? -1 : 1, way.z < 0 ? -1 : 1), slope = max(abs(way), 1e-5) * lean;
    float3 first = (-lean * size - from) / slope, last = (lean * size - from) / slope;
    float enter = max(first.x, max(first.y, first.z));
    if (enter > min(last.x, min(last.y, last.z))) return 0;
    float3 hit = from + way * enter, n = -lean * step(enter, first);
    if (n.y != 0) return float4(float3(0.10, 0.11, 0.14), 1);
    float light = lerp(0.35, 1, pow(saturate(dot(-way, n)), 0.7));
    float4 print = small(back(float2(hit.z * n.x - hit.x * n.z, hit.y)), misc.w);
    return float4(print.rgb * lerp(1, light, saturate(back1 * 6)), print.a);
}
#endif

float4 effect(float2 uv)
{
    float4 s = at(uv);
    float3 c = plain(s);
    float2 d = square(uv);
    float3 o = c;
)hlsl";

/// Effects 1 to 34. The others are in MoreEffectShaders.h, because all together would be too long for one string.
inline constexpr char kEffects[] = R"hlsl(
#if EFFECT == 1    // grainy crackle: film with coarse grain, dust, scratches and fine cracks that jump about
    float beat = tick(14);
    float3 film = lerp(luma(c), c, 0.72) * float3(1.03, 0.98, 0.90);
    film = (film - 0.5) * 1.12 + 0.51;
    film *= 1 + (rnd(float2(beat, 2)) - 0.5) * 0.20;
    float grain = 0.6 * rnd(floor(d * 540) + beat * float2(1.71, 3.13)) + 0.4 * noise(d * 210 + beat * float2(17.3, 5.9)) - 0.5;
    film += grain * 0.50 * (1 - 0.45 * luma(c));
    float2 place = d * 2.6 + rnd3(float2(beat, 5)).xy * 40;
    float crack = smoothstep(0.010, 0.001, abs(clouds(place) - 0.5)) * smoothstep(0.62, 0.74, noise(place * 1.3 + 9));
    film += crack * 0.65;
    [loop] for (int i = 0; i < 12; ++i) {          // dust, light and dark
        float3 k = rnd3(float2(beat, i * 7 + 31));
        float2 gap = turned(d - (k.xy - 0.5) * float2(aspect, 1), k.x * 6);
        film += (i % 3 ? 0.75 : -0.6) * step(0.4, k.z) * smoothstep(0.0065 * k.z, 0.001, length(gap * float2(1, 0.45 + k.y)));
    }
    [loop] for (int j = 0; j < 2; ++j) {           // scratches along the film
        float x = rnd(float2(tick(3.5) + j * 17, 11)) + 0.0015 * sin(uv.y * 8 + beat);
        film += 0.32 * step(0.35, rnd(float2(tick(3.5), j + 20))) * smoothstep(0.0014, 0, abs(uv.x - x)) * (0.3 + 0.7 * noise(float2(uv.y * 16, beat)));
    }
    o = lerp(c, film * (1 - 0.45 * corners(uv)), amount);

#elif EFFECT == 2  // old tv: a round tube with lines, static, a rolling bar and colours that do not quite meet
    float2 e = (uv - 0.5) * 2;
    e *= (1 + 0.12 * amount * dot(e, e)) / (1 + 0.09 * amount);
    float2 q = e / 2 + 0.5;
    float beat = tick(24), row = floor(q.y * 240);
    float bar = smoothstep(0.16, 0, abs(q.y - (frac(time * 0.22) * 1.4 - 0.2)));
    float slip = step(0.86, rnd(float2(tick(8), 4)));
    q.x += amount * ((rnd(float2(row, beat)) - 0.5) * 0.0035 + (0.012 * bar + 0.02 * slip * noise(float2(q.y * 9, beat))) * sin(q.y * 60 + time * 30));
    float2 dx = float2(0.0035 * amount, 0);
    float4 mid = small(q, 0.0015 * amount), red = small(q + dx, 0.003 * amount), blue = small(q - dx, 0.003 * amount);
    float a = max(mid.a, max(red.a, blue.a));
    float3 glass = plain(float4(red.r, mid.g, blue.b, a));
    glass = lerp(luma(glass), glass, 1 - 0.35 * amount) * lerp(1, float3(0.94, 1.04, 1.02), amount);
    glass *= 1 - 0.42 * amount * scanlines(q.y, 240);
    glass *= 1 + amount * (0.30 + 0.35 * bar + 0.05 * sin(time * 50));
    glass += amount * (rnd(float2(floor(d.x * 320), row) + beat * float2(1.37, 2.11)) - 0.5) * (0.20 + 0.35 * bar);
    glass *= 1 - 0.65 * amount * corners(q);
    float2 rim = max(abs(e) - 0.90, 0);            // rounded corners
    float tube = lerp(1, smoothstep(0.10, 0.09, length(rim)), saturate(amount * 10));
    return float4(saturate(glass) * tube * a, a);

#elif EFFECT == 3  // rgb shear: red and blue lean away from each other, in jolts
    float beat = time * 1.4, jolt = exp(-frac(beat) * 3.5) * (rnd(float2(floor(beat), 3)) < 0.5 ? -1 : 1);
    float lean = amount * (0.07 * sin(time * 2.3) + 0.26 * jolt);
    float slice = (rnd(float2(floor(uv.y * 9), floor(beat))) - 0.5) * 0.05 * amount * abs(jolt);
    float2 way = float2((lean * (uv.y - 0.5) + 0.016 * amount + slice) / aspect * 1.5, 0);
    float4 r = mirrored(uv + way), g = mirrored(uv + 0.12 * way), b = mirrored(uv - way);
    return float4(r.r, g.g, b.b, max(g.a, max(r.a, b.a)));

#elif EFFECT == 4  // camera wiggle, with the blur of a moving camera
    float4 sum = 0;
    [loop] for (int k = 0; k < 8; ++k) {
        float3 w = wiggle(time - k * 0.0025) * amount * 1.3;
        sum += mirrored(back(turned(d, w.z) / (1 + 0.14 * amount) + w.xy));
    }
    return sum / 8;
)hlsl"
R"hlsl(
#elif EFFECT == 5  // rocket ascent: it rumbles, takes off with fire below and comes to rest again, every 2.5 seconds
    float t = frac(time / 2.5) * 2.5;
    float rumble = smoothstep(0, 0.9, t) * smoothstep(1.9, 1.5, t);
    float go = saturate((t - 0.85) / 0.95), pictures = ceil(amount * 4);   // all the way round, back to where it began
    float travel = pictures * go * go * go * (go * (go * 6 - 15) + 10);
    float speed = pictures * 30 * go * go * (go - 1) * (go - 1) / 0.95;
    float2 jitter = (rnd3(float2(tick(30), 6)).xy - 0.5) * 0.035 * rumble * amount;
    float2 seat = (d + jitter) / (1 + 0.06 * rumble * amount);
    seat.y -= 0.05 * amount * smoothstep(0.3, 0.85, t) * smoothstep(1.1, 0.85, t);                               // crouches before the jump
    seat.y += 0.05 * amount * exp(-max(t - 1.8, 0) * 7) * sin(max(t - 1.8, 0) * 22) * step(1.8, t);              // and lands softly
    float2 q = back(seat);
    float4 sum = 0;
    float streak = speed * 0.028;
    [loop] for (int k = 0; k < 28; ++k) {
        float2 p = q + float2(0, travel + streak * ((k + 0.5) / 28 - 0.5));
        p.x = 1 - abs(1 - fmod(abs(p.x), 2));
        p.y = clamp(pictures + 1 - abs(pictures + 1 - abs(p.y)), 0, pictures + 0.9999);   // one above the other, mirrored only beyond the ends
        sum += tex0.SampleLevel(samp, float2(p.x, frac(p.y)), lodFor(streak / 28));
    }
    sum /= 28;
    float burn = smoothstep(0.15, 0.95, t) * smoothstep(1.95, 1.35, t) * saturate(amount * 1.6);
    float flame = clouds(float2(d.x * 5, d.y * 2.4 + time * 6)) * 0.65 + clouds(float2(d.x * 11 + 5, d.y * 4 + time * 10)) * 0.35;
    float heat = saturate((uv.y - 0.95 + 0.62 * burn) * 2.0 + (flame - 0.5) * 1.7 * smoothstep(0.35, 0.8, uv.y)) * burn;
    float3 fire = lerp(lerp(float3(0.75, 0.10, 0.02), float3(1, 0.50, 0.06), smoothstep(0.05, 0.40, heat)), float3(1, 0.93, 0.60), smoothstep(0.40, 0.95, heat));
    float3 lit = plain(sum) + float3(0.20, 0.07, 0) * burn * uv.y;
    return float4(saturate(lerp(lit, fire, smoothstep(0, 0.45, heat))) * sum.a, sum.a);

#elif EFFECT == 6  // next page: the picture is a page that curls over from the lower right, with itself underneath
    float phase = frac(time / lerp(4, 1.5, amount));
    float go = saturate((phase - 0.10) / 0.72);
    go = go * go * (3 - 2 * go);
    static const float R = 0.13, PI = 3.14159265;
    float2 n = normalize(float2(1, lerp(0.55, 0.12, go)));
    float reach = 0.5 * (aspect * n.x + n.y);
    float fold = lerp(reach + 0.002, -reach - R - 0.02, go), x = dot(d, n), px = misc.w;
    // The page below, in the shadow of the curl.
    float4 result = s;
    result.rgb *= 1 - 0.55 * exp(-max(x - fold - R, 0) * 9) * smoothstep(0, 0.06, go) * smoothstep(1, 0.93, go);
    float over = saturate((x - fold) / R), angle = asin(over);
    if (x < fold + R) {
        // Lying flat, or on its way up.
        float2 rising = d + n * (x < fold ? 0 : R * angle - (x - fold));
        float4 front = at(back(rising));
        front.rgb *= 1 - 0.35 * over * over;
        // The other side: coming over the top, and flat above the rest of the page.
        float2 above = d + n * (x < fold ? 2 * (fold - x) + PI * R : R * (PI - angle) - (x - fold));
        float gap = outside(above);
        front.rgb *= 1 - 0.40 * exp(-max(gap, 0) * 16) * smoothstep(0, 0.05, go);
        float inside0 = saturate(0.5 - outside(rising) / px) * saturate((fold + R - x) / px);
        result = lerp(result, front, x < fold ? 1 : inside0);
        float4 print = small(back(above), 0.006);
        float light = 0.93 - 0.30 * pow(over, 3) + 0.10 * exp(-pow((x - fold - 0.35 * R) / (0.45 * R), 2)) - 0.10 * exp(-max(fold - x, 0) * 7);
        float3 paper = lerp(float3(0.97, 0.96, 0.93), plain(print), 0.16) * light;
        result = lerp(result, float4(saturate(paper) * print.a, print.a), saturate(0.5 - gap / px) * saturate((fold + R - x) / px));
    }
    return result;

#elif EFFECT == 7  // heart drift: hearts float up and sway, near ones large and soft
    float3 shown = lerp(c, screened(c, float3(0.22, 0.03, 0.10)), 0.5 * amount);
    [loop] for (int i = 0; i < 5; ++i) {
        float scale = 7.5 - 1.25 * i;
        float2 p = d * scale + float2(i * 5.3 + 0.35 * sin(time * 0.9 + i * 2.1), time * (0.85 + 0.12 * i) + i * 3.7);
        float3 k = rnd3(floor(p) + i * 31);
        float size = 0.34 + 0.22 * k.x;
        float2 f = frac(p) - 0.5 - (k.xy - 0.5) * 0.30;
        f = turned(f, 0.35 * sin(time * 1.5 + k.y * 6.28) + 0.3 * (k.x - 0.5)) / size;
        f = float2(f.x, 0.55 - f.y);
        float edge = max(i == 4 ? 0.10 : 0.02, 1.2 * misc.w * scale / size), h = heart(f);
        float cover = smoothstep(edge, -edge, h) * step(k.z, 0.45 * amount) * (i == 4 ? 0.62 : 0.94);
        float3 tint = lerp(float3(0.96, 0.13, 0.32), float3(1.00, 0.50, 0.68), k.y);
        tint *= 0.80 + 0.30 * saturate(f.y);
        tint += 0.55 * smoothstep(0.17, 0.03, length((f - float2(-0.27, 0.82)) * float2(1, 1.3)));               // a glint
        float halo = exp(-max(h, 0) * 9) * 0.22 * step(k.z, 0.45 * amount) * smoothstep(0.5, 0.35, max(abs(frac(p.x) - 0.5), abs(frac(p.y) - 0.5)));
        shown = lerp(screened(shown, float3(1, 0.35, 0.5) * halo), saturate(tint), cover);
    }
    o = shown;

#elif EFFECT == 8  // bokeh flash: lights out of focus that flare up; less than one flash a second, and never all white
    float flash = exp(-frac(time * 0.8) * 3.2) * smoothstep(0, 0.10, frac(time * 0.8));
    float3 soft = plain(blurred(uv, 0.030 * amount * flash + 0.0004));
    float3 lights = 0;
    [loop] for (int i = 0; i < 5; ++i) {
        float scale = 1.7 + 0.75 * i;
        float2 p = turned(d, 0.5 * i) * scale + float2(i * 4.7 + 0.10 * time, i * 2.9 - 0.07 * time * (i + 1));
        float3 k = rnd3(floor(p) + i * 43);
        float r = 0.20 + 0.16 * k.x, far = length(frac(p) - 0.5 - (k.xy - 0.5) * 0.24);
        float disc = smoothstep(r, r - 0.035, far) * (0.55 + 0.45 * smoothstep(0.55 * r, r, far));
        float glimmer = 0.25 + 0.75 * pow(saturate(0.5 + 0.5 * sin(time * (1.4 + 1.8 * k.y) + k.z * 6.28)), 3);
        float3 tint = k.z < 0.45 ? float3(1, 0.72, 0.34) : k.z < 0.7 ? float3(1, 0.45, 0.62) : k.z < 0.88 ? float3(0.50, 0.70, 1) : float3(1, 0.95, 0.85);
        lights += tint * disc * glimmer * step(0.30, k.y) * (0.60 + 0.85 * flash);
    }
    o = screened(soft, lights * amount);
    o = screened(o, float3(1, 0.86, 0.66) * 0.30 * flash * amount);
)hlsl"
R"hlsl(
#elif EFFECT == 9  // aged film grain: brown, faded and unsteady, with fine grain, hairs, stains and a light leak
    float beat = tick(12);
    s = mirrored(uv + (rnd3(float2(beat, 71)).xy - 0.5) * float2(0.004, 0.008) * amount);
    c = plain(s);
    float3 film = lerp(luma(c), c, 0.30) * float3(1.08, 0.95, 0.72) * 0.84 + float3(0.10, 0.07, 0.04);
    film *= 1 + (rnd(float2(beat, 8)) - 0.5) * 0.12;
    film += (0.5 * rnd(floor(d * 720) + beat * float2(2.31, 1.17)) + 0.5 * noise(d * 330 + beat * float2(9.1, 14.7)) - 0.5) * 0.36;
    film += (clouds(d * 1.7 + tick(3) * float2(3.7, 1.9)) - 0.5) * 0.22;
    [loop] for (int i = 0; i < 5; ++i) {           // hairs
        float3 k = rnd3(float2(tick(5), i * 9 + 3));
        float2 gap = turned(d - (rnd3(float2(tick(5), i * 5 + 60)).xy - 0.5) * float2(aspect, 1), k.z * 6.28);
        gap.y += 0.03 * sin(gap.x * 22 + k.x * 9);
        film -= 0.45 * step(0.4, k.y) * thread(gap.y, 0.0016) * smoothstep(0.07, 0.05, abs(gap.x));
    }
    float leak = smoothstep(0.42, 0, uv.x + 0.30 * noise(float2(time * 1.3, uv.y * 2)));
    film = screened(film, float3(0.90, 0.36, 0.08) * leak * (0.45 + 0.35 * noise(float2(time * 2, 5))));
    o = lerp(c, film * (1 - 0.60 * corners(uv)), amount);

#elif EFFECT == 10  // prism ring expand: rings of thick glass grow from the middle and split the light
    float far = length(d) + 1e-5, reach = 0.5 * length(float2(aspect, 1)), bend = 0, shine = 0;
    float3 tint = 0;
    [loop] for (int i = 0; i < 2; ++i) {
        float go = frac(time / 2.5 + 0.5 * i), x = (far - go * (reach + 0.30)) / (0.07 + 0.07 * go);
        float lens = exp(-x * x) * smoothstep(0, 0.12, go);
        bend += x * lens;
        shine += exp(-pow((x + 0.9) * 5, 2)) * smoothstep(0, 0.12, go);
        tint += rainbow(0.42 - 0.30 * x) * lens;
    }
    float4 sum = 0;
    float3 weight = 0;
    [loop] for (int k = 0; k < 12; ++k) {
        float3 w = rainbow(k / 14.0);
        float4 p = mirrored(back(d - d / far * bend * amount * (0.10 + 0.012 * k)));
        sum += p * float4(w, 1.0 / 12);
        weight += w;
    }
    s = float4(sum.rgb / weight, sum.a);
    o = screened(plain(s), (0.42 * tint + 0.45 * shine) * amount);

#elif EFFECT == 11  // cube pop: the picture on all sides of a cube that jumps round, a quarter turn at a time
    float beat = time / 1.25, go = frac(beat), after = max(go - 0.5, 0);
    float angle = (floor(beat) + ease(go / 0.55)) * PI2 / 4 + 0.62;
    float size = min(aspect, 1) * lerp(0.19, 0.28, amount);
    size *= 1 + 0.26 * sin(saturate(go / 0.55) * PI2 / 2) - 0.10 * sin(after * 26) * exp(-after * 9);
    float hop = 0.03 * sin(saturate(go / 0.55) * PI2 / 2);
    float4 block = 0;
    [loop] for (int k = 0; k < 4; ++k) block += 0.25 * cube(d + float2(0, hop) + (float2(k % 2, k / 2) - 0.5) * 0.5 * misc.w, size, angle);
    float4 below = backdrop(d);
    below.rgb *= 1 - 0.6 * exp(-pow(length((d - float2(0, 1.35 * size)) * float2(1, 3)) / (1.3 * size), 2));      // its shadow
    return lerp(s, onto(below, block), ease(amount * 4));

#elif EFFECT == 12  // phone 3x: three phones play the picture side by side
    float h = min(0.86, aspect / 1.15) * lerp(0.80, 1.06, amount), apart = min(0.53 * h, 0.5 * aspect - 0.27 * h);  // closer together if upright
    float4 shown = backdrop(d);
    [loop] for (int i = 0; i < 3; ++i) {
        int side = i == 2 ? 0 : i * 2 - 1;                                                                          // the middle one in front
        float enter = exp(-max(time - 0.12 * i, 0) * 5);
        float2 p = d - float2(side * apart, 0.022 * sin(time * PI2 / 2.5 + side * 1.6) + 1.3 * enter + 0.02 * abs(side));
        p = turned(p, -side * (0.10 + 0.03 * sin(time * PI2 / 2.5 + 1)));
        shown = onto(shown, phone(p, h * (side ? 0.86 : 1), 1.10 + 0.10 * sin(time * PI2 / 2.5 + side * 2)));
    }
    return lerp(s, shown, ease(amount * 4));

#elif EFFECT == 13  // digital screen: large glowing pixels, a bar of light that runs down and blocks that slip
    static const float ROWS = 72;
    float2 cells = float2(round(ROWS * aspect), ROWS), q = uv;
    float block = rnd(float2(floor(uv.y * 12), tick(5)));
    q.x += step(0.88, block) * (block - 0.94) * 0.9 * amount;
    float2 id = floor(q * cells), wide = cells * misc.zw, from = q * cells - 0.5 * wide, to = from + wide;
    float4 led = small((id + 0.5) / cells, 1 / ROWS);
    // How much of this pixel the lamps fill, with dark gaps between them; exact at any size, so there are no patterns.
    float2 filled = (floor(to) - floor(from)) * 0.84 + clamp(frac(to) - 0.08, 0, 0.84) - clamp(frac(from) - 0.08, 0, 0.84);
    float dotted = filled.x * filled.y / (wide.x * wide.y);
    float3 lamp = plain(led);
    lamp = lerp(lamp, floor(lamp * 6 + 0.5) / 6, 0.6) * float3(0.86, 1.05, 1.16) * 1.32;
    float bar = frac(uv.y - time / 2.5);
    lamp *= 0.86 + 0.24 * rnd(id + tick(8)) + 0.55 * smoothstep(0.80, 1, bar);
    lamp = saturate(lamp + float3(0.01, 0.05, 0.08)) * dotted;
    s = lerp(s, led, amount);
    o = lerp(c, lamp * (1 - 0.35 * corners(uv)), amount);
)hlsl"
R"hlsl(
#elif EFFECT == 14  // heart pattern: rows of hearts all over the picture that beat in waves
    float2 p = d * 5.5 + float2(0, time * 0.4);
    p.x += 0.5 * fmod(abs(floor(p.y)), 2);
    float2 id = floor(p), f = frac(p) - 0.5;
    float wave = 0.5 + 0.5 * sin(time * PI2 / 1.25 - length(id - float2(0, time * 0.4)) * 0.9);
    float size = 0.50 + 0.22 * wave, kind = rnd(id + 5);
    f = turned(f, 0.22 * sin(time * PI2 / 2.5 + kind * 6)) / size;
    float edge = max(0.03, 1.2 * misc.w * 5.5 / size), h = heart(float2(f.x, 0.52 - f.y));
    float inside = smoothstep(edge, -edge, h), rim = smoothstep(edge, 0, abs(h) - 0.045);
    float3 tint = kind < 0.4 ? float3(1, 0.30, 0.50) : kind < 0.75 ? float3(1, 0.62, 0.76) : float3(1, 0.95, 0.96);
    o = lerp(c, screened(c, float3(0.20, 0.03, 0.10)), 0.6 * amount);
    o = lerp(o, tint, amount * saturate(inside * (0.35 + 0.35 * wave) + rim * 0.9));

#elif EFFECT == 15  // heart zoom: hearts open in the middle one after another, each with the picture coming closer
    float beat = time * 2 / 2.5, go = frac(beat);
    float reach = 0.5 * length(float2(aspect, 1));
    [loop] for (int i = 0; i < 4; ++i) {           // the largest first; it is past the edges by the time it goes away
        float age = (3 - i + go) / 3, kind = fmod(floor(beat) + i, 2);
        float size = reach * 4.5 * pow(saturate(age), 2.4) * (i == 0 ? 100 : 1) + 1e-4;
        float zoom = 1 + 0.55 * amount * saturate(1.3333 - age);
        float h = heart(float2(d.x, 0.52 * size - d.y) / size) * size;
        float4 look = mirrored(back(d / zoom));
        float3 l = plain(look);
        l = lerp(l, luma(l) * float3(1.15, 0.62, 0.78) + float3(0.12, 0, 0.05), kind * 0.75 * amount);
        l = screened(l, float3(1, 0.30, 0.55) * amount * (0.9 * exp(-abs(h) * 28) + smoothstep(0.010, 0.004, abs(h))));
        float in1 = i == 0 ? 1 : cover(h), glow = i == 0 ? 0 : 0.7 * amount * exp(-max(h, 0) * 18) * ease(age * 6);
        o = lerp(screened(o, float3(1, 0.30, 0.55) * glow), l, in1);
        s.a = lerp(s.a, look.a, in1);
    }

#elif EFFECT == 16  // beast morph: the picture swells and bristles, eyes light up and claws tear through it
    float t = frac(time / 2.5), change = smoothstep(0.08, 0.40, t) * smoothstep(1, 0.78, t);
    float grow = change * amount, far = length(d), way = atan2(d.y, d.x);
    float snarl = 0.012 * sin(time * 38) * grow;
    float2 q = d * (1 - 0.42 * grow * exp(-far * far * 7)) * float2(1 + 0.16 * grow * sin(d.y * 7 + 1), 1);
    q.y -= 0.07 * grow * abs(d.x) * 2 + snarl;
    q *= 1 + 0.16 * grow * (noise(float2(way * 14, far * 3 - time * 2)) - 0.5) * smoothstep(0.10, 0.5, far) * 2;  // bristling fur
    s = mirrored(back(q));
    c = plain(s);
    float3 dark = lerp(luma(c), c, 0.35);
    dark = saturate((dark - 0.42) * 1.6 + 0.36) * float3(1.12, 0.74, 0.60);
    dark *= 1 - 0.75 * smoothstep(0.25, 0.75, far + 0.12 * noise(float2(way * 9, time * 3)));
    o = lerp(c, dark, saturate(grow * 1.5));
    float2 e = turned(float2(abs(d.x) - 0.15, d.y + 0.10), -0.35);
    float lid = length(e * float2(1, 2.4 / max(change, 0.05))) - 0.062, slit = abs(e.x) - 0.011 * (1 - saturate(abs(e.y) / 0.03));
    float3 iris = lerp(float3(1, 0.85, 0.15), float3(1, 0.30, 0.02), saturate(length(e) / 0.06)) * smoothstep(-0.003, 0.004, slit);
    o = screened(o, float3(1, 0.42, 0.05) * 0.75 * exp(-max(lid, 0) * 22) * saturate(grow * 1.5));
    o = lerp(o, iris, cover(lid) * saturate(grow * 2.5));
    [loop] for (int i = -1; i <= 1; ++i) {
        float2 p = turned(d, 0.45) - float2(i * 0.13 + 0.05 * sin(d.y * 4), 0.04 * i);
        float cut = saturate((t - 0.42 - 0.02 * i) * 9), length1 = 0.42 - 0.05 * abs(i);
        float wide = 0.017 * sqrt(saturate(1 - pow(p.y / length1, 2))) * step(p.y, lerp(-length1, length1, cut)) * saturate(grow * 2) + 1e-4;
        float gap = abs(p.x + 0.006 * (noise(float2(p.y * 40, i)) - 0.5)) - wide;
        float seen = saturate(wide * 200 - 0.03);
        o = screened(o, float3(1, 0.12, 0.03) * 0.8 * exp(-max(gap, 0) * 60) * seen);
        o = lerp(o, float3(0.10, 0, 0.01), cover(gap) * seen);
    }

#elif EFFECT == 17  // circle shock: a blow in the middle throws rings of the picture round, and they swing back
    float go = frac(time / 1.25) * 1.25, far = length(d), ring = floor(far / 0.085), f = frac(far / 0.085);
    float late = max(go - ring * 0.035, 0), swing = exp(-late * 4.2) * sin(late * 15) * (fmod(ring, 2) ? -1 : 1);
    float front = go * 1.7, x = (far - front) / 0.09, hit = exp(-x * x) * exp(-go * 2.2);
    float2 q = turned(d, 0.75 * swing * amount) * (1 - 0.35 * hit * amount);
    s = mirrored(back(q));
    float edge = smoothstep(0.10, 0, min(f, 1 - f)) * saturate(abs(swing) * 2.5);
    return float4(saturate(s.rgb * (1 - 0.45 * edge * amount) + hit * 0.40 * amount * s.a), s.a);

#elif EFFECT == 18  // lens flash: the sun wanders past and flares up in the lens
    float t = frac(time / 2.5), flash = exp(-pow((t - 0.45) / 0.13, 2)), power = amount * (0.70 + 0.60 * flash) * smoothstep(0, 0.12, t) * smoothstep(1, 0.88, t);
    float2 sun = float2(lerp(-0.42, 0.40, ease(t)) * aspect, -0.24 + 0.05 * sin(t * 5)), gap = d - sun;
    float far = length(gap), way = atan2(gap.y, gap.x);
    float rays = pow(saturate(0.5 + 0.5 * sin(way * 6 + 0.4)), 24) + 0.6 * pow(saturate(0.5 + 0.5 * sin(way * 9 + time)), 18);
    float3 light = float3(1, 0.88, 0.66) * (1.1 * exp(-far * 9) + 0.40 * exp(-far * 2.6) + 0.75 * rays * exp(-far * 5.5));
    light += float3(0.45, 0.68, 1) * 0.9 * exp(-abs(gap.y) * 85) * exp(-abs(gap.x) * 2.1);
    light += rainbow(far * 3.4 - 0.45) * 0.16 * exp(-pow((far - 0.33) / 0.045, 2));
    [loop] for (int i = 0; i < 7; ++i) {           // reflections between the glasses, on the line through the middle
        float3 k = rnd3(float2(i, 17));
        float r = 0.025 + 0.085 * k.x, g = length(d + sun * (i * 0.38 - 0.55));
        light += lerp(float3(1, 0.75, 0.45), rainbow(k.y), 0.55) * smoothstep(r, r - 0.012, g) * (0.10 + 0.22 * smoothstep(0.6 * r, r, g));
    }
    o = screened(c * (1 - 0.16 * amount), light * power);
)hlsl"
R"hlsl(
#elif EFFECT == 19  // polaroid fan: a hand of instant photos opens and closes
    float w = min(0.52, aspect * 0.34) * lerp(0.80, 1.08, amount);
    float open = (0.72 + 0.28 * sin(time * PI2 / 2.5 - 0.6)) * (1 - exp(-time * 4));
    float4 shown = backdrop(d);
    [loop] for (int i = 0; i < 5; ++i) {
        float2 p = turned(d - float2(0, 0.05 + 1.7 * w), -(i - 2) * 0.27 * open) + float2(0, 1.7 * w + 0.03 * w * i);
        shown = onto(shown, polaroid(p, w, 1 + 0.16 * (4 - i)));
    }
    return lerp(s, shown, ease(amount * 4));

#elif EFFECT == 20  // mushroom: toadstools shoot up along the bottom, spores rise, and the colours start to swim
    float2 q = uv + amount * 0.016 * float2(sin(uv.y * 11 + time * 2.5), cos(uv.x * 9 + time * 2.1));
    s = mirrored(q);
    c = plain(s);
    float3 swim = lerp(luma(c), c, 1.25) + 0.24 * (rainbow(0.6 * luma(c) + 0.35 * clouds(d * 2 + time * 0.25) + time / 5) - 0.5);
    o = lerp(c, swim, amount);
    float fit = min(1, 0.4 + 0.45 * aspect);       // smaller where there is less room beside each other
    [loop] for (int i = 0; i < 9; ++i) {
        float3 k = rnd3(float2(i * 3 + 1, 23));
        float up = 1 - exp(-max(time - 0.10 * k.z, 0) * 5) * cos(max(time - 0.10 * k.z, 0) * 9);                   // with a bounce
        float tall = (0.15 + 0.19 * k.x) * fit * up * saturate(amount * 2.5) + 1e-3, wide = (0.075 + 0.05 * k.y) * fit * saturate(tall / 0.12);
        wide *= 1 + 0.06 * sin(time * 5 + k.z * 6);
        float2 p = d - float2(((fmod(i * 4, 9) + 0.5 + 0.5 * (k.y - 0.5)) / 9 - 0.5) * aspect, 0.52);
        p.y = -p.y;
        p.x -= 0.22 * p.y * sin(time * 2.2 + k.x * 6) * (p.y + 0.1) * 3;
        float stem = max(abs(p.x) - wide * (0.20 + 0.10 * pow(saturate(1 - p.y / tall), 2)), p.y - tall);
        float2 e = float2(p.x, p.y - tall) / float2(wide, wide * 0.85);
        float cap = max((length(e) - 1) * wide * 0.85, -(e.y + 0.10 * (1 - e.x * e.x)) * wide * 0.85);
        float3 skin = k.z < 0.4 ? float3(0.90, 0.13, 0.16) : k.z < 0.7 ? float3(0.62, 0.22, 0.86) : float3(0.08, 0.66, 0.74);
        float dots = 0;
        [unroll] for (int j = 0; j < 5; ++j) dots = max(dots, smoothstep(0.04, -0.04, length((e - float2((j - 2) * 0.40, 0.24 + 0.42 * (j % 2) + 0.12 * (j == 2))) * float2(1 + 0.18 * abs(j - 2), 1)) - 0.13));
        skin = lerp(skin * (0.62 + 0.50 * saturate(e.y + 0.25 - 0.3 * e.x)), float3(1, 0.97, 0.90), dots);
        o = screened(o, skin * 0.50 * amount * exp(-max(cap, 0) * 20) * saturate(tall * 8));
        o = lerp(o, float3(0.95, 0.89, 0.76) * (0.72 + 0.9 * p.x / wide) * (1 - 0.4 * smoothstep(tall - 0.05, tall, p.y)), cover(stem));
        o = lerp(o, skin, cover(cap));
    }
    [loop] for (int l = 0; l < 3; ++l) {           // spores
        float2 p = d * (5 + 2 * l) + float2(0.4 * sin(time + l), time * (0.9 + 0.3 * l) + l * 5.1);
        float3 k = rnd3(floor(p) + l * 19);
        float far = length(frac(p) - 0.5 - (k.xy - 0.5) * 0.6) / (5 + 2 * l);
        o = screened(o, lerp(float3(1, 0.85, 0.45), float3(0.5, 1, 0.85), k.y) * amount * step(0.45, k.z) * (spot(far, 0.0045) + 0.35 * spot(far, 0.015)));
    }

#elif EFFECT == 21  // portrait melt: the picture runs down like wax, and pulls itself together again
    float t = frac(time / 2.5), melt = amount * smoothstep(0.04, 0.72, t) * smoothstep(1, 0.86, t);
    float2 q = uv;
    q.x += 0.030 * melt * sin(uv.y * 9 + time * 1.5) * uv.y;
    float x = q.x * aspect, px = 0.004;
    float run = pow(noise(float2(x * 7, 2)), 1.5) + 0.45 * noise(float2(x * 19, 5)), next = pow(noise(float2((x + px) * 7, 2)), 1.5) + 0.45 * noise(float2((x + px) * 19, 5));
    float slide = melt * 1.9 * run * smoothstep(0.02, 0.75, uv.y + 0.25 * melt);
    q.y = uv.y / (1 + slide) - 0.05 * melt * run * uv.y;
    s = mirrored(q);
    c = plain(s);
    float slope = (next - run) / px * melt * uv.y;
    o = c * (1 - 0.055 * clamp(slope, -5, 5)) + 0.30 * smoothstep(1.2, 4, -slope) * melt;                           // round and wet

#elif EFFECT == 22  // parallax shake: what is in the middle jumps out in front of the rest
    float beat = time * 1.6, go = frac(beat), kick = exp(-go * 4.5);
    float turn = rnd(float2(floor(beat), 12)) * 6.28;
    float2 move = (float2(cos(turn), 0.6 * sin(turn)) * 0.15 * kick * cos(go * 20) + wiggle(time * 1.2).xy * 0.7) * amount;
    float2 q = d;
    [loop] for (int k = 0; k < 4; ++k) {
        float near1 = smoothstep(0.62, 0.12, length(q * float2(1 / max(aspect * 0.75, 0.6), 1))) + 0.35 * (luma(small(back(q), 0.05).rgb) - 0.5);
        q = d / (1 + amount * (0.10 + (0.14 + 0.30 * kick) * near1)) - move * (near1 * 1.8 - 0.7);
    }
    float2 split = move * 0.10;
    float4 r = mirrored(back(q + split)), g = mirrored(back(q)), b = mirrored(back(q - split));
    return float4(r.r, g.g, b.b, max(g.a, max(r.a, b.a)));

#elif EFFECT == 23  // static copy: the middle of the picture again on both sides, full of static and never quite still
    bool upright = aspect < 1;                     // then above and below
    float reach = upright ? 1 : aspect, along = (upright ? d.y : d.x) / reach * 3, beat = tick(7);
    float side = clamp(floor(along + 0.5), -1, 1), on = abs(side) * ease(amount * 3);
    float3 k = rnd3(float2(beat, side + 5));
    float jump = step(0.55, k.x) * (k.y - 0.5), roll = 0.02 * sin(time * PI2 / 2.5 + side);
    float2 step1 = upright ? float2(0, side / 3) : float2(side / 3 * aspect, 0), across = upright ? float2(1, 0) : float2(0, 1);
    float2 q = d - step1 + across * (0.22 * jump + roll) * amount;
    float tear = step(0.80, rnd(float2(floor(d.y * 22), beat + side))) * (k.z - 0.5) * 0.10 * amount;
    q.x += tear;
    float4 copy = mirrored(back(q));
    float3 l = plain(copy);
    float hiss = 0.6 * rnd(floor(d * float2(260, 380)) + tick(24) * float2(3.1, 1.7)) + 0.4 * noise(d * float2(60, 210) + tick(24) * float2(7.3, 2.9)) - 0.5;
    l = lerp(luma(l), l, 0.45) * (side < 0 ? float3(0.82, 1.06, 1.12) : float3(1.10, 0.90, 1.02));
    l = l * (0.92 - 0.22 * scanlines(uv.y, 160)) + hiss * amount;
    float seam = smoothstep(0.02, 0.008, abs(abs(along) - 0.5));
    float bar = smoothstep(0.07, 0, abs(uv.y - frac(time * 0.4) * 1.2 + 0.1));
    o = lerp(c, l, on) * (1 - 0.8 * seam * ease(amount * 3)) + hiss * amount * (0.10 + 0.55 * bar);
    s.a = lerp(s.a, copy.a, on);

#elif EFFECT == 24  // gold dust fade: the picture sinks into gold and dust, and comes back out of it
    float t = frac(time / 2.5), fade = (0.5 - 0.5 * cos(t * PI2)) * amount;
    float edge = ease((fade * 1.7 - 0.35) + 0.9 * (clouds(d * 3 + 4) - 0.5) + 0.25);
    float3 gold = pow(saturate(luma(c)), 1.3) * float3(1.05, 0.72, 0.30) * 0.75 + float3(0.05, 0.03, 0.01);
    o = lerp(c, gold, edge * saturate(fade * 1.4));
    [loop] for (int i = 0; i < 6; ++i) {
        float scale = 5 + 3.2 * i;
        float2 p = turned(d, 0.35 * i) * scale + float2(-time * (0.5 + 0.1 * i), time * (0.6 + 0.16 * i)) + i * 6.7 + 0.35 * sin(d.yx * 6 + time + i);
        float3 k = rnd3(floor(p) + i * 37);
        float far = length(frac(p) - 0.5 - (k.xy - 0.5) * 0.7) / scale;
        float glint = pow(saturate(0.5 + 0.5 * sin(time * (3 + 4 * k.x) + k.y * 6.28)), 3) + 0.25;
        float3 tint = lerp(float3(1, 0.70, 0.24), float3(1, 0.92, 0.62), k.y);
        o = screened(o, tint * glint * step(0.35, k.z) * (0.45 * amount + 0.75 * fade) * (1.5 * spot(far, 0.0040 + 0.003 * k.x) + 0.38 * spot(far, 0.016)));
    }
)hlsl"
R"hlsl(
#elif EFFECT == 25  // laser grid scan: a beam runs up and down and draws a neon net over the shapes in the picture
    float t = abs(frac(time / 2.5) * 2 - 1), beam = lerp(-0.08, 1.08, ease(t)), gap = uv.y - beam;
    float rise = luma(small(uv, 0.03).rgb);
    float2 p = (d + float2(0, (rise - 0.5) * 0.09)) * 13;
    float2 near1 = abs(frac(p) - 0.5) / 13;                                                                      // to the middle of a cell
    near1 = 0.5 / 13 - near1;
    float net = thread(near1.x, 0.0016) + thread(near1.y, 0.0016), halo = thread(near1.x, 0.008) + thread(near1.y, 0.008);
    float lit = 0.30 + 0.90 * exp(-abs(gap) * 5);
    float3 tint = lerp(float3(0.10, 0.95, 1), float3(1, 0.15, 0.85), saturate(uv.y + 0.25 * sin(time * 2 + uv.x * 3)));
    float3 dim = lerp(c, luma(c) * float3(0.55, 0.62, 1.05), 0.55) * 0.62;
    o = lerp(c, dim, amount);
    o = screened(o, tint * amount * lit * (0.95 * net + 0.28 * halo));
    o = screened(o, float3(0.55, 1, 0.95) * amount * (thread(gap, 0.004) + 0.45 * exp(-abs(gap) * 26)));

#elif EFFECT == 26  // rgb shift wrap: the colours slide out of the picture on one side and in again on the other
    float beat = time / 1.25, go = frac(beat), out1 = pow(sin(saturate(go / 0.86) * PI2 / 2), 2) * amount;
    float across = fmod(floor(beat), 2);
    float2 way = lerp(float2(0.55, 0), float2(0.12, 0.42), across) * out1;
    way.x += 0.010 * amount;
    float2 slice = float2((rnd(float2(floor(uv.y * 14), floor(beat))) - 0.5) * 0.10 * out1, 0);
    float4 r = at(frac(uv + way + slice)), g = at(frac(uv - 0.10 * way.yx)), b = at(frac(uv - way + slice));
    return float4(r.r, g.g, b.b, max(g.a, max(r.a, b.a)));

#elif EFFECT == 27  // scribble over: a restless hand draws the outlines and crosses out what is between them
    float beat = tick(8), t = frac(time / 2.5);
    float2 hand = 0.006 * (float2(noise(d * 13 + beat * 3.7), noise(d * 13 + beat * 5.3 + 40)) - 0.5);
    float2 q = uv + hand * 2;
    static const float R = 0.0035;
    float2 dx = float2(R / aspect, 0), dy = float2(0, R);
    float2 slope = float2(luma(small(q + dx, R).rgb) - luma(small(q - dx, R).rgb), luma(small(q + dy, R).rgb) - luma(small(q - dy, R).rgb));
    float outline = smoothstep(0.07, 0.24, length(slope));
    o = lerp(c, lerp(luma(c), c, 0.55) * 0.66, amount);
    [loop] for (int i = 0; i < 4; ++i) {
        float3 k = rnd3(float2(i, 51));
        float2 p = turned(d - float2((i - 1.5) * 0.24 * aspect, 0.26 * (k.x - 0.5) + 0.16 * (i % 2 ? 1 : -1)), 0.35 + 0.5 * (k.y - 0.5)) + hand * 2.2;
        float wide = 0.17 * min(aspect, 1.2) + 0.05 * k.z, high = 0.10 + 0.05 * k.x, turns = 26;
        float zig = (abs(frac(p.x * turns / 2) * 2 - 1) * 2 - 1) * high * (0.75 + 0.5 * noise(float2(p.x * turns, i)));
        float gap = abs(p.y - zig) / sqrt(1 + pow(2 * high * turns, 2));
        float from = lerp(-wide, wide, ease((t - 0.84) * 8)), to = lerp(-wide, wide, saturate((t - 0.10 * i) * 2.6));
        float ink = smoothstep(0.0042 + misc.w, 0.0030, gap) * step(from, p.x) * step(p.x, to) * step(abs(p.x), wide) * (0.78 + 0.22 * noise(d * 160));
        float3 tint = i == 0 ? float3(1, 0.86, 0.15) : i == 1 ? float3(1, 0.30, 0.45) : i == 2 ? float3(0.25, 0.85, 1) : float3(0.55, 1, 0.40);
        o = lerp(o, tint, ink * saturate(amount * 1.2));
    }
    o = lerp(o, 1, outline * amount);

#elif EFFECT == 28  // lens orbs: balls of glass float past with the picture upside down in them
    o = screened(c * (1 - 0.12 * amount), 0);
    [loop] for (int i = 0; i < 8; ++i) {
        float3 k = rnd3(float2(i * 5, 77));
        float r = (0.075 + 0.105 * k.x) * saturate(amount * 1.6) * min(1, aspect);
        float2 mid = float2(((i + 0.5) / 8 - 0.5) * aspect * 1.05, frac(fmod(i * 3, 8) / 8 + 0.2 * k.z - time * (0.05 + 0.08 * k.y)) * 1.5 - 0.75);
        mid += 0.05 * float2(sin(time * 1.7 + k.y * 6), 0);
        float2 n = (d - mid) / max(r, 1e-3);
        float far = length(n), gap = (far - 1) * r;
        float3 tint = lerp(1, rainbow(k.z), 0.35);
        o = screened(o, tint * 0.35 * amount * exp(-max(gap, 0) * 16));
        if (far < 1.1 && r > 0.002) {
            float bulge = sqrt(saturate(1 - far * far));
            float4 look = small(1 - abs(1 - fmod(abs(back(mid - n * r * (0.6 + 1.7 * (1 - bulge)))), 2)), misc.w * 2);
            float3 ball = plain(look) * lerp(1, tint, 0.45) * (0.72 + 0.45 * bulge);
            ball += tint * 0.75 * pow(saturate(far), 7) + 0.85 * smoothstep(0.24, 0.10, length((n - float2(-0.42, -0.48)) * float2(1, 1.25)));
            ball += rainbow(far * 2.5 + k.x) * 0.22 * smoothstep(0.70, 0.95, far);
            o = lerp(o, saturate(ball), cover(gap));
        }
    }

#elif EFFECT == 29  // snow bokeh glow: a cold shine, small flakes and large ones out of focus
    float3 soft = plain(blurred(uv, 0.045));
    float3 cold = lerp(c, luma(c) * float3(0.86, 1.0, 1.22), 0.40);
    o = lerp(c, screened(cold * 0.88, soft * soft * float3(0.34, 0.42, 0.56)), amount);
    [loop] for (int i = 0; i < 7; ++i) {
        bool large = i >= 4;
        float scale = large ? 5.2 - 0.9 * (i - 4) : 15 - 2.6 * i;
        float2 p = d * scale + float2(0.55 * sin(time * 0.9 + i * 1.9) + i * 3.3, -time * (large ? 0.8 + 0.2 * (i - 4) : 3.4 - 0.4 * i) + i * 8.1);
        float3 k = rnd3(floor(p) + i * 29);
        float2 f = frac(p) - 0.5 - (k.xy - 0.5) * (large ? 0.30 : 0.6);
        float far = length(f);
        if (large) {
            float r = 0.18 + 0.15 * k.x, disc = smoothstep(r, r - 0.05, far) * (0.42 + 0.58 * smoothstep(0.5 * r, r, far));
            o = screened(o, lerp(float3(0.62, 0.80, 1), float3(1, 0.93, 0.80), step(0.72, k.y)) * disc * step(0.42, k.z) * amount * (0.42 + 0.22 * sin(time * 2.4 + k.y * 6.28)));
        } else {
            o = lerp(o, 1, saturate(1.5 * spot(far / scale, 0.0035 + 0.0012 * i)) * step(0.30, k.z) * amount);
        }
    }
)hlsl"
R"hlsl(
#elif EFFECT == 30  // roadtrip grunge: a worn print from the glove compartment, on a bumpy road
    float beat = tick(6), bump = exp(-frac(time * 1.6) * 7) * (rnd(float2(floor(time * 1.6), 9)) - 0.3);
    s = mirrored(uv + float2(0.002 * (rnd(float2(beat, 3)) - 0.5), 0.020 * bump) * amount);
    c = plain(s);
    float3 print = lerp(luma(c), c, 0.68);
    print = lerp(float3(0.13, 0.12, 0.17), float3(1.0, 0.92, 0.74), saturate((print - 0.5) * 1.18 + 0.5));
    float2 place = d + rnd3(float2(tick(3), 2)).xy * 9;
    float dirt = smoothstep(0.60, 0.74, clouds(place * 5)) * noise(place * 90), wear = smoothstep(0.66, 0.70, clouds(place * 9 + 30));
    print = lerp(print, print * 0.35, dirt * 0.85);
    print = lerp(print, float3(0.93, 0.88, 0.76), wear * 0.55);
    float crease = thread(d.x * 0.96 + 0.25 * d.y - 0.22 * aspect + 0.004 * noise(d * 30), 0.0022) + thread(d.y + 0.05 * d.x + 0.17 + 0.004 * noise(d * 34), 0.0022);
    print += 0.45 * crease * (0.4 + 0.6 * noise(d * 40));
    float slow = time / 2.5;
    float leak = exp(-pow((uv.x - 1.15 + 0.32 * sin(slow * PI2) + 0.25 * uv.y) / 0.24, 2));
    print = screened(print, float3(1, 0.42, 0.10) * leak * 0.85);
    print += (rnd(floor(d * 520) + beat * float2(1.3, 2.9)) - 0.5) * 0.16;
    float rough = 0.022 + 0.030 * clouds(d * 9 + 3) + 0.012 * noise(d * 60);
    print = lerp(float3(0.07, 0.06, 0.05), print, smoothstep(-0.004, 0.006, -outside(d) - rough));
    o = lerp(c, print * (1 - 0.25 * corners(uv)), amount);

#elif EFFECT == 31  // stained glass glow: pieces of coloured glass in lead, with light wandering behind them
    static const float SCALE = 11;
    float2 p = d * SCALE, id = floor(p), f = frac(p), best = 0, own = 0;
    float nearest = 9, edge = 9;
    [loop] for (int i = 0; i < 9; ++i) {
        float2 g = float2(i % 3, i / 3) - 1, r = g + 0.1 + 0.8 * rnd3(id + g + 50).xy - f;
        if (dot(r, r) < nearest) { nearest = dot(r, r); best = r; own = g; }
    }
    [loop] for (int j = 0; j < 25; ++j) {
        float2 g = own + float2(j % 5, j / 5) - 2, r = g + 0.1 + 0.8 * rnd3(id + g + 50).xy - f;
        if (dot(r - best, r - best) > 1e-4) edge = min(edge, dot(0.5 * (best + r), normalize(r - best)));
    }
    float3 k = rnd3(id + own + 80);
    float3 pane = plain(small(saturate(back((p + best) / SCALE)), 0.06));
    pane = lerp(luma(pane), pane, 1.75) + 0.16 * (rainbow(k.x) - 0.4);
    pane = lerp(pane, plain(small(uv, 0.008)), 0.25);
    float light = exp(-pow((dot(d, float2(0.8, 0.6)) - (frac(time / 2.5) * 2 - 1) * (0.55 * aspect + 0.45)) / 0.22, 2));
    pane *= 0.86 + 0.16 * sin(time * PI2 / 2.5 + k.y * 6.28) + 0.42 * light + 0.10 * noise(d * 45);
    pane = screened(pane, float3(1, 0.85, 0.55) * 0.16 * light);
    float lead = smoothstep(-1, 1, (edge - 0.06) / max(0.014, 0.6 * misc.w * SCALE));
    float3 metal = 0.07 + 0.16 * smoothstep(0.03, 0, edge);
    o = lerp(c, lerp(metal, saturate(pane), lead), ease(amount * 1.1));

#elif EFFECT == 32  // polaroid sway: an instant photo hangs on a string and swings
    float w = min(0.66, aspect * 0.62) * lerp(0.80, 1.06, amount), hang = max(0.065, 0.42 - 0.6 * w);  // the string is lower for a small one
    float angle = 0.17 * sin(time * PI2 / 2.5) + 0.10 * exp(-time * 2) * sin(time * 9);
    float2 nail = float2(0, hang - 0.64), p = turned(d - nail, angle) - float2(0, 0.17 + 0.6 * w);
    float4 shown = backdrop(d);
    float line1 = d.y + 0.46 - hang + 0.05 * pow(d.x / aspect * 2, 2) - 0.012 * cos(time * PI2 / 2.5);
    float rope = cover(abs(line1) - 0.0035);
    shown = onto(shown, float4(float3(0.80, 0.70, 0.52) * rope, rope));
    shown = onto(shown, polaroid(p, w, 1.06));
    float2 peg = p + float2(0, 0.60 * w);
    float wood = cover(box(peg, float2(0.016, 0.050), 0.005));
    float3 grain1 = float3(0.80, 0.58, 0.34) * (0.85 + 0.25 * noise(peg * float2(400, 30))) * (1 - 0.5 * smoothstep(0.004, 0.002, abs(peg.y + 0.006)));
    shown = onto(shown, float4(grain1 * wood, wood));
    return lerp(s, shown, ease(amount * 4));

#elif EFFECT == 33  // pink glow burst: rays, a ring and sparks shoot out of the middle
    float go = frac(time / 1.25), burst = exp(-go * 3) * smoothstep(0, 0.10, go), far = length(d), way = atan2(d.y, d.x) / PI2;
    float3 soft = plain(blurred(uv, 0.05));
    o = lerp(c, lerp(luma(c), c, 0.75) * float3(1.04, 0.82, 0.98), amount);
    o = screened(o, soft * float3(0.62, 0.16, 0.42) * amount * (0.55 + 0.75 * burst));
    float2 round1 = float2(cos(way * PI2), sin(way * PI2));                                                       // no seam behind it
    float rays = pow(noise(round1 * 7 + floor(time / 1.25) * 5), 2.2) + 0.6 * pow(noise(round1 * 17 + 9), 3);
    float reach = 0.15 + 1.1 * go;
    float3 light = float3(1, 0.30, 0.66) * (0.85 * exp(-far * 5) + 1.5 * rays * smoothstep(reach, reach * 0.3, far) * exp(-far * 1.2)) * (0.20 + burst);
    light += float3(1, 0.62, 0.85) * 0.75 * exp(-pow((far - go * 1.1) / 0.022, 2)) * (1 - go);
    o = screened(o, light * amount);
    [loop] for (int i = 0; i < 28; ++i) {
        float3 k = rnd3(float2(i, 90 + floor(time / 1.25)));
        float2 p = d - (0.08 + (0.35 + 0.75 * k.y) * (1 - exp(-go * 2.6))) * float2(cos(k.x * PI2), sin(k.x * PI2));
        float gap = length(p), size = (0.006 + 0.006 * k.z) * (1 - go);
        float star = spot(gap, size) * 1.4 + 0.8 * spot(p.x, size * 0.35) * spot(p.y, size * 3) + 0.8 * spot(p.y, size * 0.35) * spot(p.x, size * 3);
        o = screened(o, float3(1, 0.80, 0.92) * star * amount);
    }

#elif EFFECT == 34  // skull altar: a skull among candles in front of the picture, in the dark
    float unit = min(1, aspect * 0.8), pulse = 0.5 + 0.5 * sin(time * PI2 / 2.5);
    float flicker = 0.85 + 0.15 * noise(float2(time * 7, 3));
    float3 night = lerp(luma(c), c, 0.45) * float3(0.95, 0.62, 0.56);
    night *= 1.02 - 0.80 * smoothstep(0.20, 0.95, length(d * float2(1 / max(aspect, 0.6) * 1.4, 1.25) + float2(0, 0.12)));
    o = lerp(c, night, amount);
    float smoke = clouds(float2(d.x * 3, d.y * 2 + time * 0.8) + clouds(d * 4 + time * 0.3));
    o = screened(o, float3(0.36, 0.10, 0.08) * amount * smoothstep(0.42, 0.80, smoke) * smoothstep(-0.35, 0.5, d.y));
    float in1 = saturate(amount * 2.5);
    float top = 0.425 + 0.004 * noise(d.xx * 30);
    float3 stone = float3(0.17, 0.13, 0.13) * (0.6 + 0.8 * clouds(d * 14)) + float3(0.35, 0.17, 0.07) * smoothstep(0.025, 0, d.y - top) * flicker;
    o = lerp(o, stone, cover(top - d.y) * in1);
    [loop] for (int i = 0; i < 6; ++i) {
        float side = i % 2 ? 1 : -1, n = i / 2;
        float3 k = rnd3(float2(i, 33));
        float x = side * (0.27 + 0.115 * n + 0.02 * k.x) * unit, tall = (0.20 - 0.045 * n + 0.05 * k.y) * unit, foot = top + 0.012 * (n + 1);
        float2 p = d - float2(x, foot - tall);
        float wax = max(abs(p.x) - 0.021 * unit * (1 + 0.12 * noise(float2(p.y * 40, i))), max(-p.y - 0.006 * sin(p.x * 150 + i), p.y - tall));
        o = lerp(o, float3(0.86, 0.76, 0.60) * (0.45 + 0.75 * exp(-max(p.y, 0) * 14)) * (1 + 8 * p.x * -side), cover(wax) * in1);
        float2 f = p + float2(0, 0.040 * unit);
        f.x += 0.35 * (f.y - 0.03) * (noise(float2(time * 4, i * 7)) - 0.5);
        f /= unit * float2(0.0135, 0.036 * (0.85 + 0.30 * noise(float2(time * 6, i * 3))));
        float fire = length(float2(f.x * (1.05 - 0.55 * f.y), f.y));
        float glow = exp(-length(p + float2(0, 0.035 * unit)) / unit * 11);
        o = screened(o, float3(1, 0.50, 0.15) * (0.62 * glow * (0.8 + 0.2 * noise(float2(time * 6, i * 3)))) * amount);
        o = lerp(o, lerp(float3(1, 0.97, 0.75), float3(1, 0.55, 0.10), smoothstep(0.35, 1, fire)), smoothstep(1.1, 0.75, fire) * in1);
    }
    float size = 0.36 * unit;
    float2 b = (d - float2(0, top + 0.02 - 0.52 * size)) / size;
    float px = misc.w / size, bone = skull(b);
    float2 m = float2(abs(b.x), b.y);
    float eye = length((turned(m - float2(0.20, -0.08), 0.25)) * float2(1, 1.15)) - 0.135;
    float nose = max(abs(b.x) - 0.42 * (b.y - 0.06), b.y - 0.21);
    float jaw = smoothstep(0.012 + px, 0.004, abs(frac(b.x * 9) - 0.5) / 9) * smoothstep(0.30, 0.33, b.y) * smoothstep(0.50, 0.47, b.y) * step(abs(b.x), 0.23);
    jaw = max(jaw, smoothstep(0.010 + px, 0.004, abs(b.y - 0.40 + 0.25 * b.x * b.x)) * step(abs(b.x), 0.23));
    float3 ivory = float3(0.88, 0.80, 0.66) * (0.40 + 0.75 * smoothstep(0, -0.28, bone)) * (0.90 + 0.16 * clouds(b * 7));
    ivory = lerp(ivory, ivory * 0.45, smoothstep(0.07, 0, eye) * 0.8 + 0.5 * smoothstep(0.10, 0, abs(m.x - 0.36) + abs(b.y - 0.16)));
    ivory = lerp(ivory, float3(0.07, 0.03, 0.03), max(max(saturate(0.5 - eye / px), saturate(0.5 - nose / px)), 0.85 * jaw));
    o = lerp(o, ivory * lerp(1, float3(1.12, 0.92, 0.74), 0.7) * flicker, saturate(0.5 - bone / px) * in1);
    float ember = length(m - float2(0.20, -0.07));
    o = screened(o, float3(1, 0.13, 0.04) * amount * (0.35 + 0.65 * pulse) * (1.2 * exp(-ember * ember * 700) + 0.55 * exp(-ember * 9)));
#endif
)hlsl";

inline constexpr char kEffectEnd[] = R"hlsl(
    return float4(saturate(o) * s.a, s.a);
}

float4 psEffect(VS i) : SV_Target
{
    float4 o = saturate(effect(i.uv));
    return float4(min(o.rgb, o.a), o.a);
}
)hlsl";

} // namespace fw
