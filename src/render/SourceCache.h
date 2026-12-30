#pragma once

#include "core/Model.h"
#include "media/VideoDecoder.h"
#include "render/ClipLayout.h"
#include "render/D3D.h"

#include <QHash>
#include <QImage>
#include <QSet>
#include <future>
#include <memory>
#include <vector>

namespace fw {

/// A picture ready for sampling.
struct GpuPicture {
    enum class Kind { Straight = 0, Premultiplied = 1, Yuv = 2 };
    Kind kind = Kind::Straight;
    ComPtr<ID3D11Texture2D> tex0, tex1;
    ComPtr<ID3D11ShaderResourceView> srv0, srv1;
    int width = 0; ///< stored size, before rotation
    int height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    int rotation = 0;
    AVColorSpace matrix = AVCOL_SPC_BT709;
    bool fullRange = false;
    int transfer = 0; ///< 0 SDR, 1 PQ, 2 HLG
    [[nodiscard]] explicit operator bool() const { return srv0 != nullptr; }
};

/// Turns clips into GPU pictures: owns the decoders, uploads or copies frames, rasterizes text, and evicts what has not
/// been used for a while. Decoders are per clip, so two cuts of one file never fight over a read position.
class SourceCache {
public:
    explicit SourceCache(const D3DDevice& device) : m_d3d(device) {}

    /// Shows the small copies of videos that have one.
    void setUseProxies(bool on) { m_useProxies = on; }
    /// Null when the media is missing or cannot be decoded; an error is then queued once per file.
    [[nodiscard]] const GpuPicture* media(const Project& p, const Clip& c, TimeUs sourceTime);
    [[nodiscard]] const GpuPicture* text(const TextStyle& style, QSizeF canvas, double scale, text::Moment moment = {});
    void prefetch(const Project& p, const Clip& c, TimeUs sourceTime);
    /// Call once per rendered frame.
    void nextFrame();
    [[nodiscard]] QStringList takeErrors() { return std::exchange(m_errors, {}); }

private:
    struct Loaded {
        std::unique_ptr<VideoDecoder> decoder;
        QImage image;
        QString error;
    };
    struct Source {
        QString path;
        std::future<Loaded> pending;
        std::unique_ptr<VideoDecoder> decoder;
        quint64 serial = 0;
        GpuPicture picture;
        bool failed = false;
        quint64 lastUsed = 0;
        std::vector<uint8_t> scratch;
        ff::Ptr<SwsContext> sws;
        int swsFormat = -1, swsWidth = 0, swsHeight = 0;
    };
    struct TextEntry {
        GpuPicture picture;
        quint64 lastUsed = 0;
    };

    Source& ensure(const Project& p, const Clip& c, const MediaAsset& a, TimeUs sourceTime);
    void reportOnce(const QString& path, const QString& message);
    bool upload(Source& s, const AVFrame* f);
    bool uploadHardware(GpuPicture& pic, const AVFrame* f);
    bool uploadSoftware(Source& s, const AVFrame* f);
    /// With `scalable`, smaller versions are made too, so that a large picture stays smooth when it is shown small.
    bool uploadImage(GpuPicture& pic, const QImage& img, GpuPicture::Kind kind, bool scalable = false);
    bool ensureTexture(ComPtr<ID3D11Texture2D>& tex, ComPtr<ID3D11ShaderResourceView>& srv, int w, int h, DXGI_FORMAT format, bool scalable = false);

    D3DDevice m_d3d;
    std::unordered_map<QString, Source> m_sources;
    std::unordered_map<QString, TextEntry> m_texts;
    QSet<QString> m_reported;
    QStringList m_errors;
    quint64 m_frame = 0;
    bool m_useProxies = false;
};

} // namespace fw
