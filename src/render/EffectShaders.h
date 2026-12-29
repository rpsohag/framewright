#pragma once

namespace fw {

/// Picture effects, one pixel shader each: compiled with EFFECT set to the number in core/Effects.h. The picture comes in
/// premultiplied, with smaller versions of itself for blurs. Distances are relative to its height, so that an effect looks
/// the same in a small preview and in a 4K export, and time is the only source of change, so both show the same.
/// In pieces, because the compiler limits the length of one string.
inline constexpr char kEffectSource[] = R"hlsl(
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
float4 effect(float2 uv)
{
    float4 s = at(uv);
    float3 c = plain(s);
    float2 d = square(uv);
    float3 o = c;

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
#endif
    return float4(saturate(o) * s.a, s.a);
}

float4 psEffect(VS i) : SV_Target
{
    float4 o = saturate(effect(i.uv));
    return float4(min(o.rgb, o.a), o.a);
}
)hlsl";

} // namespace fw
