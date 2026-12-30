#include "render/AudioMixer.h"

#include "timeline/EditOps.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fw {

AudioMixer::Source* AudioMixer::sourceFor(const Project& p, const Clip& c)
{
    const auto* a = p.asset(c.assetId);
    if (!a || !a->hasAudio || a->missing) return nullptr;
    auto& s = m_sources[c.id];
    if (s.path != a->path) {
        s.path = a->path;
        s.decoder = AudioDecoder::open(a->path, nullptr); // failures are logged there; null means silence
        s.reducer.reset();
        s.next = -1;
    }
    s.lastUsed = m_block;
    return s.decoder ? &s : nullptr;
}

void AudioMixer::read(Source& s, const Clip& c, std::int64_t position, int frames, float* out)
{
    const auto source = [&](std::int64_t from, int count, float* to) {
        if (c.denoise <= 0) {
            s.decoder->read(from, count, to);
            return;
        }
        if (!s.reducer) s.reducer = std::make_unique<NoiseReducer>(s.path);
        s.reducer->read(*s.decoder, from, count, c.denoise, to);
    };
    if (c.speed == 1) source(position, frames, out);
    else s.stretch.read(source, c.speed, position, frames, out);
}

void AudioMixer::mixClip(const Project& p, const Clip& c, std::int64_t start, int frames, float* out, TimeUs from, TimeUs to, Ramp in, Ramp out_)
{
    const std::int64_t s0 = std::max(start, timeToSample(from));
    const std::int64_t s1 = std::min(start + frames, timeToSample(to));
    if (s1 <= s0 || c.muted || c.volume <= 0) return;
    auto* source = sourceFor(p, c);
    if (!source) return;
    const int n = int(s1 - s0);
    const std::int64_t clipStart = timeToSample(c.start);
    const std::int64_t position = timeToSample(c.played(c.sourceIn)) + (s0 - clipStart);
    if (const Equalizer::Settings tone{c.bass, c.voice, c.treble}; tone.flat()) {
        m_scratch.resize(std::size_t(n) * kAudioChannels);
        read(*source, c, position, n, m_scratch.data());
        source->equalizer.reset();
    } else {
        source->equalizer.set(tone);
        if (position != source->next) {
            // After a jump, run in on the sound just before, so that nothing clicks and a split clip sounds like a whole one.
            constexpr int kRunIn = 2048;
            const int lead = int(std::clamp<std::int64_t>(position, 0, kRunIn));
            m_scratch.resize(std::size_t(lead) * kAudioChannels);
            read(*source, c, position - lead, lead, m_scratch.data());
            source->equalizer.reset();
            source->equalizer.process(m_scratch.data(), lead);
        }
        m_scratch.resize(std::size_t(n) * kAudioChannels);
        read(*source, c, position, n, m_scratch.data());
        source->equalizer.process(m_scratch.data(), n);
    }
    source->next = position + n;

    const std::int64_t length = timeToSample(c.end()) - clipStart;
    const auto fadeIn = double(timeToSample(c.fadeIn)), fadeOut = double(timeToSample(c.fadeOut));
    // 0 to 1 over a ramp; equal-power curves, so the level stays even through a cross-fade.
    const auto along = [&](const Ramp& r, int i) {
        const auto a = double(timeToSample(r.start)), b = double(timeToSample(r.end));
        return std::clamp((double(s0 + i) - a) / (b - a), 0.0, 1.0) * std::numbers::pi / 2;
    };
    const double left = std::min(1.0, 1 - c.balance), right = std::min(1.0, 1 + c.balance);
    float* dst = out + (s0 - start) * kAudioChannels;
    for (int i = 0; i < n; ++i) {
        const auto pos = double(s0 + i - clipStart);
        double g = c.volume;
        if (fadeIn > 0 && pos < fadeIn) g *= std::max(0.0, pos) / fadeIn;
        if (fadeOut > 0 && pos > double(length) - fadeOut) g *= std::max(0.0, (double(length) - pos) / fadeOut);
        if (in.end > in.start) g *= std::sin(along(in, i));
        if (out_.end > out_.start) g *= std::cos(along(out_, i));
        dst[i * 2] += float(m_scratch[std::size_t(i) * 2] * g * left);
        dst[i * 2 + 1] += float(m_scratch[std::size_t(i) * 2 + 1] * g * right);
    }
}

void AudioMixer::mixTracks(const Project& p, bool ducked, std::int64_t start, int frames, float* out)
{
    const TimeUs t0 = sampleToTime(start), t1 = sampleToTime(start + frames);
    for (const auto& track : p.tracks) {
        if (track.muted) continue;
        for (int i = 0; i < track.clips.size(); ++i) {
            const auto& c = track.clips[i];
            if (c.duck != ducked) continue;
            // Transitions on a cut cross-fade the sound too: the next clip starts early and this one runs on past its end.
            TimeUs from = c.start, to = c.end();
            Ramp in, fadeAway;
            const auto spanOf = [](const Clip& k, const Transition& tr) { return Ramp{k.start + tr.offset, k.start + tr.offset + tr.duration}; };
            if (const auto* cut = ops::cutTransition(c)) {
                in = spanOf(c, *cut);
                if (ops::previousAdjacent(track, i)) from = std::max(in.start, c.start - c.played(c.sourceIn)); // no sooner than the file has sound
            }
            const auto* next = ops::nextAdjacent(track, i);
            if (const auto* cut = next ? ops::cutTransition(*next) : nullptr) {
                if (c.fadeOut == 0) {
                    fadeAway = spanOf(*next, *cut);
                    to = std::max(fadeAway.end, fadeAway.start);
                }
            } else if (!c.transitions.isEmpty()) {
                const auto& last = c.transitions.last();
                if (const auto sides = ops::transitionSides(track, i, last); sides.from == &c && !sides.to) fadeAway = spanOf(c, last);
            }
            if (from < t1 && to > t0) mixClip(p, c, start, frames, out, from, to, in, fadeAway);
        }
    }
}

void AudioMixer::mixDucked(const Project& p, std::int64_t start, int frames, float* out)
{
    if (std::none_of(p.tracks.cbegin(), p.tracks.cend(), [](const Track& t) { return std::any_of(t.clips.cbegin(), t.clips.cend(), [](const Clip& c) { return c.duck; }); })) return;
    m_ducked.assign(std::size_t(frames) * kAudioChannels, 0.0f);
    mixTracks(p, true, start, frames, m_ducked.data());
    if (start != m_duckNext) {
        m_duckLevel = 0;
        m_duckGain = 1;
    }
    m_duckNext = start + frames;
    constexpr double kHeard = 0.02;  // -34 dB
    constexpr double kDown = 0.28;   // -11 dB
    static const double fall = std::exp(-1 / (0.15 * kAudioRate));        // bridges the gaps between words
    static const double down = 1 - std::exp(-1 / (0.06 * kAudioRate)), up = 1 - std::exp(-1 / (0.45 * kAudioRate));
    for (int i = 0; i < frames; ++i) {
        float* dst = out + std::size_t(i) * 2;
        m_duckLevel = std::max(double(std::max(std::abs(dst[0]), std::abs(dst[1]))), m_duckLevel * fall);
        const double target = m_duckLevel > kHeard ? kDown : 1;
        m_duckGain += (target - m_duckGain) * (target < m_duckGain ? down : up);
        dst[0] += float(m_ducked[std::size_t(i) * 2] * m_duckGain);
        dst[1] += float(m_ducked[std::size_t(i) * 2 + 1] * m_duckGain);
    }
}

void AudioMixer::mix(const Project& p, std::int64_t start, int frames, float* out)
{
    ++m_block;
    std::fill_n(out, std::size_t(frames) * kAudioChannels, 0.0f);
    mixTracks(p, false, start, frames, out);
    mixDucked(p, start, frames, out);
    // Leave normal levels untouched and round off what would clip.
    for (int i = 0; i < frames * kAudioChannels; ++i) {
        const float x = std::abs(out[i]);
        if (x > 0.9f) out[i] = std::copysign(0.9f + 0.1f * std::tanh((x - 0.9f) / 0.1f), out[i]);
    }
    std::erase_if(m_sources, [&](const auto& kv) { return kv.second.lastUsed + 500 < m_block; });
}

void AudioMixer::prefetch(const Project& p, std::int64_t start)
{
    const TimeUs t = sampleToTime(start);
    for (const auto& track : p.tracks) {
        if (track.muted) continue;
        for (const auto& c : track.clips) {
            if (c.start <= t || c.start > t + kSecond || c.muted || !clipHasAudio(p, c)) continue;
            const auto it = m_sources.find(c.id);
            const bool fresh = it == m_sources.end();
            if (auto* s = sourceFor(p, c); s && c.denoise > 0 && !s->reducer) s->reducer = std::make_unique<NoiseReducer>(s->path);
            if (fresh) return;
        }
    }
}

} // namespace fw
