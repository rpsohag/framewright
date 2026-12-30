#include "media/NoiseReducer.h"

#include "core/Log.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

extern "C" {
#include <libavutil/mem.h>
#include <libavutil/tx.h>
}

namespace fw {

/// Both channels go through one complex transform, left as the real and right as the imaginary part. A filter that is the
/// same for both only needs real factors, so they never have to be taken apart.
struct NoiseReducer::Transform {
    using Complex = std::complex<float>;
    AVTXContext *forward = nullptr, *backward = nullptr;
    av_tx_fn runForward = nullptr, runBackward = nullptr;
    Complex* time = static_cast<Complex*>(av_malloc(sizeof(Complex) * kSize));
    Complex* bins = static_cast<Complex*>(av_malloc(sizeof(Complex) * kSize));
    std::array<float, kSize> window; ///< used before and after; four overlapping blocks add up to 2

    Transform()
    {
        const float one = 1;
        if (!time || !bins || av_tx_init(&forward, &runForward, AV_TX_FLOAT_FFT, 0, kSize, &one, 0) < 0
            || av_tx_init(&backward, &runBackward, AV_TX_FLOAT_FFT, 1, kSize, &one, 0) < 0)
            qFatal("Out of memory");
        for (int i = 0; i < kSize; ++i) window[std::size_t(i)] = float(std::sin(std::numbers::pi * (i + 0.5) / kSize));
    }
    ~Transform()
    {
        av_tx_uninit(&forward);
        av_tx_uninit(&backward);
        av_free(time);
        av_free(bins);
    }
    Transform(const Transform&) = delete;
    Transform& operator=(const Transform&) = delete;

    void analyse(const float* samples)
    {
        for (int i = 0; i < kSize; ++i) time[i] = Complex(samples[i * 2], samples[i * 2 + 1]) * window[std::size_t(i)];
        runForward(forward, bins, time, sizeof(Complex));
    }
};

NoiseReducer::NoiseReducer(const QString& path)
    : m_transform(std::make_unique<Transform>()), m_noise(profile(path)), m_input(kSize * kAudioChannels), m_sum(kSize * kAudioChannels)
{
}

NoiseReducer::~NoiseReducer() = default;

NoiseReducer::Spectrum NoiseReducer::power(const Transform& t)
{
    Spectrum p;
    for (int k = 0; k < kBins; ++k) p[std::size_t(k)] = (std::norm(t.bins[k]) + std::norm(t.bins[(kSize - k) % kSize])) / 2;
    return p;
}

std::shared_ptr<const NoiseReducer::Spectrum> NoiseReducer::profile(const QString& path)
{
    static QMutex mutex;
    static QHash<QString, std::shared_ptr<const Spectrum>> known;
    const QFileInfo info(path);
    const QString key = QStringLiteral("%1|%2|%3").arg(path).arg(info.size()).arg(info.lastModified().toMSecsSinceEpoch());
    const QMutexLocker lock(&mutex); // whoever else needs it at the same time waits instead of doing it again
    auto& entry = known[key];
    if (!entry) entry = learn(path);
    return entry;
}

std::shared_ptr<const NoiseReducer::Spectrum> NoiseReducer::learn(const QString& path)
{
    auto noise = std::make_shared<Spectrum>();
    noise->fill(0);
    const auto decoder = AudioDecoder::open(path, nullptr);
    if (!decoder) return noise;
    QElapsedTimer clock;
    clock.start();
    // Of a long file, parts from all over it.
    constexpr int kParts = 40, kGroup = 4;
    const std::int64_t length = decoder->duration() > 0 ? timeToSample(decoder->duration()) : kParts * std::int64_t(kAudioRate);
    const int parts = int(std::clamp<std::int64_t>(length / kAudioRate, 1, kParts));
    Transform transform;
    std::vector<float> samples(std::size_t(kAudioRate) * kAudioChannels);
    std::vector<Spectrum> levels; // averages over about a tenth of a second
    for (int part = 0; part < parts; ++part) {
        decoder->read(part * (length / parts), kAudioRate, samples.data());
        Spectrum sum{};
        int count = 0;
        for (int at = 0; at + kSize <= kAudioRate; at += kSize / 2) {
            transform.analyse(samples.data() + std::size_t(at) * kAudioChannels);
            const Spectrum p = power(transform);
            float total = 0;
            for (const float v : p) total += v;
            if (total < 1e-3f) { // nothing was recorded here at all, which says nothing about the noise
                count = 0;
                sum = {};
                continue;
            }
            for (std::size_t k = 0; k < p.size(); ++k) sum[k] += p[k] / kGroup;
            if (++count < kGroup) continue;
            levels.push_back(sum);
            count = 0;
            sum = {};
        }
    }
    if (levels.size() < 3) return noise;
    // In each band, the level that is only rarely gone below. As the average is a little higher than that, make up for it.
    constexpr float kAverage = 1.8f;
    std::vector<float> band(levels.size());
    const auto low = band.begin() + std::ptrdiff_t(band.size() / 10);
    for (std::size_t k = 0; k < noise->size(); ++k) {
        for (std::size_t i = 0; i < levels.size(); ++i) band[i] = levels[i][k];
        std::nth_element(band.begin(), low, band.end());
        (*noise)[k] = *low * kAverage;
    }
    qCInfo(lcMedia) << "Learned the noise of" << path << "in" << clock.elapsed() << "ms";
    return noise;
}

void NoiseReducer::step(AudioDecoder& source, double strength)
{
    constexpr std::size_t hop = kHop * kAudioChannels;
    std::copy(m_input.begin() + hop, m_input.end(), m_input.begin());
    source.read(m_grid + kSize - kHop, kHop, m_input.data() + m_input.size() - hop);
    auto& t = *m_transform;
    t.analyse(m_input.data());

    const Spectrum p = power(t);
    const float least = float(std::pow(10, -36 * strength / 20)), margin = float(1 + strength);
    constexpr float kMemory = 0.96f; // of the last block; without it, what remains of the noise would twitter
    Spectrum gain;
    for (std::size_t k = 0; k < p.size(); ++k) {
        const float above = p[k] / std::max((*m_noise)[k] * margin, 1e-12f);
        const float signal = kMemory * m_before[k] + (1 - kMemory) * std::max(above - 1, 0.0f);
        const float g = signal / (1 + signal);
        m_before[k] = g * g * above;
        gain[k] = std::max(g, least);
    }
    for (int k = 0; k < kBins; ++k) {
        const float g = (gain[std::size_t(std::max(0, k - 1))] + 2 * gain[std::size_t(k)] + gain[std::size_t(std::min(kBins - 1, k + 1))]) / 4;
        t.bins[k] *= g;
        if (k > 0 && k < kSize / 2) t.bins[kSize - k] *= g;
    }
    t.runBackward(t.backward, t.time, t.bins, sizeof(Transform::Complex));
    for (int i = 0; i < kSize; ++i) {
        const auto v = t.time[i] * (t.window[std::size_t(i)] / (2 * kSize));
        m_sum[std::size_t(i) * 2] += v.real();
        m_sum[std::size_t(i) * 2 + 1] += v.imag();
    }
    m_ready.insert(m_ready.end(), m_sum.begin(), m_sum.begin() + hop); // later blocks do not reach it
    std::copy(m_sum.begin() + hop, m_sum.end(), m_sum.begin());
    std::fill(m_sum.end() - hop, m_sum.end(), 0.0f);
    m_grid += kHop;
}

void NoiseReducer::read(AudioDecoder& source, std::int64_t position, int frames, double strength, float* out)
{
    if (position != m_next) {
        // Run in on the sound before, and always cut the file into the same blocks: then it does not matter where one starts.
        constexpr std::int64_t kRunIn = kAudioRate / 2;
        m_grid = std::int64_t(std::floor(double(position - kRunIn) / kHop)) * kHop;
        source.read(m_grid - kHop, kSize, m_input.data());
        std::fill(m_sum.begin(), m_sum.end(), 0.0f);
        m_before = {};
        m_ready.clear();
        const std::int64_t from = m_grid;
        while (m_grid <= position) step(source, strength);
        m_ready.erase(m_ready.begin(), m_ready.begin() + (position - from) * kAudioChannels);
    }
    const std::size_t wanted = std::size_t(frames) * kAudioChannels;
    while (m_ready.size() < wanted) step(source, strength);
    std::copy_n(m_ready.begin(), wanted, out);
    m_ready.erase(m_ready.begin(), m_ready.begin() + std::ptrdiff_t(wanted));
    m_next = position + frames;
}

} // namespace fw
