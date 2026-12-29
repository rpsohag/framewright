#include "render/Equalizer.h"

#include "media/AudioDecoder.h"

#include <cmath>
#include <numbers>

namespace fw {

void Equalizer::set(const Settings& s)
{
    if (s == m_settings) return;
    m_settings = s;
    // Shelves and peak from Robert Bristow-Johnson's "Audio EQ Cookbook".
    const auto angle = [](double hz) { return 2 * std::numbers::pi * hz / kAudioRate; };
    const auto shelf = [&](double hz, double db, double sign) { // sign: 1 lifts the lows, -1 the highs
        const double A = std::pow(10, db / 40), w = angle(hz), c = sign * std::cos(w), k = 2 * std::sqrt(A) * std::sin(w) / 2 * std::numbers::sqrt2;
        const double a0 = (A + 1) + (A - 1) * c + k;
        return Band{A * ((A + 1) - (A - 1) * c + k) / a0, sign * 2 * A * ((A - 1) - (A + 1) * c) / a0, A * ((A + 1) - (A - 1) * c - k) / a0,
                    sign * -2 * ((A - 1) + (A + 1) * c) / a0, ((A + 1) + (A - 1) * c - k) / a0};
    };
    const auto peak = [&](double hz, double q, double db) {
        const double A = std::pow(10, db / 40), w = angle(hz), k = std::sin(w) / (2 * q), a0 = 1 + k / A;
        return Band{(1 + k * A) / a0, -2 * std::cos(w) / a0, (1 - k * A) / a0, -2 * std::cos(w) / a0, (1 - k / A) / a0};
    };
    m_bands = {shelf(150, s.bass, 1), peak(2000, 0.7, s.voice), shelf(6000, s.treble, -1)};
}

void Equalizer::process(float* samples, int frames)
{
    const double gains[] = {m_settings.bass, m_settings.voice, m_settings.treble};
    for (std::size_t b = 0; b < m_bands.size(); ++b) {
        if (gains[b] == 0) continue;
        const Band k = m_bands[b];
        for (std::size_t ch = 0; ch < 2; ++ch) {
            auto [z1, z2] = m_state[b][ch];
            for (int i = 0; i < frames; ++i) {
                float& s = samples[std::size_t(i) * 2 + ch];
                const double x = s, y = k.b0 * x + z1;
                z1 = k.b1 * x - k.a1 * y + z2;
                z2 = k.b2 * x - k.a2 * y;
                s = float(y);
            }
            m_state[b][ch] = {z1, z2};
        }
    }
}

} // namespace fw
