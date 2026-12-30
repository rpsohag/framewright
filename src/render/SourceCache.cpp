#include "render/SourceCache.h"

#include "core/Log.h"
#include "media/FrameConvert.h"
#include "media/MediaProbe.h"
#include "render/ClipLayout.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>

namespace fw {
namespace {

constexpr std::size_t kMaxSources = 10;
constexpr quint64 kKeepFrames = 90;
constexpr std::size_t kMaxTexts = 48;

void setColorInfo(GpuPicture& pic, const AVFrame* f)
{
    pic.matrix = effectiveColorspace(f);
    pic.fullRange = f->color_range == AVCOL_RANGE_JPEG || f->format == AV_PIX_FMT_YUVJ420P || f->format == AV_PIX_FMT_YUVJ422P || f->format == AV_PIX_FMT_YUVJ444P;
    pic.transfer = f->color_trc == AVCOL_TRC_SMPTE2084 ? 1 : f->color_trc == AVCOL_TRC_ARIB_STD_B67 ? 2 : 0;
}

} // namespace

void SourceCache::reportOnce(const QString& path, const QString& message)
{
    if (m_reported.contains(path)) return;
    m_reported.insert(path);
    qCWarning(lcRender) << "Source unavailable:" << path << message;
    m_errors.append(QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), message));
}

SourceCache::Source& SourceCache::ensure(const Project&, const Clip& c, const MediaAsset& a, TimeUs sourceTime)
{
    auto& s = m_sources[c.id];
    const QString& wanted = m_useProxies && !a.proxy.isEmpty() ? a.proxy : a.path;
    if (s.path != wanted) {
        s = Source{};
        s.path = wanted;
        m_reported.remove(a.path);
        s.pending = std::async(std::launch::async, [path = a.path, wanted, kind = a.kind, device = m_d3d.software ? nullptr : m_d3d.device, sourceTime] {
            Loaded r;
            if (kind == MediaKind::Image) {
                // Premultiplied, or the colour of transparent pixels would show at the edges when scaling.
                r.image = MediaProbe::loadImage(path, &r.error);
                if (!r.image.isNull()) r.image = std::move(r.image).convertToFormat(QImage::Format_ARGB32_Premultiplied);
            } else {
                if (wanted != path) r.decoder = VideoDecoder::open(wanted, device.Get(), &r.error);
                if (!r.decoder) r.decoder = VideoDecoder::open(path, device.Get(), &r.error);
                if (r.decoder) (void)r.decoder->frameAt(sourceTime); // have the first picture ready
            }
            return r;
        });
    }
    s.lastUsed = m_frame;
    return s;
}

void SourceCache::prefetch(const Project& p, const Clip& c, TimeUs sourceTime)
{
    if (c.type != ClipType::Media) return;
    if (const auto* a = p.asset(c.assetId); a && a->hasVideo() && !a->missing) ensure(p, c, *a, sourceTime);
}

const GpuPicture* SourceCache::media(const Project& p, const Clip& c, TimeUs sourceTime)
{
    const auto* a = p.asset(c.assetId);
    if (!a || !a->hasVideo()) return nullptr;
    if (a->missing) return nullptr;
    auto& s = ensure(p, c, *a, sourceTime);
    if (s.pending.valid()) {
        Loaded r = s.pending.get();
        if (r.decoder) {
            s.decoder = std::move(r.decoder);
        } else if (r.image.isNull() || !uploadImage(s.picture, r.image, GpuPicture::Kind::Premultiplied, true)) {
            s.failed = true;
            reportOnce(a->path, r.error);
        }
    }
    if (s.failed) return nullptr;
    if (s.decoder) {
        const AVFrame* f = s.decoder->frameAt(sourceTime);
        if (!f) {
            reportOnce(a->path, QStringLiteral("no picture could be decoded (%1)").arg(s.decoder->lastError()));
            return s.picture ? &s.picture : nullptr;
        }
        if (s.serial != s.decoder->frameSerial() || !s.picture) {
            if (!upload(s, f)) {
                reportOnce(a->path, QStringLiteral("the decoded picture format is not supported"));
                return nullptr;
            }
            s.serial = s.decoder->frameSerial();
            s.picture.rotation = s.decoder->rotation();
        }
    }
    return s.picture ? &s.picture : nullptr;
}

const GpuPicture* SourceCache::text(const TextStyle& t, QSizeF canvas, double scale, text::Moment moment)
{
    QString key;
    QDebug(&key).nospace() << t.family << t.size << t.color.rgba() << t.backgroundColor.rgba() << t.bold << t.italic << t.align << t.shadow << t.background
                           << '|' << t.outline << t.outlineColor.rgba() << '|' << t.glow << t.glowColor.rgba() << t.weight << t.capitals << int(t.motion) << '|' << t.accentColor.rgba()
                           << t.caption.isEmpty() << '|' << moment.word << '|' << moment.step << '|' << qRound(scale * 1000) << canvas << t.text;
    auto& e = m_texts[key];
    e.lastUsed = m_frame;
    if (!e.picture) {
        const QImage img = text::render(t, canvas, scale, moment);
        if (!uploadImage(e.picture, img, GpuPicture::Kind::Premultiplied)) return nullptr;
    }
    return &e.picture;
}

void SourceCache::nextFrame()
{
    ++m_frame;
    const auto evict = [&](auto& map, std::size_t limit) {
        while (map.size() > limit) {
            auto oldest = map.begin();
            for (auto it = map.begin(); it != map.end(); ++it)
                if (it->second.lastUsed < oldest->second.lastUsed) oldest = it;
            if (oldest->second.lastUsed + 2 >= m_frame) break; // everything is in use right now
            map.erase(oldest);
        }
    };
    evict(m_sources, kMaxSources);
    evict(m_texts, kMaxTexts);
    // Decoders hold a lot of GPU memory; let go of those from clips that ended a while ago.
    std::erase_if(m_sources, [&](const auto& kv) {
        return kv.second.decoder && kv.second.lastUsed + kKeepFrames < m_frame && m_sources.size() > 3;
    });
}

bool SourceCache::ensureTexture(ComPtr<ID3D11Texture2D>& tex, ComPtr<ID3D11ShaderResourceView>& srv, int w, int h, DXGI_FORMAT format, bool scalable)
{
    if (tex) {
        D3D11_TEXTURE2D_DESC d{};
        tex->GetDesc(&d);
        if (int(d.Width) == w && int(d.Height) == h && d.Format == format) return true;
    }
    tex.Reset();
    srv.Reset();
    D3D11_TEXTURE2D_DESC d{};
    d.Width = UINT(w);
    d.Height = UINT(h);
    d.MipLevels = d.ArraySize = 1;
    d.Format = format;
    d.SampleDesc.Count = 1;
    d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (scalable) {
        d.MipLevels = 0; // all sizes
        d.BindFlags |= D3D11_BIND_RENDER_TARGET;
        d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    }
    HRESULT hr = m_d3d.device->CreateTexture2D(&d, nullptr, &tex);
    if (SUCCEEDED(hr) && format != DXGI_FORMAT_NV12 && format != DXGI_FORMAT_P010) hr = m_d3d.device->CreateShaderResourceView(tex.Get(), nullptr, &srv);
    if (FAILED(hr)) qCWarning(lcRender) << "Source texture" << w << "x" << h << "format" << int(format) << hresultString(hr);
    return SUCCEEDED(hr);
}

bool SourceCache::uploadImage(GpuPicture& pic, const QImage& img, GpuPicture::Kind kind, bool scalable)
{
    if (img.isNull() || !ensureTexture(pic.tex0, pic.srv0, img.width(), img.height(), DXGI_FORMAT_B8G8R8A8_UNORM, scalable)) return false;
    m_d3d.context->UpdateSubresource(pic.tex0.Get(), 0, nullptr, img.constBits(), UINT(img.bytesPerLine()), 0);
    if (scalable) m_d3d.context->GenerateMips(pic.srv0.Get());
    pic.kind = kind;
    pic.width = img.width();
    pic.height = img.height();
    return true;
}

bool SourceCache::upload(Source& s, const AVFrame* f)
{
    return f->format == AV_PIX_FMT_D3D11 ? uploadHardware(s.picture, f) : uploadSoftware(s, f);
}

bool SourceCache::uploadHardware(GpuPicture& pic, const AVFrame* f)
{
    // Decoder surfaces cannot be sampled directly, so copy the slice into a texture of our own (GPU to GPU).
    auto* src = reinterpret_cast<ID3D11Texture2D*>(f->data[0]);
    const auto slice = UINT(reinterpret_cast<intptr_t>(f->data[1]));
    D3D11_TEXTURE2D_DESC sd{};
    src->GetDesc(&sd);
    if (sd.Format != DXGI_FORMAT_NV12 && sd.Format != DXGI_FORMAT_P010) return false;
    const int w = (f->width + 1) & ~1, h = (f->height + 1) & ~1;
    if (pic.format != sd.Format || pic.width != w || pic.height != h || !pic.srv0) {
        pic = {};
        if (!ensureTexture(pic.tex0, pic.srv0, w, h, sd.Format)) return false;
        const bool ten = sd.Format == DXGI_FORMAT_P010;
        D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
        vd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        vd.Texture2D.MipLevels = 1;
        vd.Format = ten ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM;
        if (FAILED(m_d3d.device->CreateShaderResourceView(pic.tex0.Get(), &vd, &pic.srv0))) return false;
        vd.Format = ten ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM;
        if (FAILED(m_d3d.device->CreateShaderResourceView(pic.tex0.Get(), &vd, &pic.srv1))) return false;
        pic.format = sd.Format;
        pic.width = w;
        pic.height = h;
        pic.kind = GpuPicture::Kind::Yuv;
    }
    const D3D11_BOX box{0, 0, 0, UINT(w), UINT(h), 1};
    m_d3d.context->CopySubresourceRegion(pic.tex0.Get(), 0, 0, 0, 0, src, slice, &box);
    setColorInfo(pic, f);
    return true;
}

bool SourceCache::uploadSoftware(Source& s, const AVFrame* f)
{
    const auto* desc = av_pix_fmt_desc_get(AVPixelFormat(f->format));
    if (!desc) return false;
    const bool rgb = desc->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_ALPHA | AV_PIX_FMT_FLAG_PAL);
    const AVPixelFormat target = rgb ? AV_PIX_FMT_BGRA : AV_PIX_FMT_NV12;
    const int w = rgb ? f->width : (f->width + 1) & ~1;
    const int h = rgb ? f->height : (f->height + 1) & ~1;
    if (!s.sws || s.swsFormat != f->format || s.swsWidth != f->width || s.swsHeight != f->height) {
        s.sws.reset(sws_getContext(f->width, f->height, AVPixelFormat(f->format), w, h, target, SWS_BILINEAR, nullptr, nullptr, nullptr));
        if (!s.sws) return false;
        s.swsFormat = f->format;
        s.swsWidth = f->width;
        s.swsHeight = f->height;
        s.picture = {};
        const bool full = f->color_range == AVCOL_RANGE_JPEG;
        // YUV keeps its own matrix and range; the shader converts. RGB comes out ready to show.
        applyColorspace(s.sws.get(), f, rgb ? AVCOL_SPC_BT709 : effectiveColorspace(f), rgb || full);
    }
    const int stride = rgb ? w * 4 : w;
    s.scratch.resize(std::size_t(stride) * h * (rgb ? 2 : 3) / 2 + 64);
    if (rgb) s.scratch.resize(std::size_t(stride) * h + 64);
    uint8_t* dst[4] = {s.scratch.data(), rgb ? nullptr : s.scratch.data() + std::size_t(stride) * h, nullptr, nullptr};
    const int strides[4] = {stride, rgb ? 0 : stride, 0, 0};
    if (sws_scale(s.sws.get(), f->data, f->linesize, 0, f->height, dst, strides) <= 0) return false;
    auto& pic = s.picture;
    if (!ensureTexture(pic.tex0, pic.srv0, w, h, rgb ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8_UNORM)) return false;
    m_d3d.context->UpdateSubresource(pic.tex0.Get(), 0, nullptr, dst[0], UINT(stride), 0);
    if (!rgb) {
        if (!ensureTexture(pic.tex1, pic.srv1, w / 2, h / 2, DXGI_FORMAT_R8G8_UNORM)) return false;
        m_d3d.context->UpdateSubresource(pic.tex1.Get(), 0, nullptr, dst[1], UINT(stride), 0);
    }
    pic.kind = rgb ? GpuPicture::Kind::Straight : GpuPicture::Kind::Yuv;
    pic.width = w;
    pic.height = h;
    setColorInfo(pic, f);
    return true;
}

} // namespace fw
