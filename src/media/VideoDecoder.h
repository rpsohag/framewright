#pragma once

#include "core/Types.h"
#include "media/Ffmpeg.h"

#include <QString>
#include <memory>

struct ID3D11Device;

namespace fw {

/// Random-access video decoding for one stream. Not thread safe; each user owns its own decoder.
class VideoDecoder {
public:
    /// keyframesOnly trades accuracy for speed (timeline thumbnails).
    /// With a device, decoding is attempted on the GPU (D3D11VA) and falls back to software on any failure.
    [[nodiscard]] static std::unique_ptr<VideoDecoder> open(const QString& path, ID3D11Device* device, QString* error,
                                                            bool keyframesOnly = false);

    /// The frame on screen at `t` (source time from 0). Sequential calls decode forward; jumps seek. Past the end the
    /// last frame is returned. The pointer stays valid until the next call. Null if nothing could be decoded.
    [[nodiscard]] const AVFrame* frameAt(TimeUs t);
    /// Goes on to the next picture, or to the first one, and says when it is shown. Null after the last.
    [[nodiscard]] const AVFrame* nextFrame(TimeUs* time);
    /// Changes whenever frameAt() returns a different picture.
    [[nodiscard]] quint64 frameSerial() const { return m_serial; }

    [[nodiscard]] int rotation() const { return m_rotation; }
    [[nodiscard]] double pixelAspect() const { return m_sar; }
    [[nodiscard]] bool isHardware() const { return m_hwDevice != nullptr; }
    [[nodiscard]] QString lastError() const { return m_error; }

private:
    VideoDecoder() = default;
    bool openCodec(ID3D11Device* device, QString* error);
    bool seek(TimeUs t);
    /// Decodes one more frame into m_next. False at end of stream or on error.
    bool decodeNext();
    [[nodiscard]] TimeUs frameTime(const AVFrame* f) const;
    const AVFrame* lookup(TimeUs t);

    QString m_path;
    ff::Ptr<AVFormatContext> m_format;
    ff::Ptr<AVBufferRef> m_hwDevice;
    ff::Ptr<AVCodecContext> m_codec;
    ff::Ptr<AVPacket> m_packet;
    ff::Ptr<AVFrame> m_current; ///< latest frame at or before the requested time
    ff::Ptr<AVFrame> m_next;    ///< first frame after it
    int m_stream = -1;
    TimeUs m_startTime = 0;
    int m_rotation = 0;
    double m_sar = 1;
    bool m_haveCurrent = false;
    bool m_haveNext = false;
    bool m_eof = false;
    bool m_draining = false;
    quint64 m_serial = 0;
    int m_errors = 0;
    bool m_keyframesOnly = false;
    QString m_error;
};

} // namespace fw
