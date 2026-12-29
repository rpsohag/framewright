#include "media/Ffmpeg.h"

#include "core/Log.h"

#include <QDir>
#include <QFileInfo>
#include <cmath>

namespace fw::ff {

QString errorString(int code)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, buf, sizeof buf);
    return QString::fromUtf8(buf);
}

void installLogging()
{
    av_log_set_level(AV_LOG_WARNING);
    av_log_set_callback([](void* ctx, int level, const char* fmt, va_list args) {
        if (level > av_log_get_level()) return;
        thread_local int printPrefix = 1;
        char line[1024];
        av_log_format_line2(ctx, level, fmt, args, line, sizeof line, &printPrefix);
        const QString msg = QString::fromUtf8(line).trimmed();
        if (msg.isEmpty()) return;
        if (level <= AV_LOG_ERROR) qCWarning(lcMedia).noquote() << "ffmpeg:" << msg;
        else qCInfo(lcMedia).noquote() << "ffmpeg:" << msg;
    });
}

QString versionString() { return QString::fromUtf8(av_version_info()) + QStringLiteral(" (") + QString::fromUtf8(avcodec_license()) + QLatin1Char(')'); }

OpenResult openInput(const QString& path)
{
    OpenResult r;
    const QFileInfo info(path);
    if (!info.exists()) {
        r.error = QStringLiteral("The file no longer exists. It may have been moved, renamed, or be on a drive that is not connected.");
        return r;
    }
    if (info.size() == 0) {
        r.error = QStringLiteral("The file is empty. If it is still downloading or syncing, wait for it to finish.");
        return r;
    }
    AVFormatContext* raw = nullptr;
    int rc = avformat_open_input(&raw, QDir::toNativeSeparators(path).toUtf8().constData(), nullptr, nullptr);
    if (rc < 0) {
        if (rc == AVERROR(EACCES) || rc == AVERROR(EPERM))
            r.error = QStringLiteral("Windows denied access to the file. Check its permissions, or whether another program has locked it.");
        else if (rc == AVERROR_INVALIDDATA)
            r.error = QStringLiteral("This is not a media file Framewright can read, or it is damaged. Try converting it to MP4 (H.264/AAC).");
        else
            r.error = QStringLiteral("The file could not be opened (%1).").arg(errorString(rc));
        qCWarning(lcMedia) << "avformat_open_input failed:" << path << errorString(rc);
        return r;
    }
    r.ctx.reset(raw);
    rc = avformat_find_stream_info(raw, nullptr);
    if (rc < 0) {
        r.error = QStringLiteral("The file's streams could not be read (%1). It may be incomplete or damaged.").arg(errorString(rc));
        qCWarning(lcMedia) << "avformat_find_stream_info failed:" << path << errorString(rc);
        r.ctx.reset();
    }
    return r;
}

int bestVideoStream(AVFormatContext* ctx)
{
    const int i = av_find_best_stream(ctx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (i < 0 || !(ctx->streams[i]->disposition & AV_DISPOSITION_ATTACHED_PIC)) return i;
    for (unsigned s = 0; s < ctx->nb_streams; ++s)
        if (ctx->streams[s]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && !(ctx->streams[s]->disposition & AV_DISPOSITION_ATTACHED_PIC)) return int(s);
    return -1; // only cover art: treat the file as audio
}

int bestAudioStream(AVFormatContext* ctx) { return av_find_best_stream(ctx, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0); }

int streamRotation(const AVStream* s)
{
    const auto* sd = av_packet_side_data_get(s->codecpar->coded_side_data, s->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    if (!sd || sd->size < 9 * sizeof(int32_t)) return 0;
    const double angle = -av_display_rotation_get(reinterpret_cast<const int32_t*>(sd->data));
    if (std::isnan(angle)) return 0;
    return ((int(std::lround(angle / 90.0)) * 90) % 360 + 360) % 360;
}

} // namespace fw::ff
