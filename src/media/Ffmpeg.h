#pragma once

#include <QString>
#include <memory>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/cpu.h>
#include <libavutil/display.h>
#include <libavutil/error.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

/// The only header that exposes FFmpeg. Owning pointers below release every native object; raw AV* pointers elsewhere are
/// always non-owning.
namespace fw::ff {

struct Deleter {
    void operator()(AVFormatContext* p) const { avformat_close_input(&p); }
    void operator()(AVCodecContext* p) const { avcodec_free_context(&p); }
    void operator()(AVFrame* p) const { av_frame_free(&p); }
    void operator()(AVPacket* p) const { av_packet_free(&p); }
    void operator()(SwsContext* p) const { sws_freeContext(p); }
    void operator()(SwrContext* p) const { swr_free(&p); }
    void operator()(AVBufferRef* p) const { av_buffer_unref(&p); }
};
template <typename T> using Ptr = std::unique_ptr<T, Deleter>;

/// Output contexts are closed differently from input contexts.
struct OutputDeleter {
    void operator()(AVFormatContext* p) const
    {
        if (p->pb && !(p->oformat->flags & AVFMT_NOFILE)) avio_closep(&p->pb);
        avformat_free_context(p);
    }
};
using OutputPtr = std::unique_ptr<AVFormatContext, OutputDeleter>;

[[nodiscard]] QString errorString(int code);
/// Sends FFmpeg's own log through Qt logging (warnings and up).
void installLogging();
[[nodiscard]] QString versionString();

struct OpenResult {
    Ptr<AVFormatContext> ctx;
    QString error; ///< user-facing, set when ctx is null
};
/// Opens a file and reads stream info, translating failures into messages a user can act on.
[[nodiscard]] OpenResult openInput(const QString& path);

/// The stream to show as video: ignores cover art unless there is nothing else.
[[nodiscard]] int bestVideoStream(AVFormatContext* ctx);
[[nodiscard]] int bestAudioStream(AVFormatContext* ctx);
/// Clockwise rotation from the display matrix: 0, 90, 180 or 270.
[[nodiscard]] int streamRotation(const AVStream* s);

} // namespace fw::ff
