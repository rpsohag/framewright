#pragma once

#include <array>

namespace fw {

/// Three-band tone control for 48 kHz interleaved stereo. All bands at 0 dB leave the sound untouched.
class Equalizer {
public:
    static constexpr double kMaxDb = 12;
    struct Settings {
        double bass = 0;   ///< dB below about 150 Hz
        double voice = 0;  ///< dB around 2 kHz, where speech is understood
        double treble = 0; ///< dB above about 6 kHz
        [[nodiscard]] bool flat() const { return bass == 0 && voice == 0 && treble == 0; }
        bool operator==(const Settings&) const = default;
    };
    void set(const Settings& s);
    void reset() { m_state = {}; }
    void process(float* samples, int frames);

private:
    struct Band {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    };
    Settings m_settings;
    std::array<Band, 3> m_bands;
    std::array<std::array<std::array<double, 2>, 2>, 3> m_state{}; ///< band, channel
};

} // namespace fw
