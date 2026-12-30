#include "timeline/Silence.h"

#include <algorithm>
#include <cmath>

namespace fw {

SoundLevels soundLevels(const Project& p, const QSet<QString>& clips, const std::function<QByteArray(const MediaAsset&)>& peaks)
{
    constexpr TimeUs kStep = kSecond / kLevelsPerSecond;
    SoundLevels out(std::size_t(p.duration() / kStep + 1), -1.0f);
    for (const auto& id : clips) {
        const auto* c = p.clip(id);
        const auto* a = c ? p.asset(c->assetId) : nullptr;
        if (!a) continue;
        const QByteArray loud = peaks(*a);
        const auto at = [&](TimeUs t) { return std::clamp<qsizetype>(qsizetype(c->sourceTime(t) / kStep), 0, loud.size()); };
        const auto from = loud.cbegin() + at(c->start), to = loud.cbegin() + at(c->end());
        // The sound track of a video without any sound says nothing about where the pauses are.
        if (std::none_of(from, to, [](char v) { return uchar(v) > 2; })) continue;
        for (auto i = c->start / kStep; i * kStep < c->end() && i < TimeUs(out.size()); ++i) {
            const auto first = at(std::max(i * kStep, c->start)), last = std::max(first + 1, at(std::min((i + 1) * kStep, c->end())));
            int peak = 0;
            for (auto k = first; k < last && k < loud.size(); ++k) peak = std::max<int>(peak, uchar(loud[k]));
            out[std::size_t(i)] = std::max(out[std::size_t(i)], float(peak / 255.0 * c->volume));
        }
    }
    return out;
}

double suggestedPauseLevel(const SoundLevels& levels)
{
    std::vector<float> heard;
    std::copy_if(levels.cbegin(), levels.cend(), std::back_inserter(heard), [](float v) { return v >= 0; });
    if (heard.empty()) return PauseOptions{}.level;
    std::sort(heard.begin(), heard.end());
    const auto at = [&](double share) { return std::max(0.002, double(heard[std::size_t(share * double(heard.size() - 1))])); };
    const double noise = at(0.05), voice = at(0.9);
    if (voice < noise * 2.5) return std::clamp(noise / 2, 0.006, 0.12); // even all the way: there are no pauses to find
    return std::clamp(noise * std::pow(voice / noise, 0.35), 0.006, 0.12);
}

QList<TimeSpan> pauses(const SoundLevels& levels, const PauseOptions& options)
{
    constexpr TimeUs kStep = kSecond / kLevelsPerSecond;
    const auto quiet = [&](std::size_t i) { return levels[i] >= 0 && levels[i] < options.level; };
    QList<TimeSpan> out;
    for (std::size_t i = 0; i < levels.size(); ++i) {
        if (!quiet(i)) continue;
        std::size_t end = i;
        while (end < levels.size() && quiet(end)) ++end;
        TimeSpan s{TimeUs(i) * kStep, TimeUs(end) * kStep};
        if (s.end - s.start >= options.shortest) {
            if (i > 0 && levels[i - 1] >= 0) s.start += options.keep;
            if (end < levels.size() && levels[end] >= 0) s.end -= options.keep;
            if (s.end > s.start) out.append(s);
        }
        i = end;
    }
    return out;
}

} // namespace fw
