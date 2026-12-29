#include "sounds/Recipes.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace fw::recipes {
namespace {

using namespace synth;

/// Noise through a band-pass whose centre, level and position follow curves of 0..1 over the whole length.
void sweep(Bus& bus, std::uint32_t seed, double q, const std::function<double(double)>& centre, const std::function<double(double)>& level, const std::function<double(double)>& pan)
{
    Noise left(seed), right(seed + 1);
    Filter a, b;
    double g = 0, pl = 0, pr = 0;
    for (int i = 0; i < bus.frames(); ++i) {
        const double x = double(i) / bus.frames();
        if (i % 16 == 0) {
            a.set(centre(x), q);
            b.set(centre(x) * 1.04, q);
            g = level(x);
            const double p = (std::clamp(pan(x), -1.0, 1.0) + 1) * std::numbers::pi / 4;
            pl = std::cos(p);
            pr = std::sin(p);
        }
        a.run(left());
        b.run(right());
        bus.add(i, a.band() * g * pl, b.band() * g * pr);
    }
}

/// Rises to 1 at `top` and falls again; higher `sharp` means a narrower peak.
double hump(double x, double top, double sharp)
{
    return x < top ? std::pow(x / top, sharp) : std::pow((1 - x) / (1 - top), sharp);
}

double glide(double x, double from, double to) { return from * std::pow(to / from, x); }

/// Adds room to a dry effect and sets its level.
Bus finish(const Bus& dry, double room, double amount, double peak = 0.8, double tail = 0.08)
{
    Bus out(double(dry.frames()) / kRate);
    out.add(dry);
    if (amount > 0) reverb(dry, out, room, amount);
    highpass(out, 25);
    normalize(out, peak);
    soften(out, 0.0008, tail);
    return out;
}

} // namespace

// ---- transitions ----

Bus whoosh(double seconds)
{
    Bus b(seconds);
    const auto level = [](double x) { return hump(x, 0.45, 2.4); };
    const auto pan = [](double x) { return x * 1.6 - 0.8; };
    sweep(b, 10, 1.1, [](double x) { return 350 + 2600 * hump(x, 0.45, 1.6); }, level, pan);
    sweep(b, 12, 0.8, [](double x) { return 1500 + 5500 * hump(x, 0.45, 1.6); }, [&](double x) { return level(x) * 0.35; }, pan);
    return finish(b, 0.8, 0.2);
}

Bus quickSwish(double seconds)
{
    Bus b(seconds);
    const auto level = [](double x) { return hump(x, 0.35, 2.2); };
    sweep(b, 20, 1.4, [](double x) { return 1400 + 5200 * hump(x, 0.35, 1.2); }, level, [](double x) { return 0.7 - x * 1.4; });
    return finish(b, 0.4, 0.12);
}

Bus deepPass(double seconds)
{
    Bus b(seconds);
    const auto level = [](double x) { return hump(x, 0.5, 3); };
    const auto pan = [](double x) { return x * 1.8 - 0.9; };
    sweep(b, 30, 1.2, [](double x) { return 110 + 420 * hump(x, 0.5, 2); }, level, pan);
    sweep(b, 32, 0.8, [](double x) { return 500 + 1200 * hump(x, 0.5, 2); }, [&](double x) { return level(x) * 0.3; }, pan);
    return finish(b, 1.6, 0.3, 0.85, 0.3);
}

Bus riser(double seconds)
{
    Bus b(seconds);
    const auto level = [](double x) { return x < 0.985 ? std::pow(x, 2.2) : (1 - x) / 0.015; };
    sweep(b, 40, 1.6, [](double x) { return glide(x, 300, 9000); }, level, [](double x) { return std::sin(x * 40) * 0.5 * x; });
    double p1 = 0, p2 = 0;
    for (int i = 0; i < b.frames(); ++i) {
        const double x = double(i) / b.frames(), f = glide(x, 110, 880);
        p1 += f / kRate;
        p2 += f * 1.506 / kRate;
        const double pulse = 0.65 + 0.35 * std::sin(kTau * 18 * x * x * seconds);
        const double s = (std::sin(kTau * p1) + 0.6 * std::sin(kTau * p2) + 0.3 * std::sin(kTau * p1 * 2)) * level(x) * pulse * 0.16;
        b.add(i, s, s);
    }
    return finish(b, 1.2, 0.15, 0.8, 0.02);
}

Bus reverseSwell(double seconds)
{
    // A struck chord with a long tail, played backwards.
    Bus dry(seconds), out(seconds);
    burst(dry, 0, 0.5, 6000, 0.4, 1.4, 50);
    for (const double pitch : {57.0, 64.0, 69.0, 76.0}) bell(dry, 0, pitch, 0.25, 2.2, std::sin(pitch));
    out.add(dry);
    reverb(dry, out, 3, 0.7);
    std::reverse(out.l.begin(), out.l.end());
    std::reverse(out.r.begin(), out.r.end());
    normalize(out, 0.8);
    soften(out, 0.3, 0.012);
    return out;
}

Bus impact(double seconds)
{
    Bus b(seconds);
    thump(b, 0, 1, 150, 34, 0.16, 1.9);
    thump(b, 0, 0.5, 420, 90, 0.05, 0.35);
    burst(b, 0, 0.8, 1100, 0.4, 0.22, 60);
    burst(b, 0, 0.35, 260, 0.5, 0.9, 61);
    return finish(b, 2.6, 0.45, 0.92, 0.6);
}

Bus subDrop(double seconds)
{
    Bus b(seconds);
    double phase = 0;
    for (int i = 0; i < b.frames(); ++i) {
        const double x = double(i) / b.frames();
        phase += glide(std::pow(x, 0.7), 130, 28) / kRate;
        const double s = std::tanh(1.6 * std::sin(kTau * phase)) * std::min(1.0, i / 400.0) * std::pow(1 - x, 0.8);
        b.add(i, s, s);
    }
    return finish(b, 1, 0, 0.85, 0.3);
}

Bus glitch(double seconds)
{
    Bus b(seconds);
    Noise n(70);
    for (double t = 0; t < seconds - 0.1;) {
        const double length = n.range(0.012, 0.075), f = std::pow(2.0, n.range(7.5, 12)), pan = n() * 0.8;
        const int kind = int(n.range(0, 3)), hold = int(n.range(6, 40));
        double held = 0;
        for (int i = 0; i < int(length * kRate); ++i) {
            const double s = double(i) / kRate;
            if (i % hold == 0) held = n(); // crushed noise
            const double x = kind == 0 ? held : kind == 1 ? (std::sin(kTau * f * s) > 0 ? 0.6 : -0.6) : std::sin(kTau * f * s * (1 + s * 14));
            const double g = 0.6 * std::min({1.0, i / 20.0, (length * kRate - i) / 20.0});
            b.add(int(t * kRate) + i, x * g * (1 - pan) / 2, x * g * (1 + pan) / 2);
        }
        t += length + (n() > 0.2 ? n.range(0.01, 0.06) : 0);
    }
    return finish(b, 0.3, 0.05, 0.6, 0.02);
}

// ---- interface ----

Bus click(double seconds)
{
    Bus b(seconds);
    burst(b, 0, 1, 2600, 2.5, 0.014, 80);
    thump(b, 0, 0.5, 1900, 900, 0.004, 0.02);
    burst(b, 0.045, 0.35, 3600, 2.5, 0.012, 81);
    return finish(b, 0.2, 0, 0.6, 0.01);
}

Bus pop(double seconds)
{
    Bus b(seconds);
    double phase = 0;
    for (int i = 0; i < b.frames(); ++i) {
        const double s = double(i) / kRate;
        phase += (320 + 900 * std::min(1.0, s / 0.05)) / kRate; // a bubble rises in pitch as it bursts
        const double x = std::sin(kTau * phase) * std::min(1.0, i / 40.0) * std::exp(-s * 48);
        b.add(i, x, x);
    }
    return finish(b, 0.3, 0.05, 0.75, 0.03);
}

Bus ding(double seconds)
{
    Bus b(seconds);
    bell(b, 0, 88, 1, 1.9);
    return finish(b, 1.4, 0.15, 0.7, 0.3);
}

Bus notification(double seconds)
{
    Bus b(seconds);
    bell(b, 0, 79, 0.7, 0.9, -0.15);
    bell(b, 0.13, 84, 0.9, 1.1, 0.15);
    return finish(b, 0.9, 0.15, 0.7, 0.2);
}

Bus success(double seconds)
{
    Bus b(seconds);
    const double notes[] = {72, 76, 79, 84};
    for (int i = 0; i < 4; ++i) {
        bell(b, i * 0.095, notes[i], i == 3 ? 0.9 : 0.6, i == 3 ? 1.5 : 0.6, i * 0.2 - 0.3);
        mallet(b, i * 0.095, notes[i], 0.5, i * 0.2 - 0.3);
    }
    return finish(b, 1.2, 0.2, 0.75, 0.3);
}

Bus wrong(double seconds)
{
    Bus b(seconds);
    const Patch buzz{.wave = Wave::Square, .voices = 2, .detune = 0.3, .width = 0.2, .attack = 0.004, .sustain = 1, .release = 0.03, .cutoff = 1500};
    for (const auto& [t, length] : {std::pair{0.0, 0.14}, std::pair{0.2, 0.34}}) {
        play(b, t, length, 46, 0.6, buzz);
        play(b, t, length, 52, 0.4, buzz);
    }
    return finish(b, 0.3, 0.05, 0.6, 0.04);
}

Bus coin(double seconds)
{
    Bus b(seconds);
    const Patch chip{.wave = Wave::Square, .attack = 0.002, .decay = 0.5, .sustain = 0, .release = 0.02, .cutoff = 7000};
    play(b, 0, 0.075, 83, 0.6, {.wave = Wave::Square, .attack = 0.002, .sustain = 1, .release = 0.005, .cutoff = 7000});
    play(b, 0.08, 0.62, 88, 0.6, chip);
    bell(b, 0.08, 100, 0.25, 0.7);
    return finish(b, 0.4, 0.06, 0.55, 0.08);
}

Bus typing(double seconds)
{
    Bus b(seconds);
    Noise n(90);
    int word = 0;
    std::uint32_t key = 0;
    for (double t = 0.04; t < seconds - 0.2; ++key) {
        const bool space = ++word > int(n.range(4, 9));
        const double g = n.range(0.6, 1), pan = space ? 0 : n() * 0.4, tone = space ? 900 : n.range(1700, 3000);
        burst(b, t, g, tone, 1.6, 0.022, key * 3 + 1, pan);
        thump(b, t, g * (space ? 0.7 : 0.35), space ? 240 : 380, space ? 130 : 210, 0.02, 0.05, pan);
        burst(b, t + n.range(0.05, 0.08), g * 0.35, tone * 1.35, 2, 0.014, key * 3 + 2, pan); // key comes back up
        t += space ? n.range(0.16, 0.3) : n.range(0.075, 0.17);
        if (space) word = 0;
    }
    return finish(b, 0.25, 0.1, 0.6, 0.05);
}

Bus shutter(double seconds)
{
    Bus b(seconds);
    burst(b, 0, 1, 3200, 0.9, 0.03, 100, -0.1);
    thump(b, 0, 0.6, 420, 160, 0.012, 0.06);
    sweep(b, 101, 2.2, [](double x) { return 2600 + 1200 * x; }, [](double x) { return x > 0.06 && x < 0.3 ? 0.12 : 0; }, [](double) { return 0.0; });
    burst(b, 0.105, 0.9, 2300, 0.9, 0.045, 102, 0.1);
    thump(b, 0.105, 0.5, 320, 130, 0.012, 0.07);
    return finish(b, 0.3, 0.1, 0.75, 0.05);
}

// ---- real life ----

Bus applause(double seconds)
{
    Bus b(seconds);
    Noise n(110);
    for (std::uint32_t person = 0; person < 70; ++person) {
        const double tone = n.range(750, 2100), rate = n.range(0.19, 0.3), pan = n() * 0.95, g = std::pow(n.range(0.25, 1), 2);
        const double stop = seconds * n.range(0.55, 0.97);
        for (double t = n.range(0, 0.55); t < stop; t += rate * n.range(0.92, 1.08))
            burst(b, t, g * n.range(0.6, 1) * std::min(1.0, (stop - t) / 1.2 + 0.25), tone, 1.5, n.range(0.02, 0.04), std::uint32_t(t * 7919) + person * 131, pan);
    }
    return finish(b, 1.5, 0.4, 0.8, 0.9);
}

Bus drumRoll(double seconds)
{
    Bus b(seconds);
    Noise n(120);
    const double end = seconds - 1.3;
    for (double t = 0; t < end; t += 0.036 * n.range(0.9, 1.1)) {
        const double g = (0.16 + 0.4 * std::pow(t / end, 1.8)) * n.range(0.75, 1);
        thump(b, t, g * 0.35, 230, 185, 0.03, 0.07);
        burst(b, t, g * 0.8, 2700, 0.5, 0.07, std::uint32_t(t * 5000), n() * 0.2);
    }
    snare(b, end, 0.8, 121);
    kick(b, end, 0.8);
    burst(b, end, 0.5, 7500, 0.4, 1.1, 122);
    return finish(b, 1, 0.2, 0.85, 0.3);
}

Bus heartbeat(double seconds)
{
    Bus b(seconds);
    for (double t = 0.05; t < seconds - 0.6; t += 0.92) {
        thump(b, t, 1, 78, 46, 0.06, 0.26);
        thump(b, t, 0.3, 150, 90, 0.03, 0.09);
        thump(b, t + 0.27, 0.7, 88, 54, 0.05, 0.2);
        thump(b, t + 0.27, 0.22, 165, 100, 0.03, 0.08);
    }
    return finish(b, 0.5, 0.12, 0.9, 0.2);
}

Bus clockTicking(double seconds)
{
    Bus b(seconds);
    int i = 0;
    for (double t = 0.05; t < seconds - 0.2; t += 0.5, ++i) {
        const bool tick = i % 2 == 0;
        burst(b, t, 1, tick ? 3600 : 2700, 5, 0.022, tick ? 130 : 131);
        thump(b, t, 0.35, tick ? 1250 : 980, tick ? 1100 : 850, 0.01, 0.04);
        burst(b, t + 0.028, 0.3, 4600, 5, 0.012, 132);
    }
    return finish(b, 0.5, 0.15, 0.6, 0.1);
}

Bus rain(double seconds)
{
    Bus b(seconds);
    Noise n(140);
    sweep(b, 141, 0.35, [](double) { return 4200.0; }, [](double x) { return 0.2 + 0.02 * std::sin(x * 31); }, [](double) { return 0.0; });
    sweep(b, 143, 0.5, [](double) { return 700.0; }, [](double x) { return 0.09 + 0.015 * std::sin(x * 23 + 1); }, [](double) { return 0.0; });
    for (double t = 0; t < seconds - 0.05; t += n.range(0.001, 0.014)) // single drops near by
        burst(b, t, std::pow(n.range(0.15, 0.8), 3), n.range(1500, 7500), 3, n.range(0.004, 0.016), std::uint32_t(t * 48000), n() * 0.9);
    Bus out = finish(b, 0.6, 0.08, 0.6);
    soften(out, 0.7, 1);
    return out;
}

Bus wind(double seconds)
{
    Bus b(seconds);
    const auto gust = [seconds](double x, double shift) {
        const double t = x * seconds + shift;
        return 0.5 + 0.28 * std::sin(t * 0.9) + 0.16 * std::sin(t * 2.3 + 1) + 0.06 * std::sin(t * 5.1 + 2);
    };
    sweep(b, 150, 2.6, [&](double x) { return 260 + 620 * gust(x, 0); }, [&](double x) { return 0.8 * std::pow(gust(x, 0), 1.4); }, [&](double x) { return std::sin(x * 9) * 0.4; });
    sweep(b, 152, 5, [&](double x) { return 700 + 900 * gust(x, 1.5); }, [&](double x) { return 0.3 * std::pow(gust(x, 1.5), 2.5); }, [&](double x) { return -std::sin(x * 7) * 0.6; });
    sweep(b, 154, 0.6, [](double) { return 160.0; }, [&](double x) { return 0.5 * gust(x, 0.4); }, [](double) { return 0.0; });
    Bus out = finish(b, 1.5, 0.15, 0.7);
    soften(out, 1, 1.4);
    return out;
}

Bus thunder(double seconds)
{
    Bus b(seconds);
    Noise n(160);
    for (int i = 0; i < 7; ++i) burst(b, 0.02 + i * n.range(0.03, 0.06), 0.9 - i * 0.09, n.range(500, 2600), 0.5, n.range(0.08, 0.3), 161 + std::uint32_t(i), n() * 0.6); // the crack
    sweep(b, 170, 0.6, [](double x) { return glide(std::min(1.0, x * 1.5), 420, 70); },
          [](double x) { return 3.2 * std::min(1.0, x * 40) * std::pow(1 - x, 2.4) * (0.65 + 0.35 * std::sin(x * 34 + std::sin(x * 53) * 1.6)); }, [](double x) { return std::sin(x * 8) * 0.5; });
    Bus out = finish(b, 3.5, 0.5, 0.92, 1.5);
    return out;
}

Bus waterDrop(double seconds)
{
    Bus b(seconds);
    const auto drop = [&](double t, double f, double g) {
        double phase = 0;
        for (int i = 0; i < int(0.16 * kRate); ++i) {
            const double s = double(i) / kRate;
            phase += (f + f * 5 * std::pow(s, 0.9)) / kRate;
            const double x = std::sin(kTau * phase) * std::min(1.0, i / 60.0) * std::exp(-s * 34) * g;
            b.add(int(t * kRate) + i, x, x);
        }
    };
    drop(0, 680, 1);
    drop(0.09, 1150, 0.35);
    return finish(b, 1.6, 0.35, 0.7, 0.3);
}

} // namespace fw::recipes
