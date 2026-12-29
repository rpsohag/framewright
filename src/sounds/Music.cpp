#include "sounds/Recipes.h"

#include <cmath>
#include <vector>

// Original pieces, written for Framewright. Positions are in beats; notes are MIDI numbers (60 = middle C).
namespace fw::recipes {
namespace {

using namespace synth;

struct Note {
    double beat;
    double pitch;
    double length = 0.5;
};
using Chord = std::vector<double>;

/// Beats to seconds. Swing delays every second eighth note.
struct Clock {
    double bpm;
    double swing = 0;
    [[nodiscard]] double operator()(double beat) const
    {
        const double inBeat = beat - std::floor(beat);
        return (beat + (inBeat > 0.45 && inBeat < 0.55 ? swing : 0)) * 60 / bpm;
    }
    [[nodiscard]] double length(double beats) const { return beats * 60 / bpm; }
};

/// Slightly uneven levels, so repeated notes do not sound stamped.
double human(Noise& n, double amount = 0.12) { return 1 + n() * amount; }

} // namespace

/// Acoustic guitar, claps and a marimba tune in G.
Bus sunnyDay(double seconds)
{
    const Clock at{118};
    Bus guitar(seconds), drums(seconds), bass(seconds), tune(seconds), pad(seconds), wet(seconds);
    Noise n(1);
    const Chord chords[] = {{43, 50, 55, 59, 62, 67}, {50, 57, 62, 66}, {40, 47, 52, 55, 59, 64}, {48, 52, 55, 60, 64}};
    const double roots[] = {31, 38, 28, 36};
    constexpr int kBars = 28;
    struct Stroke { double beat, gain; bool up; };
    const Stroke strokes[] = {{0, 1, false}, {1, 0.75, false}, {1.5, 0.5, true}, {2.5, 0.6, true}, {3, 0.8, false}, {3.5, 0.5, true}};
    const Note motif[] = {{0, 71}, {0.5, 74}, {1.5, 74}, {2, 76, 1}, {3, 74}, {4, 69}, {4.5, 74}, {5.5, 74}, {6, 78, 1}, {7, 76},
                          {8, 79}, {8.5, 78}, {9.5, 76}, {10, 74, 1}, {11, 71}, {12, 72}, {12.5, 76}, {13.5, 74}, {14, 72, 1}, {15, 74}};
    for (int bar = 0; bar < kBars; ++bar) {
        const double b = bar * 4;
        const auto& chord = chords[bar % 4];
        const bool verse = bar >= 4 && bar < 20, chorus = (bar >= 12 && bar < 20) || bar >= 24, full = verse || chorus;
        for (const auto& s : strokes) {
            const int count = int(chord.size());
            for (int k = 0; k < count; ++k) {
                if (s.up && k < count - 4) continue; // up-strokes catch only the high strings
                const int order = s.up ? count - 1 - k : k;
                pluck(guitar, at(b + s.beat) + order * 0.009, at.length(s.beat == 1.5 ? 0.95 : 1.1), chord[std::size_t(k)], 0.42 * s.gain * human(n), s.up ? 0.62 : 0.5, k * 0.12 - 0.35);
            }
        }
        if (full) {
            for (const double x : {0.0, 1.5, 2.0, 3.5}) play(bass, at(b + x), at.length(x == 1.5 || x == 3.5 ? 0.45 : 1.2), roots[bar % 4] + 12, x == 0 ? 0.42 : 0.34,
                                                              {.wave = Wave::Triangle, .attack = 0.006, .decay = 0.5, .sustain = 0.6, .release = 0.06, .cutoff = 700, .sweep = 1});
            for (const double x : {0.0, 2.0, 2.5}) kick(drums, at(b + x), x == 2.5 ? 0.45 : 0.75);
            for (int k = 0; k < 8; ++k) hat(drums, at(b + k * 0.5), (k % 2 ? 0.11 : 0.06) * human(n, 0.2), 0.05, std::uint32_t(bar * 16 + k), 0.25);
        }
        if (chorus) {
            for (const double x : {1.0, 3.0}) clap(drums, at(b + x), 0.42, std::uint32_t(bar * 7 + int(x)));
            for (std::size_t k = chord.size() - 3; k < chord.size(); ++k)
                play(pad, at(b), at.length(3.9), chord[k] + 12, 0.055, {.wave = Wave::Saw, .voices = 5, .detune = 0.25, .attack = 0.25, .sustain = 1, .release = 0.3, .cutoff = 2400});
        } else if (bar >= 2) {
            clap(drums, at(b + 3), 0.2, std::uint32_t(bar * 7));
        }
    }
    for (const int start : {8, 12, 16, 24})
        for (const auto& m : motif) {
            mallet(tune, at(start * 4 + m.beat), m.pitch, 0.24 * human(n), 0.15);
            if (start >= 16) mallet(tune, at(start * 4 + m.beat), m.pitch + 12, 0.09, -0.3);
        }
    for (std::size_t k = 0; k < 6; ++k) pluck(guitar, at(kBars * 4) + double(k) * 0.02, 2.6, chords[0][k], 0.5, 0.5, double(k) * 0.12 - 0.3);
    mallet(tune, at(kBars * 4), 79, 0.26);
    kick(drums, at(kBars * 4), 0.7);

    Bus out(seconds);
    Bus send(seconds);
    send.add(guitar, 0.25);
    send.add(tune, 0.5);
    send.add(drums, 0.12);
    send.add(pad, 0.4);
    reverb(send, wet, 1.3, 0.5);
    for (const auto* bus : {&guitar, &drums, &bass, &tune, &pad, &wet}) out.add(*bus);
    master(out);
    soften(out, 0.002, 0.8);
    return out;
}

/// Slow swung drums, electric piano and tape noise. ii-V-I-vi in C.
Bus lateNight(double seconds)
{
    const Clock at{78, 0.09};
    Bus keys(seconds), drums(seconds), bass(seconds), tune(seconds), dust(seconds), wet(seconds);
    Noise n(2);
    const Chord chords[] = {{53, 57, 60, 64}, {53, 57, 59, 64}, {52, 55, 59, 62}, {55, 59, 60, 64}};
    const double roots[] = {38, 43, 36, 33};
    const Note phrases[2][8] = {{{1, 76, 0.5}, {1.5, 79, 0.9}, {2.5, 81, 1.4}, {5, 79, 0.5}, {5.5, 76, 1.4}, {9.5, 74, 0.5}, {10, 76, 1.8}, {13, 72, 2}},
                                {{0.5, 81, 0.5}, {1, 79, 0.9}, {2, 76, 1.4}, {4.5, 74, 0.5}, {5, 76, 1.8}, {9, 79, 0.9}, {10, 74, 1.8}, {13, 69, 2.2}}};
    constexpr int kBars = 18;
    for (int bar = 0; bar < kBars; ++bar) {
        const double b = bar * 4;
        const auto& chord = chords[bar % 4];
        for (std::size_t k = 0; k < chord.size(); ++k) {
            const double roll = double(k) * 0.012, pan = double(k) * 0.2 - 0.3;
            electricPiano(keys, at(b) + roll, at.length(2.2), chord[k], 0.2 * human(n), pan);
            electricPiano(keys, at(b + 2.5) + roll, at.length(1.3), chord[k], 0.14 * human(n), pan);
        }
        if (bar >= 2) {
            const Patch round{.wave = Wave::Sine, .attack = 0.01, .decay = 0.8, .sustain = 0.6, .release = 0.1};
            play(bass, at(b), at.length(1.6), roots[bar % 4], 0.5, round);
            play(bass, at(b + 2.5), at.length(1.0), roots[bar % 4] + (bar % 2 ? 7 : 0), 0.4, round);
        }
        if (bar >= 4 && bar != 11) {
            kick(drums, at(b), 0.6);
            kick(drums, at(b + 2.5), 0.45);
            if (bar % 4 == 3) kick(drums, at(b + 1.75), 0.3);
            for (const double x : {1.0, 3.0}) snare(drums, at(b + x) + 0.012, 0.3, std::uint32_t(bar * 9 + int(x))); // a touch late
            for (int k = 0; k < 8; ++k) hat(drums, at(b + k * 0.5), (k % 2 ? 0.05 : 0.09) * human(n, 0.25), 0.045, std::uint32_t(bar * 8 + k), 0.2);
        }
        if (bar >= 4 && bar % 4 == 0 && bar + 4 <= kBars)
            for (const auto& m : phrases[bar / 4 % 2]) electricPiano(tune, at(b + m.beat), at.length(m.length), m.pitch, 0.13 * human(n), 0.1);
    }
    for (std::size_t k = 0; k < 4; ++k) electricPiano(keys, at(kBars * 4) + double(k) * 0.05, 4, chords[2][k], 0.2, double(k) * 0.2 - 0.3);
    play(bass, at(kBars * 4), 3, 36, 0.45, {.wave = Wave::Sine, .attack = 0.02, .decay = 2, .sustain = 0.3, .release = 0.8});
    // Dust on the record: a soft hiss and the odd tick.
    Filter hiss;
    hiss.set(3000, 0.5);
    for (int i = 0; i < dust.frames(); ++i) {
        hiss.run(n());
        dust.add(i, hiss.band() * 0.006, hiss.band() * 0.006);
    }
    for (double t = 0.2; t < seconds - 1; t += n.range(0.03, 0.4)) burst(dust, t, n.range(0.01, 0.06), n.range(1500, 6000), 2, 0.004, std::uint32_t(t * 9999), n() * 0.6);

    Bus send(seconds), out(seconds);
    send.add(keys, 0.3);
    send.add(tune, 0.6);
    send.add(drums, 0.12);
    reverb(send, wet, 1.6, 0.5, 0.55);
    for (const auto* bus : {&keys, &drums, &bass, &tune, &wet}) out.add(*bus);
    wobble(out, 0.9, 0.55);
    lowpass(out, 5200);
    out.add(dust);
    master(out, 0.12);
    soften(out, 0.05, 1.8);
    return out;
}

/// Piano that grows into strings and drums. D minor.
Bus bigHorizon(double seconds)
{
    const Clock at{84};
    Bus keys(seconds), strings(seconds), low(seconds), drums(seconds), brass(seconds), wet(seconds);
    Noise n(3);
    const Chord chords[] = {{50, 57, 62, 65, 69}, {46, 53, 58, 62, 65}, {41, 53, 57, 60, 65}, {48, 55, 60, 64, 67}};
    constexpr int kBars = 20;
    const int order[] = {0, 1, 2, 3, 4, 3, 2, 1};
    const double lead[] = {69, 70, 72, 76, 77, 74, 72, 72}; // one long note per bar
    for (int bar = 0; bar < kBars; ++bar) {
        const double b = bar * 4;
        const auto& chord = chords[bar % 4];
        const double rise = std::min(1.0, 0.35 + bar * 0.045);
        for (int k = 0; k < 8; ++k)
            piano(keys, at(b + k * 0.5), at.length(1.6), chord[std::size_t(order[k])] + (bar >= 12 ? 12 : 0), (k ? 0.24 : 0.32) * human(n) * (0.7 + rise * 0.3), k * 0.1 - 0.35);
        piano(keys, at(b), at.length(3.8), chord[0] - 12, 0.3, -0.2);
        if (bar >= 4) {
            const Patch ensemble{.wave = Wave::Saw, .voices = 6, .detune = 0.22, .width = 0.9, .attack = 0.7, .sustain = 1, .release = 0.9, .cutoff = 900 + 1900 * rise, .vibrato = 0.08};
            for (std::size_t k = 1; k < chord.size(); ++k) play(strings, at(b), at.length(4), chord[k], 0.085 * rise, ensemble);
            play(strings, at(b), at.length(4), chord[0] - 12, 0.13 * rise, ensemble);
        }
        if (bar >= 8) {
            // Short bowed eighths drive it forward.
            for (int k = 0; k < 8; ++k)
                play(low, at(b + k * 0.5), at.length(0.24), chord[0] + (k % 4 == 3 ? 7 : 0), (k % 4 ? 0.15 : 0.24) * rise,
                     {.wave = Wave::Saw, .voices = 3, .detune = 0.15, .attack = 0.015, .decay = 0.15, .sustain = 0.5, .release = 0.09, .cutoff = 750, .sweep = 1.2, .sweepTime = 0.15}, 0.15);
            thump(drums, at(b), 0.75 * rise, 110, 46, 0.12, 0.9);
            burst(drums, at(b), 0.2 * rise, 350, 0.6, 0.25, std::uint32_t(bar));
            if (bar >= 12) {
                for (const double x : {1.5, 2.0, 3.0, 3.5}) thump(drums, at(b + x), (x == 2 ? 0.55 : 0.34) * rise, 150, 66, 0.1, 0.55, x > 2 ? 0.35 : -0.35);
                if (bar % 4 == 3)
                    for (int k = 0; k < 8; ++k) thump(drums, at(b + 2 + k * 0.25), 0.15 + k * 0.04, 170, 80, 0.08, 0.35, k * 0.1 - 0.35);
            }
        }
        if (bar >= 12) {
            const double pitch = lead[(bar - 12) % 8];
            const Patch horn{.wave = Wave::Saw, .voices = 4, .detune = 0.14, .width = 0.5, .attack = 0.12, .decay = 0.6, .sustain = 0.8, .release = 0.4, .cutoff = 1500, .sweep = 0.6, .sweepTime = 0.7, .vibrato = 0.1};
            play(brass, at(b), at.length(3.9), pitch, 0.17, horn);
            play(brass, at(b), at.length(3.9), pitch - 12, 0.13, horn);
        }
    }
    for (const double pitch : {38.0, 50.0, 57.0, 62.0, 65.0, 69.0}) {
        piano(keys, at(kBars * 4), 4.5, pitch, 0.34);
        play(strings, at(kBars * 4), 2.2, pitch, 0.08, {.wave = Wave::Saw, .voices = 6, .detune = 0.22, .width = 0.9, .attack = 0.05, .sustain = 1, .release = 2.4, .cutoff = 2200});
    }
    thump(drums, at(kBars * 4), 0.95, 100, 38, 0.2, 1.8);
    for (const int bar : {12, 16, 20}) burst(drums, at(bar * 4), 0.2, 6500, 0.4, 2.2, std::uint32_t(bar + 70)); // cymbal
    for (const int bar : {8, 12, 20}) burst(drums, at(bar * 4) - 2.6, 0.1, 5000, 0.5, 0.05, std::uint32_t(bar + 90), 0, 2.6); // swell into it

    Bus send(seconds), out(seconds);
    send.add(keys, 0.45);
    send.add(strings, 0.6);
    send.add(low, 0.4);
    send.add(brass, 0.6);
    send.add(drums, 0.4);
    reverb(send, wet, 3.2, 0.55);
    for (const auto* bus : {&keys, &strings, &low, &brass, &drums, &wet}) out.add(*bus);
    master(out);
    soften(out, 0.002, 2.2);
    return out;
}

/// Muted guitar pattern with echoes over a steady beat. D major.
Bus movingForward(double seconds)
{
    const Clock at{112};
    Bus arp(seconds), keys(seconds), pad(seconds), bass(seconds), drums(seconds), tune(seconds), delayed(seconds), wet(seconds);
    Noise n(4);
    const Chord chords[] = {{62, 66, 69, 74}, {57, 64, 69, 73}, {59, 62, 66, 74}, {55, 62, 67, 71}};
    const double roots[] = {38, 33, 35, 31};
    const int order[] = {0, 2, 1, 3, 2, 1, 3, 2};
    const Note line[] = {{0, 78, 1.5}, {1.5, 76, 0.5}, {2, 74, 2}, {4, 76, 1.5}, {5.5, 73, 0.5}, {6, 69, 2}, {8, 74, 1.5}, {9.5, 76, 0.5}, {10, 78, 2}, {12, 79, 1.5}, {13.5, 78, 0.5}, {14, 74, 2}};
    constexpr int kBars = 26;
    std::vector<double> kicks;
    for (int bar = 0; bar < kBars; ++bar) {
        const double b = bar * 4;
        const auto& chord = chords[bar % 4];
        const bool beat = (bar >= 8 && bar < 16) || (bar >= 18), high = (bar >= 12 && bar < 16) || bar >= 18;
        for (int k = 0; k < 8; ++k) pluck(arp, at(b + k * 0.5), at.length(0.42), chord[std::size_t(order[k])], (k % 4 ? 0.36 : 0.48) * human(n), 0.42, k % 2 ? 0.35 : -0.35);
        if (bar >= 4) {
            for (const double pitch : chord) {
                play(pad, at(b), at.length(3.95), pitch, 0.06, {.wave = Wave::Saw, .voices = 5, .detune = 0.2, .width = 1, .attack = 0.4, .sustain = 1, .release = 0.5, .cutoff = high ? 2600.0 : 1400.0});
                piano(keys, at(b), at.length(3.6), pitch - 12, 0.13 * human(n));
            }
            for (int k = 0; k < (beat ? 8 : 1); ++k)
                play(bass, at(b + k * 0.5), at.length(beat ? 0.44 : 3.8), roots[bar % 4] + 12, beat ? (k % 2 ? 0.26 : 0.32) : 0.3,
                     {.wave = Wave::Triangle, .attack = 0.008, .decay = 0.4, .sustain = 0.7, .release = 0.05, .cutoff = 620, .sweep = 0.8});
        }
        if (beat) {
            for (int k = 0; k < 4; ++k) {
                kick(drums, at(b + k), 0.7);
                kicks.push_back(at(b + k));
                hat(drums, at(b + k + 0.5), 0.13, 0.08, std::uint32_t(bar * 4 + k), 0.2);
            }
            if (high)
                for (const double x : {1.0, 3.0}) clap(drums, at(b + x), 0.36, std::uint32_t(bar * 5 + int(x)));
        } else if (bar == 7 || bar == 17) {
            for (int k = 0; k < 8; ++k) snare(drums, at(b + 2 + k * 0.25), 0.05 + k * 0.03, std::uint32_t(bar * 30 + k));
        }
    }
    for (const int start : {12, 18, 22})
        for (const auto& m : line) bell(tune, at(start * 4 + m.beat), m.pitch, 0.2, 1.6, 0.1);
    for (const double pitch : {38.0, 50.0, 57.0, 62.0, 66.0, 69.0, 74.0}) piano(keys, at(kBars * 4), 3.6, pitch, 0.3);
    kick(drums, at(kBars * 4), 0.7);

    pump(pad, kicks, 0.45, 0.32);
    Bus send(seconds), out(seconds);
    echo(arp, delayed, at.length(0.75), 0.42, 0.45);
    send.add(arp, 0.2);
    send.add(delayed, 0.3);
    send.add(keys, 0.3);
    send.add(pad, 0.4);
    send.add(tune, 0.6);
    send.add(drums, 0.08);
    reverb(send, wet, 2.0, 0.5);
    for (const auto* bus : {&arp, &delayed, &keys, &pad, &bass, &drums, &tune, &wet}) out.add(*bus);
    master(out);
    soften(out, 0.002, 1.5);
    return out;
}

/// Eighties synths: rolling bass, big snare, arpeggio. A minor.
Bus neonDrive(double seconds)
{
    const Clock at{108};
    Bus bass(seconds), pad(seconds), arp(seconds), lead(seconds), drums(seconds), snares(seconds), delayed(seconds), wet(seconds), gated(seconds);
    const Chord chords[] = {{57, 60, 64, 69}, {53, 57, 60, 65}, {55, 60, 64, 67}, {55, 59, 62, 67}};
    const double roots[] = {33, 29, 36, 31};
    const Note line[] = {{0, 76, 1.5}, {1.5, 74, 0.5}, {2, 72, 1}, {3, 74, 1}, {4, 72, 1.5}, {5.5, 69, 2.4}, {8, 79, 1.5}, {9.5, 76, 0.5}, {10, 74, 1}, {11, 76, 1}, {12, 74, 3.4}};
    constexpr int kBars = 25;
    std::vector<double> kicks;
    for (int bar = 0; bar < kBars - 1; ++bar) {
        const double b = bar * 4;
        const auto& chord = chords[bar % 4];
        const bool beat = bar >= 4 && !(bar >= 16 && bar < 18), melody = (bar >= 8 && bar < 16) || bar >= 20;
        for (int k = 0; k < 16; ++k)
            if (k % 4 || !beat) // leaves room for the kick
                play(bass, at(b + k * 0.25), at.length(0.2), roots[bar % 4] + (k % 8 == 6 ? 12 : 0), 0.36,
                     {.wave = Wave::Saw, .voices = 2, .detune = 0.12, .width = 0.2, .attack = 0.004, .decay = 0.12, .sustain = 0.5, .release = 0.03, .cutoff = bar < 4 ? 260.0 + bar * 90 : 620, .sweep = 1.6, .sweepTime = 0.12, .q = 1.3});
        for (const double pitch : chord)
            play(pad, at(b), at.length(3.95), pitch, 0.09, {.wave = Wave::Saw, .voices = 7, .detune = 0.3, .width = 1, .attack = 0.15, .sustain = 1, .release = 0.4, .cutoff = melody ? 3200.0 : 1500.0 + 200 * std::min(bar, 6)});
        if (bar >= 4)
            for (int k = 0; k < 16; ++k)
                play(arp, at(b + k * 0.25), at.length(0.16), chord[std::size_t(k * 3 % 4)] + (k % 8 >= 4 ? 24 : 12), 0.085,
                     {.wave = Wave::Square, .attack = 0.003, .decay = 0.1, .sustain = 0.3, .release = 0.08, .cutoff = 2600, .sweep = 1}, k % 2 ? 0.5 : -0.5);
        if (beat) {
            for (int k = 0; k < 4; ++k) {
                if (k % 2 == 0) kicks.push_back(at(b + k));
                if (k % 2 == 0) kick(drums, at(b + k), 0.85);
                else snare(snares, at(b + k), 0.6, std::uint32_t(bar * 4 + k));
                hat(drums, at(b + k), 0.07, 0.04, std::uint32_t(bar * 50 + k), 0.2);
                hat(drums, at(b + k + 0.5), 0.13, 0.12, std::uint32_t(bar * 50 + k + 9), 0.2);
            }
            if (bar % 4 == 3)
                for (int k = 0; k < 6; ++k) thump(drums, at(b + 2.5 + k * 0.25), 0.42, 240 - k * 22, 110 - k * 8, 0.12, 0.35, k * 0.25 - 0.6); // toms
        }
    }
    for (const int start : {8, 12, 20})
        for (const auto& m : line)
            play(lead, at(start * 4 + m.beat), at.length(m.length), m.pitch, 0.17, {.wave = Wave::Saw, .voices = 3, .detune = 0.12, .width = 0.4, .attack = 0.02, .decay = 0.4, .sustain = 0.75, .release = 0.15, .cutoff = 3000, .sweep = 0.7, .vibrato = 0.18});
    const double last = at((kBars - 1) * 4);
    for (const double pitch : {33.0, 45.0, 57.0, 60.0, 64.0, 69.0})
        play(pad, last, 1.8, pitch, 0.13, {.wave = Wave::Saw, .voices = 7, .detune = 0.3, .width = 1, .attack = 0.01, .decay = 2, .sustain = 0.4, .release = 1.6, .cutoff = 1200, .sweep = 1.6, .sweepTime = 1.6});
    kick(drums, last, 0.85);
    burst(drums, last, 0.22, 7000, 0.4, 1.8, 77);
    for (const int bar : {4, 8, 18}) burst(drums, at(bar * 4), 0.16, 7000, 0.4, 1.6, std::uint32_t(bar));

    pump(pad, kicks, 0.55, 0.4);
    pump(bass, kicks, 0.5, 0.2);
    reverb(snares, gated, 1.1, 0.75, 0.2);
    echo(arp, delayed, at.length(0.75), 0.4, 0.4);
    echo(lead, delayed, at.length(0.5), 0.35, 0.4);
    Bus send(seconds), out(seconds);
    send.add(pad, 0.3);
    send.add(lead, 0.4);
    send.add(delayed, 0.4);
    reverb(send, wet, 2.4, 0.45);
    for (const auto* bus : {&bass, &pad, &arp, &lead, &drums, &snares, &gated, &delayed, &wet}) out.add(*bus);
    master(out, 0.15);
    soften(out, 0.01, 1);
    return out;
}

/// Slow pads and single piano notes with a long tail. No beat.
Bus stillWater(double seconds)
{
    Bus pad(seconds), keys(seconds), wet(seconds), delayed(seconds);
    const Chord chords[] = {{48, 55, 59, 64, 71}, {45, 52, 55, 60, 71}, {41, 52, 57, 60, 67}, {43, 50, 57, 59, 64}};
    constexpr double kBar = 7;
    for (int bar = 0; bar < 8; ++bar)
        for (std::size_t k = 0; k < 5; ++k) {
            const double pan = double(k) * 0.35 - 0.7;
            play(pad, bar * kBar, kBar, chords[bar % 4][k], 0.11, {.wave = Wave::Triangle, .voices = 4, .detune = 0.14, .width = 0.8, .attack = 2.6, .sustain = 1, .release = 3.2, .cutoff = 1300}, pan);
            play(pad, bar * kBar, kBar, chords[bar % 4][k], 0.03, {.wave = Wave::Saw, .voices = 5, .detune = 0.2, .width = 1, .attack = 3.2, .sustain = 1, .release = 3.4, .cutoff = 850 + 60.0 * bar}, -pan);
        }
    const Note notes[] = {{3, 76}, {5, 79}, {9.5, 83}, {12, 79}, {16, 81}, {18.5, 76}, {23, 74}, {25.5, 79}, {30, 83}, {31.5, 84}, {33.5, 79}, {38, 76}, {40.5, 72}, {44, 81}, {46.5, 79}, {51, 76}, {53, 74}, {56, 72}};
    for (const auto& m : notes) {
        piano(keys, m.beat, 4, m.pitch, 0.2, std::sin(m.beat) * 0.4);
        bell(keys, m.beat + 0.02, m.pitch + 12, 0.025, 3, -std::sin(m.beat) * 0.6);
    }
    echo(keys, delayed, 0.62, 0.5, 0.35);
    Bus send(seconds), out(seconds);
    send.add(pad, 0.7);
    send.add(keys, 0.8);
    send.add(delayed, 0.6);
    reverb(send, wet, 6, 0.55, 0.45);
    for (const auto* bus : {&pad, &keys, &delayed, &wet}) out.add(*bus);
    master(out, 0.1);
    soften(out, 0.6, 4.5);
    return out;
}

/// Half-time beat with a gliding low bass, quick hats and dark keys. C minor.
Bus streetSteps(double seconds)
{
    const Clock at{140};
    Bus keys(seconds), low(seconds), drums(seconds), wet(seconds), flute(seconds), delayed(seconds);
    Noise n(7);
    const Chord chords[] = {{60, 63, 67, 72}, {56, 60, 63, 68}, {53, 60, 65, 68}, {55, 59, 62, 67}};
    const double roots[] = {36, 32, 29, 31};
    const Note line[] = {{0, 79, 1}, {1.5, 77, 0.5}, {2, 75, 1.5}, {4, 74, 0.5}, {4.5, 75, 2}, {8, 72, 1}, {9.5, 75, 0.5}, {10, 77, 1.5}, {12, 74, 0.5}, {12.5, 71, 2.5}};
    constexpr int kBars = 32;
    const auto boom = [&](double beat, double pitch, double beats, double gain) {
        // A long sine with a hard front; a little overdrive makes it audible on small speakers.
        const int first = int(at(beat) * kRate), total = int(at.length(beats) * kRate);
        double phase = 0;
        for (int i = 0; i < total; ++i) {
            const double s = double(i) / kRate;
            phase += hz(pitch) * (1 + 2.2 * std::exp(-s * 55)) / kRate;
            const double x = std::tanh(1.9 * std::sin(kTau * phase)) * gain * std::exp(-s * 1.7) * std::min({1.0, i / 60.0, (total - i) / 600.0});
            low.add(first + i, x * 0.7, x * 0.7);
        }
    };
    for (int bar = 0; bar < kBars; ++bar) {
        const double b = bar * 4;
        const int c = bar / 2 % 4; // each chord lasts two bars
        const bool beat = bar >= 4 && !(bar >= 20 && bar < 22);
        for (int k = 0; k < 8; ++k) {
            const double pitch = chords[c][std::size_t(k * 3 % 4)];
            pluck(keys, at(b + k * 0.5), at.length(1.4), pitch, 0.3 * human(n), 0.3, k % 2 ? 0.3 : -0.3);
        }
        if (bar % 2 == 0)
            for (const double pitch : chords[c]) electricPiano(keys, at(b), at.length(6), pitch - 12, 0.09);
        if (!beat) continue;
        if (bar % 2 == 0) {
            boom(b, roots[c], 2.4, 0.75);
            boom(b + 2.5, roots[c], 1.4, 0.6);
        } else {
            boom(b + 0.5, roots[c], 1.9, 0.65);
            boom(b + 3, roots[c] + (c == 3 ? 5 : 7), 0.9, 0.55);
        }
        for (const double x : bar % 2 ? std::vector<double>{0.5, 3} : std::vector<double>{0, 2.5}) kick(drums, at(b + x), 0.6);
        snare(drums, at(b + 2), 0.55, std::uint32_t(bar * 3));
        clap(drums, at(b + 2), 0.35, std::uint32_t(bar * 3 + 1));
        for (int k = 0; k < 8; ++k) hat(drums, at(b + k * 0.5), (k % 2 ? 0.1 : 0.15) * human(n, 0.2), 0.05, std::uint32_t(bar * 20 + k), 0.15);
        if (bar % 4 == 1)
            for (int k = 0; k < 5; ++k) hat(drums, at(b + 3 + k / 6.0), 0.07 + k * 0.012, 0.03, std::uint32_t(bar * 77 + k), 0.15 - k * 0.1); // roll
        if (bar % 4 == 3) hat(drums, at(b + 3.5), 0.13, 0.3, std::uint32_t(bar), 0.15);
    }
    for (const int start : {8, 16, 24}) // the tune takes one bar per bar, twice through the harmony
        for (const auto& m : line)
            play(flute, at(start * 4 + m.beat * 2), at.length(m.length * 1.9), m.pitch, 0.13, {.wave = Wave::Triangle, .attack = 0.05, .sustain = 0.9, .release = 0.15, .cutoff = 2600, .vibrato = 0.2}, -0.1);
    boom(kBars * 4, 36, 5, 0.8);
    kick(drums, at(kBars * 4), 0.6);
    for (const double pitch : {48.0, 60.0, 63.0, 67.0}) electricPiano(keys, at(kBars * 4), 2.6, pitch, 0.16);

    echo(flute, delayed, at.length(1.5), 0.35, 0.35);
    Bus send(seconds), out(seconds);
    send.add(keys, 0.35);
    send.add(flute, 0.5);
    send.add(delayed, 0.4);
    send.add(drums, 0.06);
    reverb(send, wet, 1.8, 0.5, 0.5);
    for (const auto* bus : {&keys, &low, &drums, &flute, &delayed, &wet}) out.add(*bus);
    master(out, 0.15);
    soften(out, 0.002, 1);
    return out;
}

/// Low drone, a ticking pulse and strings that rub against each other, up to a hit.
Bus closingIn(double seconds)
{
    const Clock at{100};
    Bus drone(seconds), pulse(seconds), strings(seconds), keys(seconds), hits(seconds), wet(seconds);
    constexpr int kBars = 18;
    const double end = at(kBars * 4);
    for (const double pitch : {26.0, 38.0, 38.1, 45.0})
        play(drone, 0, end, pitch, 0.22, {.wave = Wave::Saw, .voices = 3, .detune = 0.2, .width = 0.8, .attack = 3, .sustain = 1, .release = 0.05, .cutoff = 210});
    for (int bar = 0; bar < kBars; ++bar) {
        const double b = bar * 4, rise = double(bar) / kBars;
        if (bar >= 2)
            for (int k = 0; k < (bar >= 12 ? 8 : 4); ++k) {
                const double step = bar >= 12 ? 0.5 : 1;
                burst(pulse, at(b + k * step), (k % 2 ? 0.16 : 0.26) * (0.6 + rise), k % 2 ? 2600 : 3300, 5, 0.035, std::uint32_t(k % 2), k % 2 ? 0.35 : -0.35);
            }
        if (bar >= 4) {
            thump(pulse, at(b), 0.55, 85, 44, 0.08, 0.4);
            thump(pulse, at(b + 0.5), 0.4, 80, 42, 0.08, 0.35);
        }
        if (bar >= 8)
            for (int k = 0; k < 8; ++k)
                play(pulse, at(b + k * 0.5), at.length(0.22), 38 + (k % 8 == 6 ? 1 : k % 8 == 7 ? 6 : 0), 0.13 + 0.12 * rise,
                     {.wave = Wave::Saw, .voices = 2, .detune = 0.1, .attack = 0.006, .decay = 0.12, .sustain = 0.4, .release = 0.06, .cutoff = 420 + 700 * rise, .sweep = 1.2, .sweepTime = 0.1, .q = 1.4});
        if (bar % 4 == 2)
            for (const double pitch : {62.0, 63.0, 69.0}) piano(keys, at(b + 1), 4, pitch + (bar >= 10 ? 12 : 0), 0.24, 0.2);
        if (bar % 4 == 0 && bar) {
            piano(keys, at(b), 5, 26, 0.45, -0.2);
            piano(keys, at(b), 5, 27, 0.3, -0.2);
        }
    }
    // High strings enter one after another, a semitone apart, and slowly open up.
    const Note cluster[] = {{16, 74}, {24, 75}, {32, 81}, {40, 80}, {48, 86}, {56, 87}};
    for (const auto& m : cluster)
        play(strings, at(m.beat), end - at(m.beat), m.pitch, 0.06, {.wave = Wave::Saw, .voices = 4, .detune = 0.25, .width = 1, .attack = 4, .sustain = 1, .release = 0.05, .cutoff = 2400, .vibrato = 0.12}, std::sin(m.pitch));
    burst(strings, end - 5, 0.32, 2500, 0.5, 0.02, 40, 0, 5);
    thump(hits, end, 1.2, 120, 32, 0.25, 2.8);
    burst(hits, end, 0.5, 500, 0.4, 0.8, 41);
    for (const double pitch : {26.0, 27.0, 38.0, 44.0}) piano(hits, end, 3, pitch, 0.4);

    Bus send(seconds), out(seconds);
    send.add(pulse, 0.3);
    send.add(strings, 0.5);
    send.add(keys, 0.8);
    send.add(hits, 0.7);
    reverb(send, wet, 4, 0.5);
    for (const auto* bus : {&drone, &pulse, &strings, &keys, &hits, &wet}) out.add(*bus);
    master(out, 0.12);
    soften(out, 0.3, 2);
    return out;
}

} // namespace fw::recipes
