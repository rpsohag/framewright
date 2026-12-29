#include "sounds/Synth.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace fw::synth {
namespace {

struct Pan {
    double l, r;
    explicit Pan(double p) : l(std::cos((std::clamp(p, -1.0, 1.0) + 1) * std::numbers::pi / 4)), r(std::sin((std::clamp(p, -1.0, 1.0) + 1) * std::numbers::pi / 4)) {}
};

int at(double seconds) { return int(std::lround(seconds * kRate)); }
/// Factor per sample for a fall of 60 dB in `seconds`.
double decayRate(double seconds) { return std::exp(-6.9078 / (std::max(1e-4, seconds) * kRate)); }

/// Smooths the jump of a saw or square, which would otherwise alias.
double blep(double phase, double step)
{
    if (phase < step) {
        const double t = phase / step;
        return t + t - t * t - 1;
    }
    if (phase > 1 - step) {
        const double t = (phase - 1) / step;
        return t * t + t + t + 1;
    }
    return 0;
}

double oscillator(Wave w, double phase, double step)
{
    switch (w) {
    case Wave::Sine: return std::sin(phase * kTau);
    case Wave::Triangle: return 4 * std::abs(phase - 0.5) - 1;
    case Wave::Saw: return 2 * phase - 1 - blep(phase, step);
    case Wave::Square: return (phase < 0.5 ? 1 : -1) + blep(phase, step) - blep(std::fmod(phase + 0.5, 1.0), step);
    }
    return 0;
}

} // namespace

double hz(double note) { return 440 * std::pow(2.0, (note - 69) / 12); }

void Bus::add(const Bus& other, double gain)
{
    const int n = std::min(frames(), other.frames());
    for (int i = 0; i < n; ++i) add(i, other.l[std::size_t(i)] * gain, other.r[std::size_t(i)] * gain);
}

void Filter::set(double cutoff, double q)
{
    const double g = std::tan(std::numbers::pi * std::clamp(cutoff, 10.0, kRate * 0.45) / kRate);
    m_k = 1 / q;
    m_a1 = 1 / (1 + g * (g + m_k));
    m_a2 = g * m_a1;
    m_a3 = g * m_a2;
}

void Filter::run(double x)
{
    const double v3 = x - m_s2;
    m_band = m_a1 * m_s1 + m_a2 * v3;
    m_low = m_s2 + m_a2 * m_s1 + m_a3 * v3;
    m_s1 = 2 * m_band - m_s1;
    m_s2 = 2 * m_low - m_s2;
    m_high = x - m_k * m_band - m_low;
}

// ---- instruments ----

void play(Bus& bus, double t, double length, double note, double gain, const Patch& p, double pan)
{
    const int first = at(t), held = at(length), total = held + at(p.release);
    struct Voice {
        double phase, ratio;
        Pan pan;
    };
    std::vector<Voice> voices;
    Noise random(std::uint32_t(note * 31 + t * 1000) + 7);
    for (int v = 0; v < p.voices; ++v) {
        const double place = p.voices > 1 ? 2.0 * v / (p.voices - 1) - 1 : 0; // -1 to 1
        voices.push_back({p.voices > 1 ? random.range(0, 1) : p.wave == Wave::Triangle ? 0.25 : 0, std::pow(2.0, place * p.detune / 24), Pan(pan + place * p.width)});
    }
    const double level = gain / std::sqrt(double(p.voices)), base = hz(note);
    Filter left, right;
    double env = 0, step = 0;
    for (int i = 0; i < total; ++i) {
        const double s = double(i) / kRate;
        if (i % 16 == 0) {
            const double cutoff = p.cutoff * std::pow(2.0, p.sweep * std::exp(-s / p.sweepTime * 3));
            left.set(cutoff, p.q);
            right.set(cutoff, p.q);
            const double bend = p.vibrato > 0 ? p.vibrato * std::min(1.0, s / 0.4) * std::sin(kTau * 5.2 * s) : 0;
            step = base * std::pow(2.0, bend / 12) / kRate;
        }
        if (i < held) env = s < p.attack ? s / p.attack : p.sustain + (1 - p.sustain) * std::exp(-(s - p.attack) / p.decay * 3);
        const double fade = i < held ? 1 : 1 - double(i - held) / double(total - held);
        double l = 0, r = 0;
        for (auto& v : voices) {
            const double d = step * v.ratio, x = oscillator(p.wave, v.phase, d);
            l += x * v.pan.l;
            r += x * v.pan.r;
            v.phase += d;
            if (v.phase >= 1) v.phase -= 1;
        }
        left.run(l);
        right.run(r);
        const double g = level * env * fade * fade;
        bus.add(first + i, left.low() * g, right.low() * g);
    }
}

void pluck(Bus& bus, double t, double length, double note, double gain, double brightness, double pan)
{
    // Karplus-Strong: a burst of noise runs round a delay line and loses its top on every pass.
    const double period = kRate / hz(note);
    const double blend = 0.5 - 0.42 * brightness; // delays by `blend` samples, which is taken off the line
    const int whole = int(period - blend);
    const double fraction = period - blend - whole;
    std::vector<double> line(std::size_t(whole) + 2);
    Noise noise(std::uint32_t(note * 97 + t * 4800) + 3);
    Filter tone;
    tone.set(700 + 6500 * brightness);
    double mean = 0;
    for (auto& x : line) {
        tone.run(noise());
        x = tone.low();
        mean += x / double(line.size());
    }
    for (auto& x : line) x -= mean;
    const int first = at(t), held = at(length), total = held + at(0.08);
    const double keep = std::pow(10.0, -3 * period / kRate / 3.2); // 60 dB in 3.2 s, before the damping
    const Pan place(pan);
    double before = 0;
    std::size_t pos = 0;
    for (int i = 0; i < total; ++i) {
        const std::size_t n = line.size();
        const double a = line[(pos + n - std::size_t(whole)) % n], b = line[(pos + n - std::size_t(whole) - 1) % n];
        const double x = a + (b - a) * fraction;
        const double y = keep * ((1 - blend) * x + blend * before);
        before = x;
        line[pos] = y;
        pos = (pos + 1) % n;
        const double fade = i < held ? std::min(1.0, i / 40.0) : 1 - double(i - held) / (total - held);
        bus.add(first + i, y * gain * fade * place.l * 2, y * gain * fade * place.r * 2);
    }
}

void electricPiano(Bus& bus, double t, double length, double note, double gain, double pan)
{
    const int first = at(t), held = at(length), total = held + at(0.25);
    const double w = kTau * hz(note) / kRate, body = decayRate(4.5), tine = decayRate(0.5);
    double a = 1, b = 1;
    for (int i = 0; i < total; ++i) {
        const double x = std::sin(w * i + (0.9 * a + 0.5 * b) * std::sin(w * i)) + 0.22 * b * std::sin(w * 7 * i + 0.4 * std::sin(w * i));
        const double tremolo = 0.18 * std::sin(kTau * 4.3 * (t + double(i) / kRate));
        const Pan place(pan + tremolo);
        const double g = gain * a * std::min(1.0, i / 120.0) * (i < held ? 1 : 1 - double(i - held) / (total - held));
        bus.add(first + i, x * g * place.l, x * g * place.r);
        a *= body;
        b *= tine;
    }
}

void piano(Bus& bus, double t, double length, double note, double gain, double pan)
{
    constexpr int kPartials = 9;
    const int first = at(t), held = at(length), total = held + at(0.35);
    const double f = hz(note);
    struct Partial { // a decaying rotation, which is much cheaper than calling sin() for every sample
        double x, y, turnX, turnY;
    };
    std::vector<Partial> partials;
    for (int n = 1; n <= kPartials; ++n) {
        const double freq = f * n * std::sqrt(1 + 0.0004 * n * n); // strings are stiff, so overtones run sharp
        if (freq > 15000) break;
        // Low notes are richer and ring longer.
        const double level = std::pow(double(n), -1.15 - (note - 48) / 60), rate = decayRate((9 - (note - 40) / 9) / (0.6 + 0.4 * n)), w = kTau * freq / kRate;
        partials.push_back({level * std::cos(n * 0.7), level * std::sin(n * 0.7), rate * std::cos(w), rate * std::sin(w)});
    }
    const Pan place(pan);
    Noise noise(std::uint32_t(note) + 11);
    Filter knock;
    knock.set(900);
    for (int i = 0; i < total; ++i) {
        double x = 0;
        for (auto& p : partials) {
            x += p.y;
            const double turned = p.x * p.turnX - p.y * p.turnY;
            p.y = p.x * p.turnY + p.y * p.turnX;
            p.x = turned;
        }
        knock.run(i < 1500 ? noise() * std::exp(-i / 250.0) : 0);
        x += knock.low() * 0.35;
        const double g = 0.5 * gain * std::min(1.0, i / 60.0) * (i < held ? 1 : std::pow(1 - double(i - held) / (total - held), 2));
        bus.add(first + i, x * g * place.l, x * g * place.r);
    }
}

void bell(Bus& bus, double t, double note, double gain, double ring, double pan)
{
    static constexpr std::array<std::array<double, 3>, 5> kModes{{{1, 1, 1}, {2.0, 0.45, 0.7}, {3.01, 0.3, 0.45}, {4.17, 0.2, 0.3}, {6.24, 0.1, 0.16}}}; // ratio, level, share of the ring
    const int first = at(t), total = at(ring);
    const Pan place(pan);
    for (const auto& [ratio, level, share] : kModes) {
        const double w = kTau * hz(note) * ratio / kRate, rate = decayRate(ring * share);
        if (w > 2.4) continue;
        double a = level * gain * 0.6;
        for (int i = 0; i < total; ++i) {
            const double x = std::sin(w * i) * a * std::min(1.0, i / 30.0);
            bus.add(first + i, x * place.l, x * place.r);
            a *= rate;
        }
    }
}

void mallet(Bus& bus, double t, double note, double gain, double pan)
{
    // Marimba bars are tuned so that the second mode is two octaves up.
    const int first = at(t), total = at(0.9);
    const Pan place(pan);
    const double w = kTau * hz(note) / kRate, slow = decayRate(0.9), fast = decayRate(0.18);
    double a = gain, b = gain * 0.4;
    for (int i = 0; i < total; ++i) {
        const double x = (std::sin(w * i) * a + std::sin(w * 4 * i) * b) * std::min(1.0, i / 25.0);
        bus.add(first + i, x * place.l, x * place.r);
        a *= slow;
        b *= fast;
    }
}

void thump(Bus& bus, double t, double gain, double from, double to, double fall, double decay, double pan)
{
    const int first = at(t), total = at(decay);
    const Pan place(pan);
    const double rate = decayRate(decay);
    double phase = 0, a = gain;
    for (int i = 0; i < total; ++i) {
        phase += (to + (from - to) * std::exp(-double(i) / kRate / fall * 3)) / kRate;
        const double x = std::sin(phase * kTau) * a * std::min(1.0, i / 24.0);
        bus.add(first + i, x * place.l, x * place.r);
        a *= rate;
    }
}

void burst(Bus& bus, double t, double gain, double centre, double q, double decay, std::uint32_t seed, double pan, double attack)
{
    const int first = at(t), rise = std::max(1, at(attack)), total = rise + at(decay);
    const Pan place(pan);
    Noise noise(seed);
    Filter f;
    f.set(centre, q);
    const double rate = decayRate(decay);
    double a = gain;
    for (int i = 0; i < total; ++i) {
        f.run(noise());
        const double x = f.band() * a * std::min(1.0, double(i) / rise);
        bus.add(first + i, x * place.l, x * place.r);
        if (i > rise) a *= rate;
    }
}

void kick(Bus& bus, double t, double gain)
{
    thump(bus, t, gain, 170, 48, 0.09, 0.42);
    burst(bus, t, gain * 0.35, 3000, 0.7, 0.02, 5);
}

void snare(Bus& bus, double t, double gain, std::uint32_t seed)
{
    thump(bus, t, gain * 0.55, 260, 185, 0.05, 0.16);
    burst(bus, t, gain * 0.8, 2300, 0.5, 0.2, seed);
    burst(bus, t, gain * 0.45, 6500, 0.6, 0.14, seed + 1);
}

void clap(Bus& bus, double t, double gain, std::uint32_t seed)
{
    for (int i = 0; i < 3; ++i) burst(bus, t + i * 0.011, gain * 0.7, 1400, 1.1, 0.03, seed + std::uint32_t(i), i * 0.3 - 0.3);
    burst(bus, t + 0.033, gain, 1300, 0.9, 0.22, seed + 9);
}

void hat(Bus& bus, double t, double gain, double decay, std::uint32_t seed, double pan)
{
    burst(bus, t, gain, 9500, 0.9, decay, seed, pan);
    burst(bus, t, gain * 0.5, 13000, 1.5, decay * 0.7, seed + 50, pan);
}

// ---- processing ----

void reverb(const Bus& in, Bus& out, double seconds, double gain, double damping)
{
    // Eight delay lines feeding each other through a Householder matrix.
    static constexpr std::array<int, 8> kLengths{1493, 1787, 2137, 2477, 2851, 3251, 3691, 4201};
    std::array<std::vector<double>, 8> lines;
    std::array<double, 8> keep{}, dull{};
    std::array<std::size_t, 8> pos{};
    for (std::size_t n = 0; n < 8; ++n) {
        lines[n].assign(std::size_t(kLengths[n]), 0);
        keep[n] = std::pow(10.0, -3.0 * kLengths[n] / (seconds * kRate));
    }
    constexpr int kPreDelay = 900;
    const int frames = std::min(in.frames(), out.frames());
    for (int i = 0; i < frames; ++i) {
        const double l = i >= kPreDelay ? in.l[std::size_t(i - kPreDelay)] : 0, r = i >= kPreDelay ? in.r[std::size_t(i - kPreDelay)] : 0;
        std::array<double, 8> x{};
        double sum = 0;
        for (std::size_t n = 0; n < 8; ++n) {
            dull[n] += (1 - damping) * (lines[n][pos[n]] - dull[n]);
            x[n] = dull[n] * keep[n];
            sum += x[n];
        }
        double wl = 0, wr = 0;
        for (std::size_t n = 0; n < 8; ++n) {
            const bool left = n % 2 == 0;
            const double sign = n % 4 < 2 ? 1 : -1;
            (left ? wl : wr) += x[n] * sign;
            lines[n][pos[n]] = x[n] - sum / 4 + (left ? l : r) * sign * 0.5;
            pos[n] = (pos[n] + 1) % lines[n].size();
        }
        out.add(i, wl * gain, wr * gain);
    }
}

void echo(const Bus& in, Bus& out, double delay, double feedback, double gain)
{
    const auto n = std::size_t(at(delay));
    std::vector<double> a(n), b(n);
    Filter fa, fb;
    fa.set(3500);
    fb.set(3500);
    std::size_t pos = 0;
    for (int i = 0; i < std::min(in.frames(), out.frames()); ++i) {
        fa.run(a[pos]);
        fb.run(b[pos]);
        out.add(i, fa.low() * gain, fb.low() * gain);
        a[pos] = (in.l[std::size_t(i)] + in.r[std::size_t(i)]) / 2 + fb.low() * feedback;
        b[pos] = fa.low() * feedback;
        pos = (pos + 1) % n;
    }
}

void pump(Bus& bus, const std::vector<double>& times, double depth, double recover)
{
    std::vector<float> gain(std::size_t(bus.frames()), 1.0f);
    for (const double t : times)
        for (int i = -96; i < at(recover); ++i) {
            const int k = at(t) + i;
            if (k < 0 || k >= bus.frames()) continue;
            const double open = i < 0 ? -i / 96.0 : std::pow(double(i) / at(recover), 1.5);
            gain[std::size_t(k)] = std::min(gain[std::size_t(k)], float(1 - depth * (1 - open)));
        }
    for (std::size_t i = 0; i < gain.size(); ++i) {
        bus.l[i] *= gain[i];
        bus.r[i] *= gain[i];
    }
}

static void filterBus(Bus& bus, double cutoff, bool high)
{
    for (auto* side : {&bus.l, &bus.r}) {
        Filter f;
        f.set(cutoff);
        for (auto& x : *side) {
            f.run(x);
            x = float(high ? f.high() : f.low());
        }
    }
}
void lowpass(Bus& bus, double cutoff) { filterBus(bus, cutoff, false); }
void highpass(Bus& bus, double cutoff) { filterBus(bus, cutoff, true); }

void wobble(Bus& bus, double depth, double rate)
{
    for (auto* side : {&bus.l, &bus.r}) {
        const auto in = *side;
        for (std::size_t i = 0; i < in.size(); ++i) {
            const double s = double(i) / kRate;
            const double back = depth / 1000 * kRate * (1.2 + 0.7 * std::sin(kTau * rate * s) + 0.3 * std::sin(kTau * rate * 2.7 * s + 1));
            const double p = std::max(0.0, double(i) - back);
            const auto k = std::size_t(p);
            const double f = p - double(k);
            (*side)[i] = float(in[k] * (1 - f) + in[std::min(k + 1, in.size() - 1)] * f);
        }
    }
}

void master(Bus& bus, double loudness)
{
    highpass(bus, 28);
    for (auto* side : {&bus.l, &bus.r}) { // a little more shine above 4 kHz
        Filter f;
        f.set(4000);
        for (auto& x : *side) {
            f.run(x);
            x = float(x + 0.5 * f.high());
        }
    }
    // Average level of the louder half, so quiet intros do not push the rest up.
    std::vector<double> blocks;
    constexpr int kBlock = kRate / 2;
    for (int b = 0; b + kBlock <= bus.frames(); b += kBlock) {
        double sum = 0;
        for (int i = b; i < b + kBlock; ++i) sum += double(bus.l[std::size_t(i)]) * bus.l[std::size_t(i)] + double(bus.r[std::size_t(i)]) * bus.r[std::size_t(i)];
        blocks.push_back(sum / (2 * kBlock));
    }
    std::sort(blocks.begin(), blocks.end());
    double mean = 0;
    for (std::size_t i = blocks.size() / 2; i < blocks.size(); ++i) mean += blocks[i] / double(blocks.size() - blocks.size() / 2);
    const double gain = mean > 0 ? loudness / std::sqrt(mean) : 1;
    // Look-ahead limiter: the gain is already down when a peak arrives, so nothing distorts.
    constexpr double kCeiling = 0.89;
    constexpr int kAhead = 144;
    const int n = bus.frames();
    std::vector<float> want(std::size_t(n), 1.0f);
    for (int i = 0; i < n; ++i) {
        const double x = gain * std::max(std::abs(bus.l[std::size_t(i)]), std::abs(bus.r[std::size_t(i)]));
        if (x > kCeiling) want[std::size_t(i)] = float(kCeiling / x);
    }
    double held = 1;
    for (int i = n - 1; i >= 0; --i) { // backwards: ramp down before the peak
        held = std::min(double(want[std::size_t(i)]), held + (1 - held) / kAhead + 1e-5);
        want[std::size_t(i)] = float(held);
    }
    held = 1;
    for (int i = 0; i < n; ++i) { // forwards: slow recovery after it
        held = std::min(double(want[std::size_t(i)]), held + (1 - held) / (0.12 * kRate));
        bus.l[std::size_t(i)] = float(bus.l[std::size_t(i)] * gain * held);
        bus.r[std::size_t(i)] = float(bus.r[std::size_t(i)] * gain * held);
    }
}

void normalize(Bus& bus, double peak)
{
    double top = 0;
    for (int i = 0; i < bus.frames(); ++i) top = std::max({top, double(std::abs(bus.l[std::size_t(i)])), double(std::abs(bus.r[std::size_t(i)]))});
    if (top <= 0) return;
    for (auto* side : {&bus.l, &bus.r})
        for (auto& x : *side) x = float(x * peak / top);
}

void soften(Bus& bus, double in, double out)
{
    const int a = std::max(1, at(in)), b = std::max(1, at(out)), n = bus.frames();
    for (int i = 0; i < n; ++i) {
        const double g = std::min(1.0, double(i) / a) * std::min(1.0, double(n - 1 - i) / b);
        bus.l[std::size_t(i)] = float(bus.l[std::size_t(i)] * g);
        bus.r[std::size_t(i)] = float(bus.r[std::size_t(i)] * g);
    }
}

} // namespace fw::synth
