#pragma once

namespace fw {

/// Effects from here on; see EffectShaders.h.
inline constexpr int kFirstMoreEffect = 35;
inline constexpr char kMoreEffects[] = R"hlsl(
#if EFFECT == 35   // grid circus 2: nine copies of the picture do somersaults in front of a turning tent
    float beat = time / 1.25, go = frac(beat), on = ease(amount * 3);
    float2 p = uv * 3, id = floor(p), f = frac(p) - 0.5;
    float odd = fmod(id.x + id.y, 2), angle = ease((go - 0.09 * (id.x + id.y)) * 1.9) * PI1;
    float thin = max(abs(cos(angle)), 0.02), jump = sin(angle);
    float2 q = f / (odd ? float2(thin, 1) : float2(1, thin)) / (0.95 - 0.12 * jump);
    float2 gap = (abs(q) - 0.5) * float2(aspect, 1) / 3 * (odd ? float2(thin, 1) : float2(1, thin));
    float4 look = small(q + 0.5, misc.w * 3 / thin);
    float3 l = plain(look), paint = fmod(id.x + 2 * id.y + floor(beat), 4) < 1 ? float3(1.25, 0.45, 0.42) : fmod(id.x + 2 * id.y + floor(beat), 4) < 2 ? float3(1.25, 1.02, 0.40) : float3(0.45, 0.95, 1.20);
    l = lerp(l, luma(l) * paint + 0.05, odd * 0.80) * (1 - 0.45 * jump);
    float tent = smoothstep(-0.03, 0.03, sin(atan2(d.y, d.x) * 10 + time * PI2 / 2.5) * length(d));
    float3 cloth = lerp(float3(0.78, 0.08, 0.12), float3(0.98, 0.88, 0.68), tent) * (0.95 - 0.55 * corners(uv));
    float in1 = cover(max(gap.x, gap.y));
    return lerp(s, onto(float4(cloth * s.a, s.a), float4(saturate(l) * look.a, look.a) * in1), on);

#elif EFFECT == 36  // ink eye spread: an eye opens in black ink, spreads until all is seen, and shuts again
    float t = frac(time / 2.5), open = smoothstep(0.0, 0.74, t) * smoothstep(1, 0.86, t);
    float way = atan2(d.y, d.x), far = length(d);
    float2 size = float2(0.34 + 0.85 * open, 0.10 + 0.80 * open * open) * max(aspect, 1);
    float rough = (clouds(d * 7 + 3) - 0.5) * 0.16 + (noise(d * 42) - 0.5) * 0.018;
    float gap = (abs(d.y) + rough * saturate(open * 6) - size.y * (1 - pow(saturate(abs(d.x) / size.x), 2))) * 0.75;
    gap = abs(d.x) > size.x ? max(gap, abs(d.x) - size.x) : gap;
    float fibre = noise(float2(way * 13, far * 5)) * 0.6 + noise(float2(way * 31, far * 9 + 4)) * 0.4;
    float ring = 0.12 + 0.75 * open * open, iris = smoothstep(ring + 0.02, ring - 0.02, far + 0.02 * fibre) * smoothstep(ring * 0.40, ring * 0.52, far) * (1 - ease(open * 1.5 - 0.6));
    float pupil = smoothstep(ring * 0.45, ring * 0.40, far + 0.012 * fibre) * (1 - ease(open * 2 - 0.6));
    o = lerp(c, luma(c) * lerp(float3(0.20, 0.55, 0.62), float3(1.0, 0.85, 0.35), fibre) * 1.5, iris * amount);
    o = lerp(o, 0.01, max(pupil, 0.7 * iris * smoothstep(0.55, 0.25, fibre)) * amount);
    float3 ink = float3(0.015, 0.015, 0.03) + float3(0.10, 0.09, 0.17) * smoothstep(0.45, 0.8, clouds(d * 5 + time * 0.25));
    float drops = smoothstep(-0.02, 0.02, noise(d * 17 + 7) - 0.72 - 1.6 * abs(gap));
    float wet = max(smoothstep(-0.006, 0.006, gap), drops);
    o = lerp(o, ink + 0.30 * exp(-pow((gap - 0.018) / 0.007, 2)) * (1 - drops), wet * saturate(amount * 1.35));

#elif EFFECT == 37  // neon beam fan: coloured beams open like a fan from below and sway
    float2 q = d - float2(0, 0.62);
    float far = length(q), way = atan2(q.x, -q.y), wide = (0.20 + 0.05 * sin(time * PI2 / 2.5)) * max(1, 0.75 * aspect);
    o = c * lerp(1, 0.60, amount);
    [loop] for (int i = 0; i < 9; ++i) {
        float angle = (i - 4) * wide * 0.80 + 0.12 * sin(time * PI2 / 2.5 + i * 0.35), gap = abs(way - angle) * far;
        float run = 0.55 + 0.45 * sin(time * PI2 / 1.25 - i * 0.8), size = 0.004 + 0.007 * far;
        float3 tint = rainbow(0.52 + 0.055 * i + 0.1 * sin(time * 0.7));
        o = screened(o, amount * (tint * (0.90 * thread(gap, size) + 0.42 * thread(gap, size * 5)) + 0.65 * thread(gap, size * 0.4)) * (0.45 + 0.55 * run) * smoothstep(1.35, 0.35, far));
    }
    o = screened(o, float3(0.75, 0.35, 1) * 0.55 * amount * exp(-far * 4));

#elif EFFECT == 38  // bokeh light: large warm lights far out of focus drift through a soft picture
    o = lerp(c, plain(blurred(uv, 0.010 * amount + 0.0004)) * float3(1.0, 0.93, 0.86), amount);
    [loop] for (int i = 0; i < 4; ++i) {
        float scale = 2.6 - 0.45 * i;
        float2 p = turned(d, 0.35 + 0.5 * i) * scale + float2(i * 5.7 + 0.32 * time, i * 3.1 + 0.20 * time * (i % 2 ? 1 : -1));
        float3 k = rnd3(floor(p) + i * 61);
        float2 f = turned(frac(p) - 0.5 - (k.xy - 0.5) * 0.20, 0.35);
        float r = 0.22 + 0.14 * k.x, six = max(abs(f.x) * 0.866 + abs(f.y) * 0.5, abs(f.y));                        // six blades in the lens
        float disc = smoothstep(r, r - 0.045, lerp(length(f), six, 0.75)) * (0.50 + 0.50 * smoothstep(0.35 * r, r, six));
        float3 tint = k.z < 0.55 ? float3(1, 0.70, 0.32) : k.z < 0.8 ? float3(1, 0.88, 0.62) : float3(1, 0.42, 0.30);
        o = screened(o, tint * disc * step(0.28, k.y) * amount * (0.36 + 0.32 * sin(time * (1.2 + 1.3 * k.y) + k.x * 6.28)));
    }

#elif EFFECT == 39  // candy fall: sweets and lollipops tumble down
    float4 shown = float4(lerp(c, screened(c, float3(0.14, 0.05, 0.12)), amount), 1);
    [loop] for (int i = 0; i < 5; ++i) {
        float scale = 6.4 - 0.95 * i;
        float2 p = d * scale + float2(i * 4.3, -time * (2.0 + 0.10 * i) + i * 2.9), id = floor(p);
        float3 k = rnd3(id + i * 23), l = rnd3(id + i * 23 + 200);
        float2 f = frac(p) - 0.5 - (k.xy - 0.5) * 0.24;
        float size = 0.56 + 0.12 * l.x;
        f = turned(f, k.x * 6.28 + time * (k.y < 0.5 ? 1.6 : -1.6) * (0.4 + l.y)) / size;
        float3 tint = l.z < 0.25 ? float3(0.97, 0.18, 0.34) : l.z < 0.5 ? float3(0.16, 0.70, 0.95) : l.z < 0.75 ? float3(1, 0.66, 0.10) : float3(0.45, 0.80, 0.25);
        shown = onto(shown, sweet(f, step(0.5, l.y), tint, misc.w * scale / size) * step(k.z, 0.62 * amount));
    }
    o = shown.rgb;

#elif EFFECT == 40  // security scan: a camera on the wall follows somebody
    float beat = tick(12), px = max(misc.w, 0.0027);
    float2 q = uv + float2((rnd(float2(floor(uv.y * 160), beat)) - 0.5) * 0.004 * amount, 0);
    float3 view = plain(mirrored(q));
    view = pow(saturate(luma(view)), 0.85) * float3(0.62, 1.0, 0.80) * (1 - 0.30 * scanlines(uv.y, 180));
    view += (rnd(floor(d * 400) + beat * float2(1.9, 2.3)) - 0.5) * 0.16;
    float sweep = frac(time / 2.5) * 1.3 - 0.15, trail = saturate(1 - (sweep - uv.y) / 0.30) * step(uv.y, sweep);
    view += float3(0.10, 0.55, 0.32) * (0.42 * trail * trail + thread(uv.y - sweep, 0.003));
    float2 mid = float2(0.16 * aspect * sin(time * PI2 / 2.5), 0.05 * sin(time * PI2 / 1.25)), b = abs(d - mid);
    float2 size = 0.15 + 0.012 * sin(time * 9);
    float target = abs(max(b.x - size.x, b.y - size.y));
    float marks = smoothstep(px * 1.6, px * 0.6, target) * step(0.09, max(min(b.x, b.y), 0)) + smoothstep(px * 1.2, px * 0.4, min(b.x, b.y)) * step(max(b.x, b.y), 0.022);
    float2 e = 0.5 * float2(aspect, 1) - 0.045 - abs(d);                                                          // corners of the view
    marks += smoothstep(px * 1.8, px * 0.6, abs(min(e.x, e.y))) * step(max(e.x, e.y), 0.09) * step(-0.003, min(e.x, e.y));
    float3 paint = lerp(float3(0.65, 1, 0.80), float3(1, 0.25, 0.20), step(target, 0.01) * step(max(b.x, b.y), 0.2));
    view = lerp(view, paint, saturate(marks) * 0.95);
    float2 at1 = d + 0.5 * float2(aspect, 1) - float2(0.085, 0.080);
    view = lerp(view, float3(1, 0.12, 0.10), cover(length(at1) - 0.013) * step(frac(time * 0.8), 0.6));
    float2 w = (at1 - float2(0.035, -0.0175)) / 0.0175;                                                           // the time, 00:00:00
    int slot = (int)floor(w.x / 1.35), sec = (int)time;
    if (slot >= 0 && slot < 8 && w.y > -0.3 && w.y < 2.3) {
        float2 g = float2(w.x - slot * 1.35, w.y);
        int n = slot == 0 ? 0 : slot == 1 ? 3 : slot == 3 ? (sec / 600) % 6 : slot == 4 ? (sec / 60) % 10 : slot == 6 ? (sec / 10) % 6 : slot == 7 ? sec % 10 : 0;
        float gap = slot == 2 || slot == 5 ? min(length(g - float2(0.5, 0.6)), length(g - float2(0.5, 1.4))) - 0.04 : digit(g, n);
        view = lerp(view, float3(0.85, 1, 0.92), saturate(0.5 - (gap - 0.11) * 0.0175 / misc.w));
    }
    o = lerp(c, view * (1 - 0.55 * corners(uv)), amount);

#elif EFFECT == 41  // grid glitch: squares of the picture jump, swap their colours and get lost
    float2 cells = float2(round(9 * aspect), 9), p = uv * cells, id = floor(p), f = frac(p);
    float beat = tick(7), burst = 0.35 + 0.65 * step(0.45, rnd(float2(tick(2), 31)));
    float3 k = rnd3(id + beat * float2(3.7, 1.9)), group = rnd3(floor(id / float2(3, 2)) + beat * float2(1.3, 5.1));
    float hit = max(step(1 - 0.30 * amount * burst, k.x), step(1 - 0.26 * amount * burst, group.x)) * step(0.001, amount);
    float2 q = uv + hit * (group.yz - 0.5) * float2(0.42, 0.24) * amount;
    float split = (0.006 + 0.022 * hit) * amount;
    float4 r = mirrored(q + float2(split, 0)), g = mirrored(q), b = mirrored(q - float2(split, 0));
    s = float4(r.r, g.g, b.b, max(g.a, max(r.a, b.a)));
    o = plain(s);
    o = lerp(o, k.y < 0.35 ? o.gbr : k.y < 0.6 ? 1 - o : o * float3(0.55, 1.15, 1.35), hit * step(k.y, 0.85) * amount);
    o += gridLines(f, float2(aspect, 1) / cells, 0.0012) * amount * (0.12 + 0.55 * hit);

#elif EFFECT == 42  // 4 pieces: the picture comes apart in four, turns and closes again
    float go = outAndBack(frac(time / 2.5)) * amount;
    float4 shown = lerp(s, backdrop(d), ease(go * 8));
    [loop] for (int i = 0; i < 4; ++i) {
        float2 side = float2(i % 2, i / 2) * 2 - 1, mid = side * float2(aspect, 1) / 4;
        float2 p = turned(d - mid * (1 + 0.10 * go), side.x * side.y * 0.30 * go) / (1 - 0.30 * go);
        float gap = box(p, float2(aspect, 1) / 4, 0.03 * go), in1 = lerp(step(gap, 0), cover(gap), ease(go * 8));
        float4 look = mirrored(back(p / (1 + 0.55 * go) + mid));
        look.rgb += look.a * 0.5 * smoothstep(0.012, 0.0, -gap) * ease(go * 4);
        shown = onto(shown, float4(0, 0, 0, 0.45 * exp(-max(gap, 0) * 30) * shown.a * (1 - in1)) * ease(go * 8));
        shown = lerp(shown, look, in1);
    }
    return shown;

#elif EFFECT == 43  // blue slice whip: slanted strips of the picture lash to the side in blue and swing back
    static const float LEAN = -0.42;
    float2 p = turned(d, -LEAN);
    float id = floor(p.y * 7), go = frac(time / 1.25) * 1.25, late = max(go - 0.045 * (id + 4), 0);
    float whip = exp(-late * 5.5) * cos(late * 9) * smoothstep(0, 0.05, late) * (fmod(abs(id), 2) ? -1 : 1);
    float speed = abs(whip) * amount;
    float4 sum = 0;
    [loop] for (int k = 0; k < 14; ++k) {
        float2 q = turned(p + float2(whip * amount * 0.75 + speed * 0.28 * (k / 13.0 - 0.5), 0), LEAN);
        sum += tex0.SampleLevel(samp, 1 - abs(1 - fmod(abs(back(q)), 2)), lodFor(0.02 * speed));
    }
    s = sum / 14;
    float3 l = plain(s);
    float edge = min(frac(p.y * 7), 1 - frac(p.y * 7)) / 7;
    o = lerp(l, luma(l) * float3(0.25, 0.70, 1.55) + float3(0, 0.03, 0.14), saturate(0.25 * amount + speed * 1.5));
    o = screened(o, float3(0.15, 0.55, 1) * (0.9 * thread(edge, 0.003) + 0.5 * exp(-edge * 60)) * saturate(speed * 2.5));
)hlsl"
R"hlsl(
#elif EFFECT == 44  // pink paper pop: torn sheets of pink paper jump in from the edges
    float go = frac(time / 1.25) * 1.25, pop = exp(-go * 4.5) * cos(go * 15), fit = min(1, aspect * 1.15);
    o = lerp(c, screened(c, float3(0.16, 0.03, 0.10)), amount);
    float a = s.a;
    [loop] for (int i = 0; i < 4; ++i) {
        float2 q = d * (1 + (i % 2 ? -0.1 : 0.1) * 0.3), size = 0.5 * float2(aspect, 1);
        float inset = lerp(-0.12, (0.155 - 0.038 * i) * fit, ease(amount * 1.4)) + (0.055 - 0.008 * i) * fit * pop * amount;
        float ragged = 0.030 * (noise(d * 6 + i * 13) - 0.5) + 0.016 * (noise(d * 26 + i * 31) - 0.5) + 0.007 * (noise(d * 90 + i * 5) - 0.5);
        float gap = -box(turned(d, (i - 1.5) * 0.035), size - inset, 0.10 * fit) + ragged;                                // negative on the paper
        float3 paper = i == 0 ? float3(1, 0.72, 0.82) : i == 1 ? float3(1, 0.45, 0.66) : i == 2 ? float3(0.95, 0.24, 0.52) : float3(1, 0.85, 0.90);
        paper *= 0.93 + 0.10 * noise(d * 70 + i * 9) + 0.05 * noise(d * 9);
        paper = lerp(paper, 1, 0.85 * smoothstep(-0.011, -0.004, gap + 0.006 * noise(d * 60)));                       // white where it is torn
        o *= 1 - 0.42 * exp(-max(gap, 0) * 38) * saturate(amount * 3);
        o = lerp(o, paper, cover(gap));
    }
    [loop] for (int j = 0; j < 26; ++j) {          // scraps
        float3 k = rnd3(float2(j, 63 + floor(time / 1.25)));
        float2 v = float2(cos(k.x * PI2), sin(k.x * PI2)) * (0.25 + 0.7 * k.y) * (1 - exp(-go * 3.2));
        float2 p = turned(d - v * float2(aspect, 1) * 0.75 - float2(0, 0.35 * go * go), k.z * 6 + go * 7);
        p.x /= 0.25 + 0.75 * abs(cos(go * 8 + k.y * 6));
        o = lerp(o, lerp(float3(1, 0.42, 0.65), float3(1, 0.86, 0.92), k.z), cover(box(p, float2(0.014, 0.010), 0.001)) * smoothstep(1.25, 0.8, go) * saturate(amount * 1.5));
    }

#elif EFFECT == 45  // silk glide: the picture is printed on silk that ripples as it is drawn past
    float2 p = turned(d, -0.55);
    float warp1 = clouds(p * float2(1.1, 2.2) + float2(time * 0.35, 0)), t = time * PI2 / 2.5;
    float x = p.x * 7 + 9 * warp1 - t, y = p.x * 15 + 13 * warp1 + p.y * 3 - 1.5 * t;
    float slope = 0.72 * cos(x) + 0.28 * cos(y);
    float2 lean = turned(float2(1, 0), 0.55);
    s = mirrored(back(d + lean * slope * 0.040 * amount));
    c = plain(s);
    float shine = pow(saturate(0.5 + 0.5 * slope), 7), fold = saturate(-slope);
    o = c * (1 - 0.55 * fold * amount) + (0.42 * shine + 0.05 * noise(p * float2(60, 420)) * (1 - fold)) * lerp(1, c + 0.35, 0.6) * amount;

#elif EFFECT == 46  // pumpkin float: lanterns bob through a purple night
    float3 night = lerp(luma(c), c, 0.55) * float3(0.72, 0.55, 0.92) * 0.85;
    night = lerp(night, night * float3(1.25, 0.72, 0.35), smoothstep(0.1, 0.6, d.y));
    o = lerp(c, night * (1 - 0.40 * corners(uv)), amount);
    float fog = clouds(float2(d.x * 2.2 + time * 0.35, d.y * 4)) * smoothstep(0.05, 0.5, d.y);
    o = screened(o, float3(0.40, 0.30, 0.45) * fog * amount);
    [loop] for (int i = 0; i < 7; ++i) {
        float3 k = rnd3(float2(i * 7, 91));
        float size = (0.12 + 0.13 * k.x) * min(1, 0.45 + 0.5 * aspect) * saturate(amount * 2.5) + 1e-4;
        float rise = frac(k.z + i * 0.37 - time * (0.09 + 0.06 * k.y)) * 1.5 - 0.75;
        float2 p = d - float2(((i * 3 % 7 + 0.5) / 7 - 0.5) * aspect + 0.05 * sin(time * 1.6 + k.x * 6), rise + 0.02 * sin(time * PI2 / 1.25 + i));
        p = turned(p, 0.22 * sin(time * PI2 / 2.5 + k.y * 6)) / size;
        float flame = 0.86 + 0.14 * noise(float2(time * 7, i * 5));
        o = screened(o, float3(1, 0.45, 0.08) * 0.42 * flame * exp(-max(length(p) - 0.35, 0) * 3.2) * amount);
        float4 l = pumpkin(p, misc.w / size, flame) * saturate(amount * 10);
        o = o * (1 - l.a) + l.rgb;
    }

#elif EFFECT == 47  // offset ghosting: pale doubles of the picture slide away from it and return
    float t = time * PI2 / 2.5;
    float2 way = float2(cos(t), 0.55 * sin(t * 2)) * 0.5 + float2(0.55, -0.12);
    float3 sum = c * 1.0;
    float a = s.a, weight = 1;
    [loop] for (int k = 1; k <= 4; ++k) {
        float2 away = way * k * 0.042 * amount;
        float4 one = mirrored(back(d - away)), two = mirrored(back(d + away));
        float w = 0.62 * pow(0.80, k) * saturate(amount * 1.4);
        sum += w * (lerp(plain(one), luma(plain(one)) * float3(0.35, 1.15, 1.35), 0.72) + lerp(plain(two), luma(plain(two)) * float3(1.45, 0.40, 0.95), 0.72));
        weight += 2 * w;
        a = lerp(a, max(a, max(one.a, two.a)), saturate(amount * 5));
    }
    o = lerp(c, max(sum / weight, c * 0.86) * 1.04, saturate(amount * 3));
    s.a = a;

#elif EFFECT == 48  // heated flash: hot air shimmers, and the picture glows up as if it were about to burn
    float go = frac(time / 1.25), flash = exp(-go * 3.4) * smoothstep(0, 0.12, go);
    float2 air = float2(noise(float2(d.x * 9, d.y * 7 + time * 2.6)) - 0.5, noise(float2(d.x * 11 + 40, d.y * 8 + time * 3.1)) - 0.5);
    s = mirrored(uv + air * (0.022 + 0.030 * flash) * amount * float2(1 / aspect, 1));
    c = plain(s);
    float v = luma(c);
    float3 hot = lerp(float3(0.22, 0.01, 0.03), float3(1.0, 0.32, 0.05), smoothstep(0.05, 0.55, v));
    hot = lerp(hot, float3(1, 0.92, 0.62), smoothstep(0.50, 0.95, v));
    o = lerp(c * lerp(1, float3(1.12, 0.94, 0.76), amount), hot, saturate(0.24 + 1.05 * flash) * amount);
    float low = clouds(float2(d.x * 4, d.y * 3 + time * 1.8));
    o = screened(o, float3(1, 0.42, 0.10) * amount * (1.10 * flash * exp(-length(d) * 1.5) + 0.75 * smoothstep(0.35, 0.9, low + d.y * 0.9 - 0.15) * (0.5 + 0.5 * flash)));
    [loop] for (int i = 0; i < 3; ++i) {           // embers
        float2 p = d * (7 + 3 * i) + float2(0.6 * sin(time * 1.4 + i + d.y * 5), time * (3.0 + i));
        float3 k = rnd3(floor(p) + i * 41);
        o = screened(o, float3(1, 0.60, 0.18) * 1.5 * spot(length(frac(p) - 0.5 - (k.xy - 0.5) * 0.6) / (7 + 3 * i), 0.0036) * step(0.55, k.z) * amount);
    }

#elif EFFECT == 49  // grid blinks: small squares light up and go out, each in its own time
    float2 cells = float2(round(12 * aspect), 12), p = uv * cells, id = floor(p), f = frac(p);
    float3 k = rnd3(id + 11);
    float wave = 0.5 + 0.5 * sin(time * PI2 / 2.5 * (1 + floor(k.x * 2)) + k.y * PI2), blink = pow(wave, 3) * step(0.25, k.z);
    float4 whole = small((id + 0.5) / cells, 1.0 / 12);
    float3 flat1 = plain(whole);
    o = lerp(c, c * 0.62, amount * (1 - blink));
    float3 tint = lerp(1, rainbow(k.y), 0.55);
    o = lerp(o, saturate(flat1 * 1.15 + 0.32) * tint, blink * 0.78 * amount * smoothstep(0, 0.07, min(min(f.x, 1 - f.x), min(f.y, 1 - f.y))));
    o = screened(o, gridLines(f, float2(aspect, 1) / cells, 0.0013) * amount * (0.22 + 0.5 * blink) * tint);

#elif EFFECT == 50  // pink particle glow: glowing dust circles round the middle in pink light
    float far = length(d), breath = 0.5 + 0.5 * sin(time * PI2 / 2.5);
    o = lerp(c, lerp(luma(c), c, 0.70) * float3(1.02, 0.76, 0.94), amount);
    o = screened(o, plain(blurred(uv, 0.04)) * float3(0.55, 0.12, 0.38) * amount * (0.6 + 0.4 * breath));
    [loop] for (int i = 0; i < 7; ++i) {
        float scale = 3.6 + 1.5 * i;
        float2 p = turned(d, time * (0.55 - 0.05 * i) * (i % 2 ? 1 : -1) + i) * (1 + 0.05 * sin(time * 1.3 + i)) * scale + i * 7.3;
        float3 k = rnd3(floor(p) + i * 47);
        float gap = length(frac(p) - 0.5 - (k.xy - 0.5) * 0.7) / scale, blink = 0.35 + 0.65 * pow(0.5 + 0.5 * sin(time * (2 + 3 * k.x) + k.y * 6.28), 2);
        float size = 0.0035 + 0.0045 * k.x * (i < 3 ? 1.6 : 1);
        o = screened(o, amount * blink * step(0.35, k.z) * (1.5 * spot(gap, size) + lerp(float3(1, 0.15, 0.55), float3(1, 0.50, 0.85), k.y) * (0.95 * spot(gap, size * 2.6) + 0.28 * spot(gap, size * 7))));
    }
)hlsl"
R"hlsl(
#elif EFFECT == 51  // party confetti: paper in all colours flutters down
    o = c;
    [loop] for (int i = 0; i < 7; ++i) {
        float scale = 11 - 1.25 * i;
        float2 p = d * scale + float2(0.5 * sin(time * 1.5 + i * 1.7 + d.y * 3) + i * 3.9, -time * (3.4 - 0.12 * i) + i * 6.1), id = floor(p);
        float3 k = rnd3(id + i * 71), l = rnd3(id + i * 71 + 300);
        float2 f = turned(frac(p) - 0.5 - (k.xy - 0.5) * 0.36, k.x * 6.28 + time * (l.x - 0.5) * 7);
        float roll = cos(time * (4 + 5 * l.y) + k.y * 6.28);
        f.y /= max(abs(roll), 0.12);
        float2 size = l.x < 0.7 ? float2(0.15, 0.23) : 0.17;
        float gap = (l.x < 0.7 ? box(f, size, 0.01) : length(f) - size.x) / scale;
        float3 tint = l.z < 0.17 ? float3(1, 0.22, 0.30) : l.z < 0.34 ? float3(1, 0.80, 0.12) : l.z < 0.5 ? float3(0.20, 0.78, 0.40) : l.z < 0.67 ? float3(0.18, 0.58, 1) : l.z < 0.84 ? float3(0.95, 0.35, 0.85) : float3(1, 0.55, 0.12);
        o = lerp(o, tint * (0.88 + 0.20 * roll), smoothstep(0.5, -0.5, gap / (misc.w * (i == 6 ? 3 : 1))) * step(k.z, 0.66 * amount));
    }

#elif EFFECT == 52  // red blooms: roses open along the edges
    float t = time / 2.5;
    o = lerp(c, lerp(luma(c), c, 0.75) * float3(1.08, 0.82, 0.82), amount);
    float unit = min(1, 0.35 + 0.6 * aspect);
    [loop] for (int i = 0; i < 14; ++i) {
        float3 k = rnd3(float2(i * 3, 57));
        float way = (i + 0.5 * k.x) / 14 * PI2, breath = sin((t + k.y) * PI2);
        float2 u = float2(cos(way), sin(way)), mid = u / max(abs(u.x), abs(u.y)) * 0.5;
        mid = lerp(mid, u * 0.62, 0.35) * float2(aspect, 1) * (0.86 + 0.10 * k.z);
        float open = saturate((1 - exp(-max(time - 0.045 * (i * 5 % 14), 0) * 3.5)) * (0.80 + 0.20 * breath)) * saturate(amount * 1.6);
        float size = (0.13 + 0.09 * k.y) * unit;
        float2 p = (d - mid) / size;
        if (length(p) < 1.6 && open > 0.01) {
            float2 leaf = turned(p, k.x * 6 + 0.1 * breath);
            leaf.x = abs(leaf.x) - 0.95 * open;
            float g = max(length(leaf - float2(0, 0.36)), length(leaf + float2(0, 0.36))) - 0.48 * open;
            o = lerp(o, float3(0.10, 0.34, 0.13) * (0.7 + 0.8 * saturate(leaf.y + 0.3)), saturate(0.5 - g * size / misc.w) * saturate(open * 3));
            float4 l = rose(p, open, misc.w / size, k.z * 6 + 0.35 * breath);
            o = o * (1 - l.a) + l.rgb;
        }
    }
    [loop] for (int j = 0; j < 2; ++j) {           // petals in the air
        float2 p = d * (4.5 + 2 * j) + float2(0.6 * sin(time * 1.3 + j), -time * (1.5 + 0.5 * j)) + j * 5;
        float3 k = rnd3(floor(p) + j * 83);
        float2 f = turned(frac(p) - 0.5 - (k.xy - 0.5) * 0.4, time * 2 * (k.x - 0.5) + k.y * 6);
        f.x /= 0.45 + 0.55 * abs(sin(time * 2 + k.z * 6));
        o = lerp(o, float3(0.86, 0.06, 0.13) * (0.75 + 2 * saturate(f.y + 0.1)), cover((length(f * float2(1, 1 + 0.8 * f.x)) - 0.13) / (4.5 + 2 * j)) * step(k.z, 0.40 * amount));
    }

#elif EFFECT == 53  // radial sparkles: stars stream out of the middle
    float far = length(d), way = atan2(d.y, d.x) / PI2;
    float2 round1 = float2(cos(way * PI2), sin(way * PI2));
    o = c * lerp(1, 0.70, amount);
    float beams = pow(noise(round1 * 9 + time * 0.5), 3);
    o = screened(o, float3(1, 0.86, 0.58) * amount * (0.55 * exp(-far * 6) + 0.55 * beams * exp(-far * 2)));
    [loop] for (int i = 0; i < 64; ++i) {
        float3 k = rnd3(float2(i, 29));
        float age = time * (0.40 + 0.45 * k.y) + k.z, go = frac(age), a = (k.x + 0.381966 * floor(age)) * PI2;
        float2 u = float2(cos(a), sin(a)), p = d - u * (0.03 + 1.05 * go * go) * max(1, aspect * 0.8);
        float size = (0.0050 + 0.0115 * k.x * k.x) * smoothstep(0, 0.15, go) * (0.5 + go) + 1e-5, blink = 0.6 + 0.4 * sin(time * 9 + k.y * 40);
        float along = dot(p, u), tail = spot(dot(p, float2(-u.y, u.x)), size * 0.5) * smoothstep(-0.16 * go, 0, along) * step(along, 0);
        o = screened(o, lerp(float3(1, 0.82, 0.45), 1, k.z) * amount * smoothstep(1, 0.8, go) * (star4(p, size) * blink + 0.32 * tail));
    }

#elif EFFECT == 54  // blue beam slide: broad beams of blue light slide across at a slant
    float x = dot(d, normalize(float2(1, 0.42))), reach = 0.5 * aspect + 0.45;
    o = lerp(c, lerp(luma(c), c, 0.55) * float3(0.50, 0.66, 0.95), amount);
    [loop] for (int i = 0; i < 4; ++i) {
        float3 k = rnd3(float2(i, 13));
        float go = frac(time / 2.5 * (i == 2 ? 2 : 1) + i * 0.27), wide = 0.035 + 0.085 * k.x;
        float gap = x - lerp(-reach, reach, go) * (i % 2 ? -1 : 1), in1 = smoothstep(wide, wide * 0.55, abs(gap)), seen = smoothstep(0, 0.1, go) * smoothstep(1, 0.9, go);
        float3 bright = saturate(c * 1.25 + float3(0.02, 0.18, 0.42));
        o = lerp(o, bright, in1 * 0.72 * amount * seen);
        o = screened(o, amount * seen * (float3(0.10, 0.42, 1) * 0.60 * exp(-max(abs(gap) - wide, 0) * 11) + float3(0.55, 0.85, 1) * 0.9 * thread(abs(gap) - wide * 0.8, 0.0035)));
    }

#elif EFFECT == 55  // pixel splinter: the picture breaks into squares that fly off to the right, and gathers again
    static const float ROWS = 27;
    float t = frac(time / 2.5), front = lerp(1.35, 0.12, outAndBack(t) * amount);
    float2 cells = float2(round(ROWS * aspect), ROWS);
    float4 below = backdrop(d), shown = s;
    float2 here = floor(uv * cells);
    float loss = saturate((uv.x - front + 0.30 * (noise(here * 0.35) - 0.5) + 0.16 * (rnd(here) - 0.5)) * 5);
    shown = lerp(s, below, step(0.02, loss) * ease(amount * 20));
    [loop] for (int k = 12; k >= 0; --k) {         // squares from further left that have come this far
        float2 id = here - float2(k, 0);
        if (id.x < 0) continue;
        [loop] for (int j = -1; j <= 1; ++j) {
            float2 own = id + float2(0, j), mid = (own + 0.5) / cells;
            float3 r = rnd3(own + 7);
            float gone = saturate((mid.x - front + 0.30 * (noise(own * 0.35) - 0.5) + 0.16 * (rnd(own) - 0.5)) * 5 - 0.02);
            if (gone <= 0) continue;
            float2 fly = float2(gone * (1.5 + 9 * r.x * gone), (r.y - 0.5) * 2.2 * gone) ;
            float2 q = turned(uv * cells - own - 0.5 - fly, (r.z - 0.5) * 3 * gone) / max(1 - 0.75 * gone * r.y - 0.35 * gone, 0.05);
            float in1 = cover((max(abs(q.x), abs(q.y)) - 0.5) / ROWS) * smoothstep(1, 0.85, gone * (0.5 + 0.5 * r.z) + 0.35 * step(0.98, gone) * r.x);
            float4 look = small(mid + q / cells * (1 - gone), 0.4 / ROWS);
            look.rgb *= 1 + 0.35 * gone;
            shown = lerp(shown, float4(min(look.rgb, look.a), look.a), in1);
        }
    }
    return shown;

#elif EFFECT == 56  // slow wobble: the picture sways like jelly
    float t = time * PI2 / 2.5;
    float2 q = d;
    q.x += amount * (0.045 * sin(d.y * 5.0 + t) + 0.018 * sin(d.y * 11 - t));
    q.y += amount * (0.035 * sin(d.x * 4.2 + t + 1.3) + 0.014 * cos(d.x * 9 - t));
    q = turned(q, 0.030 * amount * sin(t)) / (1 + amount * (0.10 + 0.030 * sin(t + 0.8)));
    return mirrored(back(q));
)hlsl"
R"hlsl(
#elif EFFECT == 57  // love spam: messages full of hearts pile up faster than anybody can read them
    float pace = time / 0.42, go = frac(pace), last = floor(pace), unit = min(1.35, aspect * 1.25);
    float slide = ease(go * 3), high = 0.118 * unit;
    o = lerp(c, lerp(luma(c), c, 0.8) * float3(0.92, 0.74, 0.82), amount);
    [loop] for (int i = 9; i >= 0; --i) {
        float id = last - i;
        if (id < 0) continue;
        float3 k = rnd3(float2(id, 77));
        float grow = i == 0 ? 1 - exp(-go * 9) * cos(go * 16) : 1;
        float count = 1 + floor(k.x * 5), wide = (0.040 + 0.033 * count) * unit, side = k.y < 0.5 ? -1 : 1;
        float2 mid = float2(side * (0.5 * min(aspect, 1.35) - wide - 0.05 * unit), 0.5 - high * (i + slide) + 0.02 * unit), p = (d - mid) / max(grow, 0.02);
        float gap = box(p, float2(wide, 0.044 * unit), 0.040 * unit), seen = saturate(amount * 1.6);
        gap = min(gap, max(length(p - float2(side * (wide - 0.012 * unit), 0.022 * unit)) - 0.028 * unit, -length(p - float2(side * (wide + 0.022 * unit), 0.0)) + 0.030 * unit));
        float3 bubble = side > 0 ? lerp(float3(1, 0.36, 0.58), float3(1, 0.52, 0.70), p.y / 0.08 + 0.5) : float3(0.98, 0.95, 0.97);
        o *= 1 - 0.28 * seen * exp(-max(box(p - float2(0, 0.006), float2(wide, 0.044 * unit), 0.04 * unit), 0) * 60);
        o = lerp(o, bubble, cover(gap * grow) * seen);
        float slot = clamp(floor(p.x / (0.062 * unit) + 0.5 * count), 0, count - 1), beat = 1 + 0.10 * sin(time * 10 + slot * 1.3 + id);
        o = withHeart(o, p - float2((slot - 0.5 * count + 0.5) * 0.062 * unit, 0), 0.047 * unit * beat, side > 0 ? float3(1, 0.96, 0.98) : pinks(0.3 * k.z), seen);
    }
    [loop] for (int j = 0; j < 9; ++j) {           // and some that got away
        float3 k = rnd3(float2(j, 19));
        float up = frac(time * (0.30 + 0.25 * k.x) + k.y);
        float2 p = turned(d - float2((k.z - 0.5) * 0.8 * aspect + 0.03 * sin(time * 3 + j), 0.62 - 1.25 * up), 0.3 * sin(time * 2 + j));
        o = withHeart(o, p, (0.05 + 0.07 * k.y) * unit, pinks(k.x), smoothstep(0, 0.1, up) * smoothstep(1, 0.75, up) * amount);
    }

#elif EFFECT == 58  // pentagon turn: five-sided rings of the picture turn against each other and fall back into place
    float t = frac(time / 2.5), glow = 0;
    float4 shown = s;
    float2 q = d;
    bool found = false;
    [loop] for (int i = 0; i < 9 && !found; ++i) {
        float swing = outAndBack(saturate(t * 1.18 - 0.022 * i)) * amount, angle = swing * PI2 / 5 * (i % 2 ? -1.5 : 1.5);
        float2 p = turned(d, angle);
        float r = 0.10 * (i + 1), side = pentagon(p);
        if (side < r) {
            q = p * (1 + 0.10 * swing * (i % 2));
            glow = thread(r - side, 0.0025) * saturate(swing * 4);
            found = true;
        }
    }
    shown = mirrored(back(q));
    float dim = 1 - 0.18 * saturate(outAndBack(t) * amount * 3) * fmod(floor(pentagon(q) * 10), 2);
    return float4(min(shown.rgb * dim + glow * 0.8 * shown.a, shown.a), shown.a);

#elif EFFECT == 59  // diamond unfold: diamonds of the picture turn over one after another, from the middle outwards
    static const float SIZE = 0.21;
    float2 p = float2(d.x + d.y, d.x - d.y) / SIZE, id = floor(p + 0.5), f = p - id;
    float t = frac(time / 2.5), wait = 0.040 * (abs(id.x) + abs(id.y)) * min(1, 1.6 / max(aspect, 1 / aspect));
    float angle = ease((t - 0.06 - wait) * 2.6) * PI1, thin = max(abs(cos(angle)), 0.015), lift = sin(angle);
    float2 g = float2(f.x / thin, f.y) / lerp(1, 0.86, lift);
    float2 mid = id * SIZE, whole = (id + g) * SIZE;
    float4 look = mirrored(back(float2(whole.x + whole.y, whole.x - whole.y) / 2));
    float in1 = lerp(1, cover((max(abs(g.x) * thin, abs(g.y)) - 0.5 * float2(thin, 1).y) * SIZE * 0.7), step(0.01, lift));
    in1 *= abs(g.x) <= 0.5 || lift < 0.01 ? 1 : 0;
    float4 below = backdrop(d) * float4(1.1, 0.9, 1.3, 1);
    look.rgb *= 1 - 0.45 * lift + 0.55 * smoothstep(0.45, 0.5, max(abs(g.x), abs(g.y))) * lift;
    return lerp(s, lerp(below, float4(min(look.rgb, look.a), look.a), in1), ease(amount * 3));

#elif EFFECT == 60  // frosty snow: ice grows over the glass while it snows outside
    float grow = 0.5 + 0.5 * sin(time * PI2 / 2.5 - 1.2), rim = -outside(d);
    float2 w = d * 5 + 1.2 * float2(noise(d * 6), noise(d * 6 + 50));
    float fern = 1 - abs(2 * noise(w * 1.6) - 1), fine = 1 - abs(2 * noise(turned(w, 1.1) * 4.3 + 9) - 1), tiny = 1 - abs(2 * noise(turned(w, 2.3) * 11 + 5) - 1);
    float ice = pow(fern, 3) * 0.55 + pow(fine, 4) * 0.50 + pow(tiny, 5) * 0.35;
    float edge = smoothstep(0.30 + 0.10 * grow, 0.0, rim + 0.16 * (clouds(d * 4) - 0.5)) * saturate(amount * 1.4);
    float3 view = lerp(c, plain(blurred(uv, 0.018)), edge);
    o = lerp(c, lerp(luma(view), view, 0.62) * float3(0.86, 0.98, 1.16), amount);
    [loop] for (int i = 0; i < 6; ++i) {
        float scale = 17 - 2.4 * i;
        float2 p = d * scale + float2(0.7 * sin(time * 1.1 + i * 2.3) + i * 4.7 + time * 0.8, -time * (4.2 - 0.35 * i) + i * 5.9);
        float3 k = rnd3(floor(p) + i * 53);
        o = lerp(o, 1, saturate(1.5 * spot(length(frac(p) - 0.5 - (k.xy - 0.5) * 0.6) / scale, 0.0032 + 0.0013 * i)) * step(0.25, k.z) * amount * (1 - 0.5 * edge));
    }
    o = lerp(o, float3(0.90, 0.96, 1), saturate(edge * (0.28 + 0.95 * ice)));
    o = screened(o, edge * pow(noise(d * 120 + floor(time * 3)), 14) * 0.9);

#elif EFFECT == 61  // santa doodles: small chalk drawings for Christmas that cannot keep still
    float beat = tick(6), scale = 3.6;
    float2 hand = 0.030 * (float2(noise(d * 11 + beat * 3.1), noise(d * 11 + beat * 4.7 + 30)) - 0.5);
    o = lerp(c, lerp(luma(c), c, 0.75) * 0.66, amount);
    float2 p = d * scale + 0.5, id = floor(p);
    p.x += 0.5 * fmod(abs(id.y), 2);
    id = floor(p);
    float3 k = rnd3(id + 5);
    float born = 0.05 + 0.9 * k.y, age = max(time - born, 0), pop = 1 - exp(-age * 8) * cos(age * 13);
    float2 f = turned(frac(p) - 0.5 + 0.05 * float2(0, sin(time * PI2 / 1.25 + k.z * 6)), 0.30 * (k.x - 0.5) + 0.14 * sin(time * PI2 / 1.25 + k.y * 6)) / max(0.86 * pop, 0.01);
    int kind = (int)fmod(id.x + 2 * abs(id.y) + 60, 6);
    float gap = doodle(f + hand, kind) * 0.86 / scale;
    float3 tint = kind == 0 ? float3(0.45, 0.95, 0.50) : kind == 1 || kind == 4 ? float3(1, 0.38, 0.36) : kind == 2 ? float3(1, 0.86, 0.32) : kind == 3 ? float3(1, 0.70, 0.85) : float3(0.85, 0.96, 1);
    float chalk = smoothstep(0.0050 + misc.w, 0.0028, gap) * (0.72 + 0.28 * noise(d * 170));
    o = lerp(o, tint, chalk * saturate(amount * 1.3) * step(0.01, age));
    o = screened(o, tint * 0.22 * exp(-gap * 55) * amount * step(0.01, age));

#elif EFFECT == 62  // red night: everything sinks into red and black, with fog and a red moon
    float pulse = 0.5 + 0.5 * sin(time * PI2 / 2.5);
    float v = saturate((luma(c) - 0.45) * 1.35 + 0.45);
    float3 dark = lerp(float3(0.03, 0.0, 0.02), float3(0.92, 0.07, 0.09), pow(v, 1.3)) + float3(0.45, 0.30, 0.26) * smoothstep(0.75, 1, v);
    dark *= (0.80 + 0.34 * pulse) * (1.08 - 0.80 * corners(uv));
    float2 m = d - float2(0.33 * aspect, -0.30);
    float r = 0.095, far = length(m);
    float3 moon = float3(1, 0.36, 0.26) * (1.05 + 0.35 * clouds(m * 22 + 4)) * (0.75 + 0.25 * saturate(1 - far / r));
    dark = screened(dark, float3(1, 0.10, 0.08) * (0.50 + 0.25 * pulse) * exp(-max(far - r, 0) * 7));
    dark = lerp(dark, moon, cover(far - r) * 0.92);
    float fog = clouds(float2(d.x * 1.8 - time * 0.55, d.y * 3.6 + 0.3 * clouds(d * 3 + time * 0.3)));
    dark = screened(dark, float3(0.62, 0.05, 0.08) * smoothstep(0.35, 0.80, fog) * smoothstep(-0.30, 0.45, d.y));
    o = lerp(c, dark, amount);
)hlsl"
R"hlsl(
#elif EFFECT == 63  // heart shower: hearts pour down with bright trails
    o = lerp(c, screened(c * 0.86, float3(0.20, 0.02, 0.10)), amount);
    [loop] for (int i = 0; i < 6; ++i) {
        float across = 15 - 1.7 * i, size = 0.62 / across, lane = floor(d.x * across + i * 0.37);
        float3 k = rnd3(float2(lane, i * 13 + 3));
        float x = d.x - (lane + 0.5 - i * 0.37) / across, extent = 0.55 + 0.35 * k.x, y = (d.y + 0.5) / extent - time * (0.85 + 0.55 * k.y) + k.z * 7;
        float3 l = rnd3(float2(lane + 40, floor(y) + i * 17));
        float down = (frac(y) - 0.80) * extent, seen = step(l.x, 0.75 * amount);
        float trail = saturate(1 + down / (0.75 * extent)) * step(down, 0) * smoothstep(size * 0.26, 0, abs(x));
        o = screened(o, pinks(l.y) * trail * trail * 0.55 * seen);
        o = screened(o, float3(1, 0.30, 0.50) * 0.35 * exp(-max(heartAt(float2(x, down), size), 0) * 60) * seen * smoothstep(0.5, 0.3, abs(x) * across));
        o = withHeart(o, float2(x, down), size, pinks(l.y), seen);
    }

#elif EFFECT == 64  // cube revolve: the picture is one side of a large cube that rolls on to the next
    float beat = time / 1.25, go = frac(beat), turn = ease((go - 0.12) / 0.74), away = sin(turn * PI1);
    float4 cube1 = 0;
    [loop] for (int k = 0; k < 4; ++k)
        cube1 += 0.25 * revolving(d + (float2(k % 2, k / 2) - 0.5) * 0.5 * misc.w * step(0.001, away), turn * PI1 / 2, away * lerp(0.35, 0.95, amount) * max(aspect, 0.8), 0.20 * away * amount);
    return lerp(s, onto(backdrop(d), cube1), ease(amount * 4) * step(1e-4, away));

#elif EFFECT == 65  // disco flash: a mirror ball throws spots of coloured light about
    float beat = frac(time * 1.6), hit = exp(-beat * 3), hue = floor(time * 1.6) * 0.17;
    o = lerp(c, lerp(luma(c), c, 0.75) * float3(0.52, 0.44, 0.66), amount);
    float2 ball = float2(0, -0.36), q = d - ball;
    float far = length(q), way = atan2(q.y, q.x) / PI2, r = 0.095;
    [loop] for (int i = 0; i < 3; ++i) {           // spots, in rings about the ball
        float2 p = float2((way + time * (0.030 + 0.018 * i) * (i % 2 ? -1 : 1)) * (16 + 5 * i), log(max(far, 0.02)) * (3.0 + 0.8 * i) - time * 0.12 + i * 3.3);
        p.y += 0.5 * fmod(floor(p.x), 2);
        float n = 16 + 5 * i;
        float2 cell = float2(floor(p.x) - n * floor(floor(p.x) / n), floor(p.y));
        float3 k = rnd3(cell + i * 19);
        float disc = smoothstep(0.36, 0.20, length((frac(p) - 0.5) * float2(1, 0.8)));
        o = screened(o, rainbow(k.x + hue) * disc * step(0.30, k.y) * amount * smoothstep(0.10, 0.25, far) * (0.45 + 0.45 * hit) * exp(-far * 0.5));
    }
    float beams = pow(noise(float2(cos(way * PI2), sin(way * PI2)) * 6 + time * 0.9), 3);
    o = screened(o, rainbow(way * 2 + hue) * beams * exp(-far * 2.2) * amount * (0.6 + 0.7 * hit));
    float in1 = cover(far - r) * saturate(amount * 3);
    float3 n = float3(q / r, sqrt(max(1 - dot(q, q) / (r * r), 1e-6)));      // never 0, or atan2 has no result
    float2 tile = float2(atan2(n.x, n.z) * 4.5 + time * 1.3, asin(clamp(n.y, -1, 1)) * 5);
    float3 glass = 0.16 + 0.75 * pow(rnd(floor(tile) + floor(time * 4) * 0.13), 2) * (0.6 + 0.4 * n.z);
    glass = lerp(glass, glass * (0.5 + rainbow(rnd(floor(tile) + 9) + hue)), 0.6);
    float2 grout = abs(frac(tile) - 0.5);
    glass *= 1 - 0.75 * smoothstep(0.40, 0.48, max(grout.x, grout.y));
    o = lerp(o, 0.55, cover(abs(q.x) - 0.0025) * step(q.y, 0) * saturate(amount * 3));
    o = lerp(o, glass * (0.55 + 0.6 * n.z), in1);
    o = screened(o, amount * 0.8 * star4(q - float2(-0.035, -0.035), 0.010 * (0.7 + 0.6 * hit)));

#elif EFFECT == 66  // heart portal 2: a heart opens onto the same place again, and again behind that, with a whirling rim
    float t = time / 2.5, go = frac(t), size = (0.66 + 0.03 * sin(time * PI2 / 1.25)) * min(1, aspect * 1.25) * lerp(0.6, 1, amount);
    float way = atan2(d.y, d.x), h = heartAt(d, size), on = ease(amount * 3);
    float2 u = float2(cos(way), sin(way));
    float4 deep = 0;
    [loop] for (int i = 0; i < 2; ++i) {           // two pictures that come closer; one fades in as the other goes
        float g = frac(t + 0.5 * i), w = 0.5 - 0.5 * cos(g * PI2);
        deep += w * mirrored(back(turned(d, 0.55 * (g - 0.5)) / lerp(0.45, 1.9, g)));
    }
    float3 l = plain(deep);
    l = lerp(l, luma(l) * float3(1.2, 0.55, 0.95) + float3(0.08, 0, 0.08), 0.35) * smoothstep(0.02, -0.16, h * 0.8 - 0.03);
    float flame = noise(u * 3.5 + float2(time * 1.6, -time * 1.1)) * 0.6 + noise(u * 8 + float2(-time * 2.3, time * 1.7)) * 0.4;
    float2 pull = d * (1 + 0.12 * amount * exp(-max(h, 0) * 9));
    s = mirrored(back(pull));
    o = plain(s) * lerp(1, 0.62, amount);
    float in1 = cover(h) * on;
    o = lerp(o, l, in1);
    s.a = lerp(s.a, deep.a, in1);
    float rim = exp(-abs(h) * lerp(70, 22, flame)), core = thread(h, 0.0045);
    o = screened(o, on * (lerp(float3(1, 0.12, 0.45), float3(0.70, 0.25, 1), 0.5 + 0.5 * sin(way * 2 - time * PI2 / 1.25)) * rim * (0.55 + 0.9 * flame) + float3(1, 0.80, 0.92) * core));
    [loop] for (int j = 0; j < 22; ++j) {          // sparks drawn in
        float3 k = rnd3(float2(j, 87));
        float g = frac(time * (0.5 + 0.4 * k.x) + k.y), a = k.z * PI2 + g * 1.4;
        o = screened(o, float3(1, 0.65, 0.88) * on * spot(length(d - float2(cos(a), sin(a)) * lerp(0.85, 0.30, g) * size), 0.0045) * smoothstep(0, 0.2, g) * smoothstep(1, 0.8, g) * 1.4);
    }

#elif EFFECT == 67  // hearts scatter: hearts burst out of the middle and tumble down
    o = lerp(c, screened(c, float3(0.16, 0.02, 0.08)), amount);
    [loop] for (int b = 1; b >= 0; --b) {
        float turn = floor(time / 1.25) - b, go = (frac(time / 1.25) + b) * 1.25;
        if (turn < 0) continue;
        [loop] for (int i = 0; i < 26; ++i) {
            float3 k = rnd3(float2(i, 101 + turn)), l = rnd3(float2(i + 50, 101 + turn));
            float2 v = float2(cos(k.x * PI2), sin(k.x * PI2) - 0.35) * (0.25 + 0.75 * k.y) * float2(max(aspect, 0.7) * 0.62, 0.62);
            float2 p = d - v * (1 - exp(-go * 3)) - float2(0, 0.30 * go * go);
            float size = (0.045 + 0.075 * k.z * k.z) * (1 - exp(-go * 12)) * smoothstep(2.5, 1.9, go) + 1e-4;
            if (dot(p, p) < size * size * 2) o = withHeart(o, turned(p, (l.x - 0.5) * 5 * go + (l.y - 0.5)), size, pinks(l.z), saturate(amount * 1.6) * step(i, 4 + 26 * amount));
        }
    }
    float blow = frac(time / 1.25);
    o = screened(o, float3(1, 0.45, 0.62) * amount * 0.75 * exp(-blow * 6) * exp(-length(d) * 5));
)hlsl"
R"hlsl(
#elif EFFECT == 68  // heart merge: two hearts with the picture in them meet, become one and grow until they fill everything
    float t = frac(time / 2.5), near1 = ease(t / 0.42), merge = ease((t - 0.36) / 0.16), grow = pow(saturate((t - 0.62) / 0.33), 2.2);
    float unit = min(1, aspect * 0.8), beat = 1 + 0.07 * sin(t * PI2 * 4) * (1 - grow), size = lerp(0.34, 0.50, merge) * unit * beat * smoothstep(0, 0.10, t) + 9 * grow + 1e-3;
    float apart = lerp(0.62 * aspect, 0, near1) + 0.085 * unit * (1 - merge) * near1;
    float2 up = float2(0, 0.05 * sin(near1 * PI1));
    float left = heartAt(turned(d + float2(apart, 0) + up, -0.20 * (1 - merge)), size), right = heartAt(turned(d - float2(apart, 0) + up, 0.20 * (1 - merge)), size);
    float soft = 0.07 * unit, m = saturate(0.5 + 0.5 * (right - left) / soft), h = lerp(right, left, m) - soft * m * (1 - m) * (1 - merge);
    float4 below = backdrop(d);
    below.rgb = lerp(below.rgb, (luma(below.rgb) * float3(1.7, 0.5, 0.95) + float3(0.24, 0.04, 0.13)) * below.a, 0.8);
    below = lerp(s, below, ease(t * 14));
    float3 b = plain(below), l = c, tint = left < right ? float3(1.14, 0.84, 0.92) : float3(0.98, 0.84, 1.12);
    l = lerp(l, l * tint + 0.03, (1 - merge) * 0.9);
    float shine = exp(-pow((t - 0.47) / 0.07, 2));
    b = screened(b, float3(1, 0.35, 0.60) * (0.75 * exp(-max(h, 0) * 16) + 0.55 * shine * exp(-length(d) * 2.5)) * ease(t * 14));
    float3 mix1 = lerp(b, l, cover(h));
    mix1 = lerp(mix1, float3(1, 0.93, 0.96), smoothstep(0.011, 0.006, abs(h + 0.004)) * (1 - ease(grow * 3)) * ease(t * 14));
    o = lerp(c, mix1, ease(amount * 3));
    s.a = lerp(s.a, lerp(below.a, s.a, cover(h)), ease(amount * 3));

#elif EFFECT == 69  // planet rings: the picture is wrapped round a planet with rings, among the stars
    float unit = min(1, aspect * 0.66), r = 0.255 * unit * lerp(0.85, 1.08, amount), on = ease(amount * 4);
    float2 p = turned(d - float2(0, 0.012 * sin(time * PI2 / 2.5)), 0.30);
    float3 space = plain(blurred(back(d / 1.2), 0.07)) * float3(0.20, 0.18, 0.34);
    space += float3(0.10, 0.05, 0.18) * clouds(d * 3 + time * 0.05);
    [loop] for (int i = 0; i < 3; ++i) {
        float2 g = d * (14 + 9 * i) + float2(time * (0.5 + 0.3 * i), 0) + i * 5;
        float3 k = rnd3(floor(g) + i * 7);
        space = screened(space, spot(length(frac(g) - 0.5 - (k.xy - 0.5) * 0.7) / (14 + 9 * i), 0.0022 + 0.0020 * k.x) * 1.6 * step(0.80, k.z) * (0.5 + 0.5 * sin(time * 3 + k.y * 40)));
    }
    float far = length(p) / r;
    float2 e = float2(p.x, p.y / 0.27) / r;
    float ring = length(e), band = smoothstep(1.32, 1.36, ring) * smoothstep(2.28, 2.20, ring) * (1 - 0.85 * smoothstep(0.03, 0.01, abs(ring - 1.86)));
    float around = atan2(e.y, e.x);
    float groove = 0.55 + 0.45 * noise(float2(ring * 26, 3)), dust = 0.80 + 0.35 * noise(float2(ring * 9, 0) + 7 * float2(cos(around - time * 0.9), sin(around - time * 0.9)));
    float3 stuff = lerp(float3(0.96, 0.78, 0.55), float3(0.72, 0.60, 0.95), saturate((ring - 1.3))) * groove * dust * 1.15;
    stuff *= 1 - 0.80 * step(p.y, 0) * smoothstep(1.02, 0.92, abs(p.x + 0.25 * r) / r);                            // the shadow of the planet
    float3 n = float3(p / r, sqrt(max(1 - far * far, 1e-6)));                                           // never 0, or atan2 has no result
    float2 globe = float2(0.5 + (atan2(n.x, n.z) / PI1 + time / 2.5) * 0.9 / max(aspect, 1), 0.5 + asin(clamp(n.y, -1, 1)) / PI1);
    float3 land = plain(small(1 - abs(1 - fmod(abs(globe), 2)), misc.w * 2.2));
    float light = saturate(dot(n, normalize(float3(-0.55, -0.45, 0.70))));
    land = land * (0.10 + 1.10 * light) + float3(0.35, 0.50, 1) * 0.45 * pow(saturate(1 - n.z), 3) * (0.3 + light);
    space = screened(space, float3(0.35, 0.50, 1) * 0.42 * exp(-max(far - 1, 0) * 7));
    space = lerp(space, stuff, band * 0.88 * step(p.y, 0));
    space = lerp(space, land, cover((far - 1) * r));
    space = lerp(space, stuff, band * 0.88 * step(0, p.y));
    o = lerp(c, space, on);

#elif EFFECT == 70  // grid shear: rows and columns of squares slide and lean in turn
    float beat = time / 1.25, go = frac(beat), move = outAndBack(go) * amount;
    bool rows = fmod(floor(beat), 2) < 1;
    float2 cells = float2(round(5 * aspect), 5), p = uv * cells, id = floor(p), f = frac(p) - 0.5;
    float side = fmod(abs(rows ? id.y : id.x), 2) ? -1 : 1, lean = side * move;
    float2 q = uv + (rows ? float2(lean * (0.55 + 0.55 * f.y), 0) : float2(0, lean * (0.55 + 0.55 * f.x))) / cells * 1.7;
    float2 along = frac(q * cells), across = f + 0.5;
    s = mirrored(q);
    float net = gridLines(rows ? float2(along.x, across.y) : float2(across.x, along.y), float2(aspect, 1) / cells, 0.002);
    float shade = fmod(floor(q.x * cells.x) + floor(q.y * cells.y) + 40, 2);
    o = plain(s) * (1 - 0.30 * shade * saturate(move * 3)) + net * 0.75 * saturate(move * 3);

#elif EFFECT == 71  // glow wings: a pair of wings made of light beats behind the middle of the picture
    float flap = sin(time * PI2 / 1.25), unit = min(1, aspect * 0.72);
    o = lerp(c, lerp(luma(c), c, 0.8) * float3(0.62, 0.66, 0.82), amount);
    float2 m = float2(abs(d.x), d.y - 0.02 * flap) / unit - float2(0.035, 0.02);
    float3 light = 0;
    float solid = 0;
    [loop] for (int i = 0; i < 15; ++i) {
        float n = i % 8, row1 = i / 8, extent = (row1 ? 0.36 : 0.70) - (row1 ? 0.024 : 0.052) * n, angle = -0.98 + 0.20 * n + 0.10 * row1 + 0.16 * flap * (1 - 0.07 * n);
        float2 p = turned(m, -angle);
        p.y += 0.55 * p.x * p.x - 0.10 * p.x;     // feathers bend down
        float x = saturate(p.x / extent), wide = (row1 ? 0.028 : 0.034) * pow(sin(PI1 * pow(x, 0.75) * 0.97 + 0.05), 0.8);
        float gap = (p.x < 0 || p.x > extent) ? length(p - float2(clamp(p.x, 0, extent), 0)) : abs(p.y) - wide;
        float in1 = smoothstep(0.006, -0.008, gap) * step(0, p.x) * step(p.x, extent);
        solid = max(solid, in1 * (0.30 + 0.35 * smoothstep(-0.020, 0, gap) + 0.30 * thread(p.y, 0.003)));
        light += lerp(float3(1, 0.86, 0.55), float3(0.60, 0.80, 1), x) * 0.042 * exp(-max(gap, 0) * 24);
    }
    float3 glow = light * (0.85 + 0.25 * flap) + lerp(float3(1, 0.96, 0.82), float3(0.78, 0.90, 1), saturate(length(m) * 1.8)) * solid * 1.15;
    glow += float3(1, 0.88, 0.62) * 0.16 * exp(-length(d) * 7);
    [loop] for (int j = 0; j < 3; ++j) {           // down floating off
        float2 g = d * (6 + 3 * j) + float2(0.5 * sin(time + j * 2 + d.y * 4), time * (0.9 + 0.4 * j)) + j * 9;
        float3 k = rnd3(floor(g) + j * 67);
        glow += float3(1, 0.92, 0.72) * spot(length(frac(g) - 0.5 - (k.xy - 0.5) * 0.6) / (6 + 3 * j), 0.0045) * step(0.5, k.z) * exp(-length(d) * 1.2) * 1.4;
    }
    o = screened(o, glow * amount);

#elif EFFECT == 72  // flame shockwave: a ring of fire runs outwards and pushes the picture before it
    float go = frac(time / 1.25), far = length(d) + 1e-5, reach = 0.5 * length(float2(aspect, 1)), front = (1 - pow(1 - go, 1.7)) * (reach + 0.28), fade = smoothstep(1, 0.70, go) * smoothstep(0, 0.05, go);
    float2 u = d / far;
    float x = far - front, push = exp(-pow(x / 0.085, 2)) * fade;
    s = mirrored(back(d - u * push * 0.13 * amount));
    c = plain(s);
    float lick = clouds(u * 4 + float2(0, far * 5 - time * 5)) * 0.6 + clouds(u * 9 + float2(far * 7 - time * 7, 3)) * 0.4;
    float behind = max(-x, 0), ahead = max(x, 0);
    float heat = saturate(exp(-ahead * 26) * exp(-behind * 6.5) * 1.55 + (lick - 0.52) * 2.1 * exp(-ahead * 16) * exp(-behind * 3.6)) * fade * saturate(amount * 1.5);
    float3 fire = lerp(lerp(float3(0.70, 0.07, 0.01), float3(1, 0.44, 0.05), smoothstep(0.08, 0.45, heat)), float3(1, 0.94, 0.66), smoothstep(0.50, 0.98, heat));
    float scorch = smoothstep(0.05, -0.25, x) * fade;
    o = lerp(c, c * float3(0.66, 0.46, 0.40), scorch * amount);
    o = screened(o, float3(1, 0.38, 0.08) * amount * fade * 0.55 * exp(-abs(x) * 6));
    o = lerp(o, fire, smoothstep(0.02, 0.42, heat));

#elif EFFECT == 73  // red lacquer: thick red gloss runs down over the picture
    float t = time * 0.55;
    float2 p = float2(d.x, d.y * 0.55 - t * 0.35);
    static const float2 STEP = float2(0.006, 0);
    float3 high;                                   // of the paint, here and a little to the right and below
    [unroll] for (int i = 0; i < 3; ++i) {
        float2 q = d + (i == 1 ? STEP.xy : i == 2 ? STEP.yx : 0);
        float2 g = float2(q.x, q.y * 0.55 - t * 0.35);
        float run = noise(float2(q.x * 5 + 3, 1)) * 0.65 + noise(float2(q.x * 13, 8)) * 0.35;
        float tip = -0.62 + (1.05 * run + 0.20 * sin(time * PI2 / 2.5 + run * 9) * run + 0.28) * lerp(0.25, 1.05, amount);
        float body = smoothstep(0.0, 0.085, tip - q.y);                                                             // rounded towards the drops
        high[i] = body * (0.65 + 0.35 * clouds(g * 3.2 + 0.7 * clouds(g * 2.1 + 5))) + 0.05 * run * body;
    }
    float3 n = normalize(float3(high.x - high.y, high.x - high.z, 0.026));
    float body = smoothstep(0.02, 0.16, high.x);
    float3 paint = lerp(float3(0.20, 0.0, 0.012), float3(0.84, 0.015, 0.045), saturate(0.30 + 0.75 * dot(n, normalize(float3(0.4, 0.6, 0.6)))));
    float gloss = pow(saturate(dot(n, normalize(float3(-0.45, -0.60, 0.70)))), 22), window1 = smoothstep(0.80, 0.90, dot(n, normalize(float3(0.55, -0.35, 0.75))));
    paint += 0.95 * gloss + float3(0.30, 0.10, 0.10) * window1 + 0.09 * luma(plain(small(uv + n.xy * 0.12, 0.02)));
    o = lerp(c, lerp(luma(c), c, 0.6) * float3(1.12, 0.66, 0.66), 0.7 * amount);
    o *= 1 - 0.35 * saturate(amount * 2) * (1 - body) * smoothstep(0.0, 0.02, high.x);
    o = lerp(o, saturate(paint), body * saturate(amount * 2));
#endif
)hlsl";

} // namespace fw
