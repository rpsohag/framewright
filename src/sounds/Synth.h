#pragma once

#include <cstdint>
#include <numbers>
#include <vector>

/// A small offline synthesizer. Everything the built-in sound library contains is made with it, so there are no recordings
/// to ship or to license. Deterministic: the same call always gives the same samples.
namespace fw::synth {

inline constexpr int kRate = 48000;
inline constexpr double kTau = 2 * std::numbers::pi;

[[nodiscard]] double hz(double note); ///< MIDI note number to frequency; 69 = A4 = 440 Hz

/// A stereo buffer of fixed length. Anything written past its ends is dropped.
class Bus {
public:
    explicit Bus(double seconds) : l(std::size_t(seconds * kRate + 0.5)), r(l.size()) {}
    [[nodiscard]] int frames() const { return int(l.size()); }
    void add(int i, double left, double right)
    {
        if (i < 0 || i >= frames()) return;
        l[std::size_t(i)] += float(left);
        r[std::size_t(i)] += float(right);
    }
    void add(const Bus& other, double gain = 1);
    std::vector<float> l, r;
};

/// White noise, -1 to 1.
class Noise {
public:
    explicit Noise(std::uint32_t seed) : m_s(seed * 2654435761u | 1u) {}
    double operator()()
    {
        m_s ^= m_s << 13;
        m_s ^= m_s >> 17;
        m_s ^= m_s << 5;
        return double(m_s) / 2147483647.5 - 1;
    }
    double range(double lo, double hi) { return lo + ((*this)() + 1) / 2 * (hi - lo); }

private:
    std::uint32_t m_s;
};

/// State variable filter; stays stable while the cutoff moves.
class Filter {
public:
    void set(double cutoff, double q = 0.707);
    void run(double x);
    [[nodiscard]] double low() const { return m_low; }
    [[nodiscard]] double band() const { return m_band * m_k; } ///< unity gain at the centre
    [[nodiscard]] double high() const { return m_high; }

private:
    double m_k = 1.414, m_a1 = 0, m_a2 = 0, m_a3 = 0, m_s1 = 0, m_s2 = 0, m_low = 0, m_band = 0, m_high = 0;
};

// ---- instruments: each adds one note or hit to a bus. Times in seconds, pan -1 to 1. ----

enum class Wave { Sine, Triangle, Saw, Square };

struct Patch {
    Wave wave = Wave::Saw;
    int voices = 1;
    double detune = 0.15; ///< semitones between the outermost voices
    double width = 0.7;   ///< stereo spread of the voices
    double attack = 0.005, decay = 0.2, sustain = 0.7, release = 0.1;
    double cutoff = 18000, sweep = 0, sweepTime = 0.2; ///< the filter starts `sweep` octaves above the cutoff
    double q = 0.707;
    double vibrato = 0; ///< semitones
};
void play(Bus& bus, double t, double length, double note, double gain, const Patch& patch, double pan = 0);
void pluck(Bus& bus, double t, double length, double note, double gain, double brightness, double pan = 0); ///< plucked string
void electricPiano(Bus& bus, double t, double length, double note, double gain, double pan = 0);
void piano(Bus& bus, double t, double length, double note, double gain, double pan = 0);
void bell(Bus& bus, double t, double note, double gain, double ring, double pan = 0);
void mallet(Bus& bus, double t, double note, double gain, double pan = 0);

/// A sine that falls from one frequency to another; kicks, toms, booms.
void thump(Bus& bus, double t, double gain, double from, double to, double fall, double decay, double pan = 0);
/// Noise through a band-pass with an exponential decay; hats, claps, ticks.
void burst(Bus& bus, double t, double gain, double centre, double q, double decay, std::uint32_t seed, double pan = 0, double attack = 0.0005);
void kick(Bus& bus, double t, double gain);
void snare(Bus& bus, double t, double gain, std::uint32_t seed);
void clap(Bus& bus, double t, double gain, std::uint32_t seed);
void hat(Bus& bus, double t, double gain, double decay, std::uint32_t seed, double pan = 0);

// ---- processing ----

void reverb(const Bus& in, Bus& out, double seconds, double gain, double damping = 0.35);
void echo(const Bus& in, Bus& out, double delay, double feedback, double gain); ///< alternates between left and right
/// Dips the level at each time and lets it recover: the "pumping" under a kick drum.
void pump(Bus& bus, const std::vector<double>& times, double depth, double recover);
void lowpass(Bus& bus, double cutoff);
void highpass(Bus& bus, double cutoff);
void wobble(Bus& bus, double depth, double rate); ///< slow pitch drift, like an old tape; depth in ms

/// Final steps for music: removes rumble, sets the loudness and rounds off peaks.
void master(Bus& bus, double loudness = 0.14);
/// For effects: scales the loudest sample to `peak`.
void normalize(Bus& bus, double peak = 0.8);
/// Short ramps, so the sound neither starts nor ends with a click.
void soften(Bus& bus, double in, double out);

} // namespace fw::synth
