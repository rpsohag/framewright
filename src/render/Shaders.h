#pragma once

namespace fw {

/// All pixel work, compiled at start-up with the D3DCompile that ships with Windows. Layers are blended as
/// premultiplied alpha in gamma space, like most editors do.
inline constexpr char kShaderSource[] = R"hlsl(
cbuffer Params : register(b0)
{
    float4 yuvR;      // rows of the YUV->RGB matrix, offset in w
    float4 yuvG;
    float4 yuvB;
    float4 adjust;    // brightness, contrast, saturation, opacity
    float4 color;     // solid fill
    float4 misc;      // transition progress, aspect ratio, 1/width, 1/height
    int4   mode;      // x: 0 straight BGRA, 1 premultiplied BGRA, 2 YUV; y: 0 SDR, 1 PQ, 2 HLG; z: transition type
    float4 key;       // colour to make transparent; w: 0 none, 1 a colour, 2 a grey, black or white
    float4 keying;    // range, softness, spill
    float4 look;      // strength of the filter, entries along each side of its table
};
Texture2D tex0 : register(t0);
Texture2D tex1 : register(t1);
Texture3D table : register(t2);
SamplerState samp : register(s0);

struct VS { float4 pos : SV_Position; float2 uv : TEXCOORD0; };

VS vsQuad(float2 pos : POSITION, float2 uv : TEXCOORD0)
{
    VS o; o.pos = float4(pos, 0, 1); o.uv = uv; return o;
}

float3 pqToLinear(float3 v)   // 1.0 = 203 nit reference white
{
    float3 p = pow(saturate(v), 1.0 / 78.84375);
    return pow(max(p - 0.8359375, 0) / (18.8515625 - 18.6875 * p), 1.0 / 0.1593017578125) * (10000.0 / 203.0);
}
float3 hlgToLinear(float3 v)
{
    v = saturate(v);
    float3 s = lerp(v * v / 3.0, (exp((v - 0.55991073) / 0.17883277) + 0.28466892) / 12.0, step(0.5, v));
    float y = dot(s, float3(0.2627, 0.6780, 0.0593));
    return s * pow(max(y, 1e-6), 0.2) * (1000.0 / 203.0);
}
float3 hdrToSdr(float3 lin)
{
    float3 c = float3(dot(lin, float3(1.6605, -0.5876, -0.0728)), dot(lin, float3(-0.1246, 1.1329, -0.0083)), dot(lin, float3(-0.0182, -0.1006, 1.1187)));
    c = max(c, 0);
    float m = max(max(c.r, c.g), max(c.b, 1e-6));
    const float peak = 1000.0 / 203.0, knee = 0.75;    // compress only highlights
    float t = saturate((m - knee) / (peak - knee));
    float mapped = m < knee ? m : knee + (1 - knee) * (1 - pow(1 - t, (peak - knee) / (1 - knee)));
    return pow(saturate(c * (mapped / m)), 1.0 / 2.2);
}

float luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
float2 chromaOf(float3 c) { return float2((c.b - luma(c)) / 1.8556, (c.r - luma(c)) / 1.5748); }

// How much a pixel looks like the key: 1 exactly, 0 not at all. A mix of the key and something else lies between.
float4 keyedOut(float4 c)
{
    float like;
    float3 screen = 0;   // the channels that a green or blue screen throws on the rest
    if (key.w > 1.5) {
        like = 1 - 2 * length(c.rgb - key.rgb);
    } else {
        float2 k = chromaOf(key.rgb), p = chromaOf(c.rgb);
        float along = dot(p, k) / dot(k, k), across = abs(p.x * k.y - p.y * k.x) / dot(k, k);
        // Shadows on the screen have less colour; count them as nearly as strong as the lit parts.
        float bright = max(key.r, max(key.g, key.b)) / max(max(c.r, max(c.g, c.b)), 0.15);
        like = (along - 0.7 * across) * clamp(sqrt(bright), 0.5, 2);
        screen = step(max(key.r, max(key.g, key.b)) - 0.02, key.rgb) * float3(0, 1, 1);
    }
    float limit = max(1 - keying.x, 0.02);
    c.a *= saturate((limit - like) / max(limit * keying.y, 0.01));
    float3 rest = c.rgb * (1 - screen);
    c.rgb -= screen * max(c.rgb - max(rest.r, max(rest.g, rest.b)), 0) * keying.z;   // skin and yellow have more red than green, so they stay
    return c;
}

float4 psLayer(VS i) : SV_Target
{
    float4 c;
    if (mode.x == 2) {
        float4 yuv = float4(tex0.Sample(samp, i.uv).r, tex1.Sample(samp, i.uv).rg, 1);
        c = float4(dot(yuv, yuvR), dot(yuv, yuvG), dot(yuv, yuvB), 1);
        if (mode.y == 1) c.rgb = hdrToSdr(pqToLinear(c.rgb));
        else if (mode.y == 2) c.rgb = hdrToSdr(hlgToLinear(c.rgb));
    } else {
        c = tex0.Sample(samp, i.uv);
        if (mode.x == 1 && c.a > 0) c.rgb /= c.a;
    }
    c.rgb = saturate(c.rgb);
    if (key.w > 0) c = keyedOut(c);
    c.rgb += adjust.x * 0.5;
    c.rgb = (c.rgb - 0.5) * (adjust.y >= 0 ? 1 + adjust.y * 1.5 : 1 + adjust.y * 0.9) + 0.5;
    c.rgb = lerp(luma(c.rgb).xxx, c.rgb, 1 + adjust.z);
    if (look.x > 0) {
        c.rgb = saturate(c.rgb);
        c.rgb = lerp(c.rgb, table.SampleLevel(samp, (c.rgb * (look.y - 1) + 0.5) / look.y, 0).rgb, look.x);
    }
    c.a *= adjust.w;
    return float4(saturate(c.rgb) * c.a, c.a);
}

float4 layerAt(Texture2D t, float2 uv)
{
    return any(uv < 0) || any(uv > 1) ? 0 : t.SampleLevel(samp, uv, 0);
}

float4 mirrored(Texture2D t, float2 uv)   // for effects that look past the edge of the picture
{
    return t.SampleLevel(samp, 1 - abs(1 - fmod(abs(uv), 2)), 0);
}
float rnd(float2 v) { return frac(sin(dot(v, float2(12.9898, 78.233))) * 43758.5453); }

// How far a wipe has revealed a point; `order` runs from 0 (revealed first) to 1 (last).
float wiped(float order, float e, float soft) { return smoothstep(-soft, soft, e * (1 + 2 * soft) - soft - order); }

float4 blurred(Texture2D t, float2 uv, float radius)
{
    float4 sum = 0;
    [loop] for (int k = 0; k < 32; ++k) {
        float a = k * 2.399963, r = radius * sqrt((k + 0.5) / 32);
        sum += layerAt(t, clamp(uv + r * float2(cos(a), sin(a) * misc.y), 0, 1));
    }
    return sum / 32;
}
float4 spun(Texture2D t, float2 uv, float angle, float smear)
{
    float2 d = (uv - 0.5) * float2(misc.y, 1);
    float4 sum = 0;
    [loop] for (int k = 0; k < 12; ++k) {
        float s, c;
        sincos(angle + smear * ((k + 0.5) / 12 - 0.5), s, c);
        sum += mirrored(t, float2(d.x * c - d.y * s, d.x * s + d.y * c) / float2(misc.y, 1) + 0.5);
    }
    return sum / 12;
}

float4 psTransition(VS i) : SV_Target   // tex0 outgoing, tex1 incoming
{
    float p = misc.x;
    float e = p * p * (3 - 2 * p);
    float hump = sin(3.14159265 * p);       // 0 at both ends, 1 halfway
    float aspect = misc.y;
    float2 uv = i.uv;
    if (mode.z == 2) return p < 0.5 ? layerAt(tex0, uv) * float4((1 - 2 * p).xxx, 1) : layerAt(tex1, uv) * float4((2 * p - 1).xxx, 1);
    if (mode.z == 3) return lerp(layerAt(tex0, uv), layerAt(tex1, uv), smoothstep(-0.02, 0.02, uv.x - (1.02 - 1.04 * e)));
    if (mode.z == 4) return uv.x + e < 1 ? layerAt(tex0, uv + float2(e, 0)) : layerAt(tex1, uv + float2(e - 1, 0));
    if (mode.z == 5) return lerp(layerAt(tex0, (uv - 0.5) / (1 + 0.6 * e) + 0.5), layerAt(tex1, (uv - 0.5) / (0.7 + 0.3 * e) + 0.5), smoothstep(0.25, 0.75, p));
    if (mode.z == 6) {
        float2 d = (uv - 0.5) * float2(misc.y, 1);
        float r = e * (0.5 * sqrt(misc.y * misc.y + 1) + 0.02);
        return lerp(layerAt(tex1, uv), layerAt(tex0, uv), smoothstep(r - 0.01, r + 0.01, length(d)));
    }
    if (mode.z == 7) {
        float4 c = p < 0.5 ? layerAt(tex0, uv) : layerAt(tex1, uv);
        return float4(lerp(c.rgb, c.aaa, 1 - abs(2 * p - 1)), c.a);
    }
    if (mode.z == 8) {
        float4 c = lerp(layerAt(tex0, uv), layerAt(tex1, uv), smoothstep(0.35, 0.65, p));
        float k = pow(1 - abs(2 * p - 1), 3);
        return float4(min(c.rgb * (1 + 4 * k) + 0.6 * k * c.a, c.a), c.a);
    }
    if (mode.z == 9) return lerp(blurred(tex0, uv, 0.06 * hump), blurred(tex1, uv, 0.06 * hump), smoothstep(0.3, 0.7, p));

    float order = -1, soft = 0.02;
    float2 centred = (uv - 0.5) * float2(aspect, 1);
    if (mode.z == 10) order = uv.x;
    if (mode.z == 11) order = 1 - uv.y;
    if (mode.z == 12) order = uv.y;
    if (mode.z == 13) order = (uv.x + uv.y) / 2;
    if (mode.z == 14) { order = frac(atan2(centred.x, -centred.y) / 6.2831853 + 1); soft = 0.004; }
    if (mode.z == 15) { order = frac(uv.y * 8); soft = 0.05; }
    if (mode.z == 16) order = abs(uv.x - 0.5) * 2;
    if (mode.z == 22) order = (abs(centred.x) + abs(centred.y)) / (0.5 * aspect + 0.5);
    if (mode.z == 23) {
        float2 cell = uv * float2(round(6 * aspect), 6);
        order = 0.5 * fmod(floor(cell.x) + floor(cell.y), 2) + 0.5 * frac(cell.x);
    }
    if (order >= 0) return lerp(layerAt(tex0, uv), layerAt(tex1, uv), wiped(order, e, soft));

    if (mode.z >= 17 && mode.z <= 19) {
        float2 dir = mode.z == 17 ? float2(-1, 0) : mode.z == 18 ? float2(0, 1) : float2(0, -1);
        float2 q = uv + dir * e;
        return any(q < 0) || any(q > 1) ? layerAt(tex1, q - dir) : layerAt(tex0, q);
    }
    if (mode.z == 20) {                     // the next picture slides in on top
        float x = uv.x - (1 - e);
        float4 b = layerAt(tex1, float2(x, uv.y));
        float4 a = layerAt(tex0, uv);
        a.rgb *= 1 - 0.5 * exp(min(x, 0) * 25) * saturate(e * 8);
        return b + a * (1 - b.a);
    }
    if (mode.z == 21) {                     // the old picture slides away from on top
        float x = uv.x + e;
        float4 a = layerAt(tex0, float2(x, uv.y));
        float4 b = layerAt(tex1, uv);
        b.rgb *= 1 - 0.5 * exp(min(1 - x, 0) * 25) * saturate((1 - e) * 8);
        return a + b * (1 - a.a);
    }
    if (mode.z == 24) {
        float travel = e * e * (3 - 2 * e);
        float4 sum = 0;
        [loop] for (int k = 0; k < 24; ++k) {
            float x = uv.x + travel + 0.3 * hump * ((k + 0.5) / 24 - 0.5);
            sum += x < 1 ? mirrored(tex0, float2(x, uv.y)) : mirrored(tex1, float2(x - 1, uv.y));
        }
        return sum / 24;
    }
    if (mode.z == 25) return lerp(spun(tex0, uv, 3.2 * p * p, 0.35 * hump), spun(tex1, uv, -3.2 * (1 - p) * (1 - p), 0.35 * hump), smoothstep(0.42, 0.58, p));
    if (mode.z == 26) {
        float2 size = 0.07 * hump * float2(1, aspect);
        float2 q = size.x < 0.002 ? uv : clamp((floor((uv - 0.5) / size) + 0.5) * size + 0.5, 0, 1);
        return lerp(layerAt(tex0, q), layerAt(tex1, q), smoothstep(0.35, 0.65, p));
    }
    if (mode.z == 27) {
        float tick = floor(p * 14), band = floor(uv.y * 20 + 5 * rnd(float2(tick, 3)));
        float jump = (rnd(float2(band, tick)) - 0.5) * 0.25 * hump * step(0.45, rnd(float2(band, tick + 9)));
        float split = 0.02 * hump;
        float2 q = float2(uv.x + jump, uv.y), dx = float2(split, 0);
        bool next = rnd(float2(band, tick + 31)) < smoothstep(0.2, 0.8, p);
        float4 r = next ? mirrored(tex1, q + dx) : mirrored(tex0, q + dx);
        float4 g = next ? mirrored(tex1, q) : mirrored(tex0, q);
        float4 b = next ? mirrored(tex1, q - dx) : mirrored(tex0, q - dx);
        return float4(r.r, g.g, b.b, max(g.a, max(r.a, b.a)));
    }
    if (mode.z == 28) {
        float dist = length(centred);
        float2 q = uv + centred / max(dist, 1e-4) / float2(aspect, 1) * sin(dist * 40 - p * 20) * 0.03 * hump;
        return lerp(mirrored(tex0, q), mirrored(tex1, q), smoothstep(0.2, 0.8, p));
    }
    return lerp(layerAt(tex0, uv), layerAt(tex1, uv), p);
}

float4 psBlit(VS i) : SV_Target { return float4(tex0.Sample(samp, i.uv).rgb, 1); }
float4 psSolid(VS i) : SV_Target { return float4(color.rgb * color.a, color.a); }

// Export: BT.709 limited range, 4:2:0 with left-sited chroma (the H.264 default).
float psLuma(VS i) : SV_Target
{
    return (16 + 219 * dot(tex0.Sample(samp, i.uv).rgb, float3(0.2126, 0.7152, 0.0722))) / 255;
}
float2 psChroma(VS i) : SV_Target
{
    float3 c = 0.5 * (tex0.Sample(samp, i.uv - float2(misc.z, 0)).rgb + tex0.Sample(samp, i.uv).rgb);
    float y = dot(c, float3(0.2126, 0.7152, 0.0722));
    return (128 + 224 * float2((c.b - y) / 1.8556, (c.r - y) / 1.5748)) / 255;
}
)hlsl";

} // namespace fw
