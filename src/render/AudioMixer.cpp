#include "render/AudioMixer.h"

#include "timeline/EditOps.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace fw {

AudioDecoder* AudioMixer::decoderFor(const Project& p, const Clip& c)
{
    const auto* a = p.asset(c.assetId);
    if (!a || !a->hasAudio || a->missing) return nullptr;
    auto& s = m_sources[c.id];
    if (s.path != a->path) {
        s.path = a->path;
        s.decoder = AudioDecoder::open(a->path, nullptr); // failures are logged there; null means silence
    }
    s.lastUsed = m_block;
    return s.decoder.get();
}

void AudioMixer::mixClip(const Project& p, const Clip& c, std::int64_t start, int frames, float* out, TimeUs from, TimeUs to, Ramp in, Ramp out_)
{
    const std::int64_t s0 = std::max(start, timeToSample(from));
    const std::int64_t s1 = std::min(start + frames, timeToSample(to));
    if (s1 <= s0 || c.muted || c.volume <= 0) return;
    auto* d = decoderFor(p, c);
    if (!d) return;
    const int n = int(s1 - s0);
    m_scratch.resize(std::size_t(n) * kAudioChannels);
    const std::int64_t clipStart = timeToSample(c.start);
    d->read(timeToSample(c.sourceIn) + (s0 - clipStart), n, m_scratch.data());

    const std::int64_t length = timeToSample(c.end()) - clipStart;
    const auto fadeIn = double(timeToSample(c.fadeIn)), fadeOut = double(timeToSample(c.fadeOut));
    // 0 to 1 over a ramp; equal-power curves, so the level stays even through a cross-fade.
    const auto along = [&](const Ramp& r, int i) {
        const auto a = double(timeToSample(r.start)), b = double(timeToSample(r.end));
        return std::clamp((double(s0 + i) - a) / (b - a), 0.0, 1.0) * std::numbers::pi / 2;
    };
    float* dst = out + (s0 - start) * kAudioChannels;
    for (int i = 0; i < n; ++i) {
        const auto pos = double(s0 + i - clipStart);
        double g = c.volume;
        if (fadeIn > 0 && pos < fadeIn) g *= std::max(0.0, pos) / fadeIn;
        if (fadeOut > 0 && pos > double(length) - fadeOut) g *= std::max(0.0, (double(length) - pos) / fadeOut);
        if (in.end > in.start) g *= std::sin(along(in, i));
        if (out_.end > out_.start) g *= std::cos(along(out_, i));
        dst[i * 2] += float(m_scratch[std::size_t(i) * 2] * g);
        dst[i * 2 + 1] += float(m_scratch[std::size_t(i) * 2 + 1] * g);
    }
}

void AudioMixer::mix(const Project& p, std::int64_t start, int frames, float* out)
{
    ++m_block;
    std::fill_n(out, std::size_t(frames) * kAudioChannels, 0.0f);
    const TimeUs t0 = sampleToTime(start), t1 = sampleToTime(start + frames);
    for (const auto& track : p.tracks) {
        if (track.muted) continue;
        for (int i = 0; i < track.clips.size(); ++i) {
            const auto& c = track.clips[i];
            // Transitions on a cut cross-fade the sound too: the next clip starts early and this one runs on past its end.
            TimeUs from = c.start, to = c.end();
            Ramp in, fadeAway;
            const auto spanOf = [](const Clip& k, const Transition& tr) { return Ramp{k.start + tr.offset, k.start + tr.offset + tr.duration}; };
            if (const auto* cut = ops::cutTransition(c)) {
                in = spanOf(c, *cut);
                if (ops::previousAdjacent(track, i)) from = std::max(in.start, c.start - c.sourceIn); // no sooner than the file has sound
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
            (void)decoderFor(p, c);
            if (fresh) return;
        }
    }
}

} // namespace fw
