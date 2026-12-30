#pragma once

#include "media/AudioDecoder.h"

#include <array>
#include <memory>
#include <vector>

struct AVTXContext;

namespace fw {

/// Takes steady background noise (hiss, fans, hum) out of a file's sound. What the noise is like is learned from the quiet
/// moments of the whole file, so a clip sounds the same however it is cut.
class NoiseReducer {
public:
    explicit NoiseReducer(const QString& path);
    ~NoiseReducer();
    NoiseReducer(const NoiseReducer&) = delete;
    NoiseReducer& operator=(const NoiseReducer&) = delete;

    /// Like AudioDecoder::read(). `strength` is 0 to 1.
    void read(AudioDecoder& source, std::int64_t position, int frames, double strength, float* out);

private:
    static constexpr int kSize = 2048, kHop = kSize / 4, kBins = kSize / 2 + 1;
    using Spectrum = std::array<float, kBins>; ///< power, both channels together
    struct Transform;

    /// Slow for a file that was not used before; the result is kept until the program ends.
    static std::shared_ptr<const Spectrum> profile(const QString& path);
    static std::shared_ptr<const Spectrum> learn(const QString& path);
    static Spectrum power(const Transform& t);
    void step(AudioDecoder& source, double strength);

    std::unique_ptr<Transform> m_transform;
    std::shared_ptr<const Spectrum> m_noise;
    Spectrum m_before{}; ///< how far the last block was above the noise, after filtering
    std::vector<float> m_input, m_sum;
    std::vector<float> m_ready; ///< finished sound; starts at m_next
    std::int64_t m_grid = 0;    ///< first sample of the next block
    std::int64_t m_next = -1;
};

} // namespace fw
