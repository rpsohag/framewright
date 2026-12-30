#include "media/TimeStretch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace fw {

void TimeStretch::read(const Reader& source, double speed, std::int64_t position, int frames, float* out)
{
    if (position != m_next || speed != m_speed) {
        // One piece earlier, because a piece needs the one before it.
        m_speed = speed;
        m_piece = std::int64_t(std::floor(double(position) / kHop)) - 1;
        m_first = true;
        m_input.clear();
        m_mono.clear();
        m_inputStart = 0;
        m_tail.assign(std::size_t(kHop) * 2, 0.0f);
        m_ready.clear();
        const std::int64_t begins = m_piece * kHop;
        step(source);
        step(source);
        m_ready.erase(m_ready.begin(), m_ready.begin() + std::ptrdiff_t((position - begins) * 2));
        m_next = position;
    }
    while (m_ready.size() < std::size_t(frames) * 2) step(source);
    std::copy_n(m_ready.begin(), std::size_t(frames) * 2, out);
    m_ready.erase(m_ready.begin(), m_ready.begin() + std::ptrdiff_t(frames) * 2);
    m_next += frames;
}

void TimeStretch::step(const Reader& source)
{
    static const auto rise = [] {
        std::array<float, kHop> w{};
        for (int i = 0; i < kHop; ++i) w[std::size_t(i)] = float(0.5 - 0.5 * std::cos(std::numbers::pi * (i + 0.5) / kHop));
        return w;
    }();
    // The middle of the piece is where it belongs in time.
    const auto wanted = std::int64_t(std::llround((double(m_piece) * kHop + kSize / 2.0) * m_speed)) - kSize / 2;
    std::int64_t from = wanted - kSearch, to = wanted + kSearch + kSize;
    if (!m_first) {
        from = std::min(from, m_last + kHop);
        to = std::max(to, m_last + kSize);
    }
    fetch(source, from, to);
    const std::int64_t start = m_first ? wanted : bestStart(wanted);
    const float* piece = at(start);
    const auto done = m_ready.size();
    m_ready.resize(done + std::size_t(kHop) * 2);
    for (int i = 0; i < kHop; ++i)
        for (int ch = 0; ch < 2; ++ch) {
            const auto k = std::size_t(i) * 2 + std::size_t(ch);
            m_ready[done + k] = m_tail[k] + piece[k] * rise[std::size_t(i)];
            m_tail[k] = piece[k + std::size_t(kHop) * 2] * rise[std::size_t(kHop - 1 - i)];
        }
    m_last = start;
    m_first = false;
    ++m_piece;
}

void TimeStretch::fetch(const Reader& source, std::int64_t from, std::int64_t to)
{
    if (m_input.empty()) m_inputStart = from;
    if (const auto unused = std::min<std::int64_t>(from - m_inputStart, std::int64_t(m_mono.size())); unused > 0) {
        m_input.erase(m_input.begin(), m_input.begin() + std::ptrdiff_t(unused * 2));
        m_mono.erase(m_mono.begin(), m_mono.begin() + std::ptrdiff_t(unused));
        m_inputStart += unused;
    }
    const std::int64_t have = m_inputStart + std::int64_t(m_mono.size());
    if (to <= have) return;
    const auto old = m_mono.size();
    m_input.resize(std::size_t(to - m_inputStart) * 2, 0.0f);
    m_mono.resize(std::size_t(to - m_inputStart), 0.0f);
    // Before the source begins there is silence.
    if (const auto first = std::max<std::int64_t>(have, 0); first < to) source(first, int(to - first), m_input.data() + (first - m_inputStart) * 2);
    for (auto i = old; i < m_mono.size(); ++i) m_mono[i] = m_input[i * 2] + m_input[i * 2 + 1];
}

std::int64_t TimeStretch::bestStart(std::int64_t wanted) const
{
    // The new piece should begin like the last one would have gone on.
    const float* goal = m_mono.data() + (m_last + kHop - m_inputStart);
    const float* search = m_mono.data() + (wanted - m_inputStart);
    const auto likeness = [&](int shift, int stride) {
        double same = 0, power = 1e-9;
        const float* x = search + shift;
        for (int i = 0; i < kHop; i += stride) {
            same += double(goal[i]) * x[i];
            power += double(x[i]) * x[i];
        }
        return same / std::sqrt(power);
    };
    constexpr int kCoarse = 4;
    int best = 0;
    double most = likeness(0, kCoarse) * 1.0001; // in silence it stays where it is
    for (int shift = -kSearch; shift <= kSearch; shift += kCoarse)
        if (const double l = likeness(shift, kCoarse); l > most) most = l, best = shift;
    const int around = best;
    most = likeness(best, 1);
    for (int shift = std::max(-kSearch, around - kCoarse + 1); shift <= std::min(kSearch, around + kCoarse - 1); ++shift)
        if (const double l = likeness(shift, 1); l > most) most = l, best = shift;
    return wanted + best;
}

} // namespace fw
