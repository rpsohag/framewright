#pragma once

#include "media/Ffmpeg.h"

#include <QImage>
#include <QSize>

namespace fw {

/// CPU conversion of a decoded software frame. `size` is the output size before rotation; an empty size keeps the source size.
[[nodiscard]] QImage frameToImage(const AVFrame* frame, QSize size, int rotation);
/// Sets the YUV matrix and range on a scaler from the frame's tags (BT.709 for untagged HD, BT.601 for untagged SD).
void applyColorspace(SwsContext* sws, const AVFrame* src, AVColorSpace dstSpace, bool dstFull);
[[nodiscard]] AVColorSpace effectiveColorspace(const AVFrame* f);

} // namespace fw
