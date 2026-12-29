#include "media/FrameConvert.h"

#include <QTransform>

namespace fw {

AVColorSpace effectiveColorspace(const AVFrame* f)
{
    if (f->colorspace != AVCOL_SPC_UNSPECIFIED && f->colorspace != AVCOL_SPC_RGB) return f->colorspace;
    return f->height >= 720 || f->width >= 1280 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
}

void applyColorspace(SwsContext* sws, const AVFrame* src, AVColorSpace dstSpace, bool dstFull)
{
    const bool srcFull = src->color_range == AVCOL_RANGE_JPEG || src->format == AV_PIX_FMT_YUVJ420P || src->format == AV_PIX_FMT_YUVJ422P
        || src->format == AV_PIX_FMT_YUVJ444P;
    sws_setColorspaceDetails(sws, sws_getCoefficients(effectiveColorspace(src)), srcFull, sws_getCoefficients(dstSpace), dstFull, 0, 1 << 16, 1 << 16);
}

QImage frameToImage(const AVFrame* f, QSize size, int rotation)
{
    if (!f || f->width <= 0 || f->height <= 0) return {};
    if (size.isEmpty()) size = {f->width, f->height};
    ff::Ptr<SwsContext> sws(sws_getContext(f->width, f->height, AVPixelFormat(f->format), size.width(), size.height(), AV_PIX_FMT_BGRA,
                                           SWS_BICUBIC, nullptr, nullptr, nullptr));
    if (!sws) return {};
    applyColorspace(sws.get(), f, AVCOL_SPC_BT709, true);
    QImage img(size, QImage::Format_ARGB32);
    if (img.isNull()) return {};
    uint8_t* dst[4] = {img.bits(), nullptr, nullptr, nullptr};
    const int stride[4] = {int(img.bytesPerLine()), 0, 0, 0};
    sws_scale(sws.get(), f->data, f->linesize, 0, f->height, dst, stride);
    return rotation ? img.transformed(QTransform().rotate(rotation)) : img;
}

} // namespace fw
