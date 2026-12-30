#include "render/Compositor.h"

#include "core/Keyframes.h"
#include "core/Log.h"
#include "render/ClipLayout.h"
#include "render/ColorTable.h"
#include "render/EffectShaders.h"
#include "render/MoreEffectShaders.h"
#include "render/Shaders.h"
#include "timeline/EditOps.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QMutex>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <d3dcompiler.h>
#include <future>
#include <thread>

namespace fw {

struct Compositor::Params {
    float yuv[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    float adjust[4] = {0, 0, 0, 1};
    float color[4] = {0, 0, 0, 1};
    float misc[4] = {0, 1, 0, 0};
    int mode[4] = {0, 0, 0, 0};
    float key[4] = {0, 0, 0, 0};
    float keying[4] = {0, 0, 0, 0};
    float look[4] = {0, 0, 0, 0};
};

namespace {

void yuvMatrix(const GpuPicture& pic, float (&m)[3][4])
{
    double kr = 0.2126, kb = 0.0722;
    if (pic.matrix == AVCOL_SPC_SMPTE170M || pic.matrix == AVCOL_SPC_BT470BG || pic.matrix == AVCOL_SPC_FCC) kr = 0.299, kb = 0.114;
    else if (pic.matrix == AVCOL_SPC_BT2020_NCL || pic.matrix == AVCOL_SPC_BT2020_CL) kr = 0.2627, kb = 0.0593;
    else if (pic.matrix == AVCOL_SPC_SMPTE240M) kr = 0.212, kb = 0.087;
    const double kg = 1 - kr - kb;
    const double ys = pic.fullRange ? 1.0 : 255.0 / 219.0, cs = pic.fullRange ? 1.0 : 255.0 / 224.0;
    const double y0 = pic.fullRange ? 0.0 : 16.0 / 255.0, c0 = 128.0 / 255.0;
    const double r = 2 * (1 - kr) * cs, b = 2 * (1 - kb) * cs;
    const double gu = -2 * (1 - kb) * kb / kg * cs, gv = -2 * (1 - kr) * kr / kg * cs;
    const double rows[3][3] = {{ys, 0, r}, {ys, gu, gv}, {ys, b, 0}};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) m[i][j] = float(rows[i][j]);
        m[i][3] = float(-(rows[i][0] * y0 + (rows[i][1] + rows[i][2]) * c0));
    }
}

/// Compiled once for the whole program; null if that failed.
ComPtr<ID3DBlob> effectCode(EffectType type)
{
    static QMutex mutex;
    static std::map<EffectType, std::shared_future<ComPtr<ID3DBlob>>> compiled;
    std::promise<ComPtr<ID3DBlob>> mine;
    {
        QMutexLocker lock(&mutex);
        if (const auto it = compiled.find(type); it != compiled.end()) {
            const auto other = it->second; // done, or being made on another thread
            lock.unlock();
            return other.get();
        }
        compiled[type] = mine.get_future().share();
    }
    const QByteArray number = QByteArray::number(int(type));
    const D3D_SHADER_MACRO defines[] = {{"EFFECT", number.constData()}, {nullptr, nullptr}};
    const QByteArray source = QByteArray(kEffectTools) + (int(type) < kFirstMoreEffect ? kEffects : kMoreEffects) + kEffectEnd;
    ComPtr<ID3DBlob> code, messages;
    const HRESULT hr = D3DCompile(source.constData(), SIZE_T(source.size()), "effects.hlsl", defines, nullptr, "psEffect", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &code, &messages);
    if (FAILED(hr)) {
        qCCritical(lcRender) << "Effect shader" << int(type) << (messages ? QString::fromUtf8(static_cast<const char*>(messages->GetBufferPointer())) : hresultString(hr));
        code.Reset();
    }
    mine.set_value(code);
    return code;
}

} // namespace

std::unique_ptr<Compositor> Compositor::create(D3DDevice device, QString* error)
{
    std::unique_ptr<Compositor> c(new Compositor(std::move(device)));
    if (!c->init(error)) return nullptr;
    return c;
}

bool Compositor::init(QString* error)
{
    QElapsedTimer clock;
    clock.start();
    auto* dev = m_d3d.device.Get();
    const auto compile = [&](const char* entry, const char* target) {
        ComPtr<ID3DBlob> code, messages;
        const HRESULT hr = D3DCompile(kShaderSource, sizeof kShaderSource - 1, "framewright.hlsl", nullptr, nullptr, entry, target,
                                      D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &messages);
        if (FAILED(hr)) {
            const QString text = messages ? QString::fromUtf8(static_cast<const char*>(messages->GetBufferPointer())) : hresultString(hr);
            qCCritical(lcRender) << "Shader" << entry << text;
            if (error) *error = QStringLiteral("A graphics shader failed to compile. See the log for details.");
            return ComPtr<ID3DBlob>();
        }
        return code;
    };
    const auto vs = compile("vsQuad", "vs_5_0");
    if (!vs) return false;
    HRESULT hr = dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &m_vs);
    const D3D11_INPUT_ELEMENT_DESC elements[] = {{"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                 {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    if (SUCCEEDED(hr)) hr = dev->CreateInputLayout(elements, 2, vs->GetBufferPointer(), vs->GetBufferSize(), &m_layout);
    const std::pair<const char*, ComPtr<ID3D11PixelShader>*> shaders[] = {{"psLayer", &m_psLayer}, {"psTransition", &m_psTransition}, {"psBlit", &m_psBlit},
                                                                          {"psSolid", &m_psSolid}, {"psLuma", &m_psLuma},             {"psChroma", &m_psChroma}};
    for (const auto& [name, out] : shaders) {
        const auto code = compile(name, "ps_5_0");
        if (!code) return false;
        if (SUCCEEDED(hr)) hr = dev->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &*out);
    }
    D3D11_BUFFER_DESC bd{};
    bd.Usage = D3D11_USAGE_DYNAMIC;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    bd.ByteWidth = sizeof(Vertex) * 4;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    if (SUCCEEDED(hr)) hr = dev->CreateBuffer(&bd, nullptr, &m_vertices);
    static_assert(sizeof(Params) % 16 == 0);
    bd.ByteWidth = sizeof(Params);
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (SUCCEEDED(hr)) hr = dev->CreateBuffer(&bd, nullptr, &m_params);
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (SUCCEEDED(hr)) hr = dev->CreateSamplerState(&sd, &m_sampler);
    D3D11_BLEND_DESC bl{};
    auto& rt = bl.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = rt.SrcBlendAlpha = D3D11_BLEND_ONE;
    rt.DestBlend = rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (SUCCEEDED(hr)) hr = dev->CreateBlendState(&bl, &m_blend);
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    if (SUCCEEDED(hr)) hr = dev->CreateRasterizerState(&rd, &m_raster);
    if (FAILED(hr)) {
        qCCritical(lcRender) << "Compositor setup failed" << hresultString(hr);
        if (error) *error = QStringLiteral("The graphics pipeline could not be created (%1).").arg(hresultString(hr));
        return false;
    }
    m_sources = std::make_unique<SourceCache>(m_d3d);
    qCInfo(lcRender) << "Compositor ready on" << m_d3d.adapterName << (m_d3d.software ? "(software)" : "") << "after" << clock.elapsed() << "ms";
    return true;
}

void Compositor::drawQuad(ID3D11RenderTargetView* rtv, int w, int h, const Vertex (&v)[4], const Params& params, ID3D11PixelShader* ps,
                          ID3D11ShaderResourceView* t0, ID3D11ShaderResourceView* t1, bool blend, ID3D11ShaderResourceView* table)
{
    auto* ctx = m_d3d.context.Get();
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(ctx->Map(m_vertices.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    std::memcpy(m.pData, v, sizeof v);
    ctx->Unmap(m_vertices.Get(), 0);
    if (FAILED(ctx->Map(m_params.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return;
    std::memcpy(m.pData, &params, sizeof params);
    ctx->Unmap(m_params.Get(), 0);

    const UINT stride = sizeof(Vertex), offset = 0;
    const D3D11_VIEWPORT vp{0, 0, float(w), float(h), 0, 1};
    ID3D11ShaderResourceView* const srvs[] = {t0, t1, table};
    ctx->IASetInputLayout(m_layout.Get());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->IASetVertexBuffers(0, 1, m_vertices.GetAddressOf(), &stride, &offset);
    ctx->VSSetShader(m_vs.Get(), nullptr, 0);
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(m_raster.Get());
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ctx->OMSetBlendState(blend ? m_blend.Get() : nullptr, nullptr, 0xffffffff);
    ctx->PSSetShader(ps, nullptr, 0);
    ctx->PSSetConstantBuffers(0, 1, m_params.GetAddressOf());
    ctx->PSSetSamplers(0, 1, m_sampler.GetAddressOf());
    ctx->PSSetShaderResources(0, 3, srvs);
    ctx->Draw(4, 0);
    // A texture still bound for reading cannot be a render target in the next pass.
    ID3D11ShaderResourceView* const none[] = {nullptr, nullptr};
    ctx->PSSetShaderResources(0, 2, none);
}

void Compositor::ensureLayers(int w, int h)
{
    if (m_layerA && m_layerA.width == w && m_layerA.height == h) return;
    m_layerA = RenderTarget::create(m_d3d.device.Get(), w, h);
    m_layerB = RenderTarget::create(m_d3d.device.Get(), w, h);
}

void Compositor::prepareEffects(std::stop_token stop)
{
    std::atomic<int> next = 0;
    std::vector<std::jthread> workers;
    for (unsigned i = 0; i < std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u); ++i)
        workers.emplace_back([&next, &stop] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            for (int i; !stop.stop_requested() && (i = next++) < effectInfos().size();) (void)effectCode(effectInfos()[i].type);
        });
}

ID3D11PixelShader* Compositor::effectShader(EffectType type)
{
    const auto [it, fresh] = m_effects.try_emplace(type);
    if (fresh)
        if (const auto code = effectCode(type)) m_d3d.device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &it->second);
    return it->second.Get();
}

Compositor::EffectLayers* Compositor::effectLayers(int w, int h)
{
    constexpr std::size_t kSizes = 4;
    auto it = std::find_if(m_effectLayers.begin(), m_effectLayers.end(), [&](const EffectLayers& l) { return l.a.width == w && l.a.height == h; });
    if (it == m_effectLayers.end()) {
        if (m_effectLayers.size() >= kSizes) m_effectLayers.erase(std::min_element(m_effectLayers.begin(), m_effectLayers.end(), [](const auto& l, const auto& r) { return l.lastUsed < r.lastUsed; }));
        EffectLayers fresh{RenderTarget::create(m_d3d.device.Get(), w, h, DXGI_FORMAT_B8G8R8A8_UNORM, true), RenderTarget::create(m_d3d.device.Get(), w, h, DXGI_FORMAT_B8G8R8A8_UNORM, true)};
        if (!fresh.a || !fresh.b) return nullptr;
        m_effectLayers.push_back(std::move(fresh));
        it = m_effectLayers.end() - 1;
    }
    it->lastUsed = ++m_effectUse;
    return &*it;
}

const RenderTarget& Compositor::applyEffect(const Effect& effect, double seconds, EffectLayers& layers)
{
    auto* shader = effectShader(effect.type);
    if (!shader) return layers.a;
    Params params;
    params.adjust[0] = float(std::clamp(effect.amount, 0.0, 1.0));
    params.misc[0] = float(std::fmod(seconds, 1000.0)); // large numbers would lose precision
    params.misc[1] = float(layers.a.width) / float(layers.a.height);
    params.misc[2] = 1.0f / float(layers.a.width);
    params.misc[3] = 1.0f / float(layers.a.height);
    const Vertex full[4] = {{-1, 1, 0, 0}, {1, 1, 1, 0}, {-1, -1, 0, 1}, {1, -1, 1, 1}};
    m_d3d.context->GenerateMips(layers.a.srv.Get());
    drawQuad(layers.b.rtv.Get(), layers.b.width, layers.b.height, full, params, shader, layers.a.srv.Get(), nullptr, false);
    return layers.b;
}

const Compositor::FilterTable& Compositor::filterTable(const QString& filter)
{
    const auto [it, fresh] = m_filters.try_emplace(filter);
    if (!fresh) return it->second;
    QString error;
    const auto table = ColorTable::load(filter, &error);
    if (!table) {
        qCWarning(lcRender) << "Filter" << filter << error;
        m_errors.append(isFilterFile(filter) ? QStringLiteral("The LUT file %1 cannot be used, so its colours are not shown. %2").arg(QFileInfo(filter).fileName(), error) : error);
        return it->second;
    }
    std::vector<std::uint16_t> texels;
    texels.reserve(table.colors.size() * 4);
    for (const auto& c : table.colors) {
        for (const float v : c) texels.push_back(std::uint16_t(std::lround(std::clamp(v, 0.0f, 1.0f) * 65535)));
        texels.push_back(65535);
    }
    const UINT n = UINT(table.size);
    const CD3D11_TEXTURE3D_DESC desc(DXGI_FORMAT_R16G16B16A16_UNORM, n, n, n, 1, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
    const D3D11_SUBRESOURCE_DATA data{texels.data(), n * 8, n * n * 8};
    ComPtr<ID3D11Texture3D> texture;
    HRESULT hr = m_d3d.device->CreateTexture3D(&desc, &data, &texture);
    if (SUCCEEDED(hr)) hr = m_d3d.device->CreateShaderResourceView(texture.Get(), nullptr, &it->second.srv);
    if (FAILED(hr)) qCWarning(lcRender) << "Filter texture" << hresultString(hr);
    it->second.size = table.size;
    return it->second;
}

void Compositor::drawClip(const Project& p, const Clip& clip, TimeUs t, const Block& effect, const RenderTarget& out)
{
    const Clip c = posedAt(clip, t);
    const QSizeF canvas(out.width, out.height);
    const GpuPicture* pic = nullptr;
    ID3D11ShaderResourceView* table = nullptr;
    bool offline = false;
    QRectF area = contentRect(p, c, canvas);
    QRectF part(c.cropLeft, c.cropTop, 1 - c.cropLeft - c.cropRight, 1 - c.cropTop - c.cropBottom); // of the picture
    Params params;
    if (c.type == ClipType::Text) {
        if (c.text.text.trimmed().isEmpty()) return;
        pic = m_sources->text(c.text, canvas, largestScale(clip), text::momentAt(c.text, t - c.start, c.duration));
    } else {
        pic = m_sources->media(p, c, std::max<TimeUs>(0, c.sourceTime(t))); // a transition may show it before its start
        if (pic) {
            params.adjust[0] = float(c.brightness);
            params.adjust[1] = float(c.contrast);
            params.adjust[2] = float(c.saturation);
            if (!c.filter.isEmpty() && c.filterAmount > 0) {
                const auto& f = filterTable(c.filter);
                table = f.srv.Get();
                params.look[0] = table ? float(c.filterAmount) : 0;
                params.look[1] = float(f.size);
            }
            if (c.key.on) {
                const auto& k = c.key.color;
                const auto [low, high] = std::minmax({k.redF(), k.greenF(), k.blueF()});
                params.key[0] = k.redF();
                params.key[1] = k.greenF();
                params.key[2] = k.blueF();
                params.key[3] = high - low < 0.12f ? 2.0f : 1.0f; // greys have no colour to go by
                params.keying[0] = float(c.key.range);
                params.keying[1] = float(c.key.softness);
                params.keying[2] = float(c.key.spill);
            }
        } else {
            offline = true;
            TextStyle notice;
            const auto* a = p.asset(c.assetId);
            notice.text = a && !a->missing ? QStringLiteral("Cannot show %1").arg(a->name) : QStringLiteral("Media offline\n%1").arg(p.clipLabel(c));
            notice.size = 44;
            notice.shadow = false;
            notice.background = true;
            notice.backgroundColor = QColor(120, 32, 40);
            pic = m_sources->text(notice, canvas, 1);
            const QSizeF size = text::measure(notice, canvas);
            area = {{-size.width() / 2, -size.height() / 2}, size};
            part = {0, 0, 1, 1};
        }
    }
    if (!pic) return;

    const float opacity = float(std::clamp(c.opacity, 0.0, 1.0));
    params.adjust[3] = opacity;
    params.mode[0] = int(pic->kind);
    params.mode[1] = pic->transfer;
    if (pic->kind == GpuPicture::Kind::Yuv) yuvMatrix(*pic, params.yuv);

    const QTransform tr = clipTransform(c, canvas);
    const QPointF corners[4] = {area.topLeft(), area.topRight(), area.bottomLeft(), area.bottomRight()};
    // Texture corner shown at each output corner, for sources stored rotated.
    static constexpr float uv[4][4][2] = {{{0, 0}, {1, 0}, {0, 1}, {1, 1}}, {{0, 1}, {0, 0}, {1, 1}, {1, 0}}, {{1, 1}, {0, 1}, {1, 0}, {0, 0}}, {{1, 0}, {1, 1}, {0, 0}, {0, 1}}};
    int rotation = pic->rotation / 90 & 3;
    const auto textureAt = [&](int corner) {
        const double x = corner % 2 ? part.right() : part.left(), y = corner / 2 ? part.bottom() : part.top();
        const auto& k = uv[rotation];
        const auto mix = [&](int i) { return float(k[0][i] + x * (k[1][i] - k[0][i]) + y * (k[2][i] - k[0][i])); };
        return std::pair(mix(0), mix(1));
    };
    ID3D11ShaderResourceView *picture = pic->srv0.Get(), *chroma = pic->srv1.Get();
    if (effect && !offline) {
        // The upright picture by itself, about as large as it will be shown; the effect works on that.
        const QSizeF shown = area.size() * c.scale, limit = canvas * 2;
        const double shrink = std::min({1.0, limit.width() / shown.width(), limit.height() / shown.height(), 8192 / std::max(shown.width(), shown.height())});
        const int w = std::max(8, int(std::lround(shown.width() * shrink))), h = std::max(8, int(std::lround(shown.height() * shrink)));
        if (auto* layers = effectLayers(w, h)) {
            Vertex full[4];
            for (int i = 0; i < 4; ++i) {
                const auto [s, u] = textureAt(i);
                full[i] = {i % 2 ? 1.0f : -1.0f, i / 2 ? -1.0f : 1.0f, s, u};
            }
            params.adjust[3] = 1;
            drawQuad(layers->a.rtv.Get(), w, h, full, params, m_psLayer.Get(), picture, chroma, false, table);
            const auto& done = applyEffect(*effect.effect, double(t - effect.start) / kSecond, *layers);
            m_d3d.context->GenerateMips(done.srv.Get());
            params = {};
            params.adjust[3] = opacity;
            params.mode[0] = int(GpuPicture::Kind::Premultiplied);
            picture = done.srv.Get();
            chroma = table = nullptr;
            rotation = 0;
            part = {0, 0, 1, 1};
        }
    }
    Vertex v[4];
    for (int i = 0; i < 4; ++i) {
        const QPointF pt = tr.map(corners[i]);
        const auto [s, u] = textureAt(i);
        v[i] = {float(pt.x() / out.width * 2 - 1), float(1 - pt.y() / out.height * 2), s, u};
    }
    drawQuad(out.rtv.Get(), out.width, out.height, v, params, m_psLayer.Get(), picture, chroma, true, table);
}

void Compositor::render(const Project& p, TimeUs t, const RenderTarget& out)
{
    constexpr float black[] = {0, 0, 0, 1}, clear[] = {0, 0, 0, 0};
    auto* ctx = m_d3d.context.Get();
    m_sources->nextFrame();
    ctx->ClearRenderTargetView(out.rtv.Get(), black);
    for (int ti = int(p.tracks.size()) - 1; ti >= 0; --ti) {
        const auto& track = p.tracks[ti];
        if (track.kind != TrackKind::Video || track.hidden) continue;
        const Clip* clip = nullptr;
        const Transition* tr = nullptr;
        ops::TransitionSides sides;
        TimeUs start = 0;
        for (int i = 0; i < track.clips.size() && !tr; ++i) {
            const auto& c = track.clips[i];
            if (t >= c.start && t < c.end()) clip = &c;
            for (const auto& own : c.transitions)
                if (t >= c.start + own.offset && t < c.start + own.offset + own.duration) {
                    tr = &own;
                    start = c.start + own.offset;
                    sides = ops::transitionSides(track, i, own);
                }
        }
        const Block effect = effectAt(track, t);
        if (!tr) {
            if (clip) drawClip(p, *clip, t, effect, out);
            continue;
        }
        ensureLayers(out.width, out.height);
        if (!m_layerA || !m_layerB) continue;
        const bool same = sides.from == sides.to;
        ctx->ClearRenderTargetView(m_layerA.rtv.Get(), clear);
        ctx->ClearRenderTargetView(m_layerB.rtv.Get(), clear);
        if (sides.from) drawClip(p, *sides.from, t, effect, m_layerA);
        if (sides.to && !same) drawClip(p, *sides.to, t, effect, m_layerB);
        // Half a frame in, so neither the first nor the last transition frame duplicates its neighbour.
        blendTransition(tr->type, (double(t - start) + frameDuration(p.fps) / 2.0) / double(tr->duration), m_layerA.srv.Get(), (same ? m_layerA : m_layerB).srv.Get(), out);
    }
}

void Compositor::blendTransition(TransitionType type, double progress, ID3D11ShaderResourceView* from, ID3D11ShaderResourceView* to, const RenderTarget& out)
{
    Params params;
    params.mode[2] = int(type);
    params.misc[0] = float(std::clamp(progress, 0.0, 1.0));
    params.misc[1] = float(out.width) / float(out.height);
    const Vertex full[4] = {{-1, 1, 0, 0}, {1, 1, 1, 0}, {-1, -1, 0, 1}, {1, -1, 1, 1}};
    drawQuad(out.rtv.Get(), out.width, out.height, full, params, m_psTransition.Get(), from, to, true);
}

QImage Compositor::transitionFrame(TransitionType type, double progress, const QImage& from, const QImage& to)
{
    const auto upload = [&](const QImage& source) {
        const QImage img = source.convertToFormat(QImage::Format_RGB32);
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11ShaderResourceView> srv;
        const CD3D11_TEXTURE2D_DESC desc(DXGI_FORMAT_B8G8R8A8_UNORM, UINT(img.width()), UINT(img.height()), 1, 1, D3D11_BIND_SHADER_RESOURCE, D3D11_USAGE_IMMUTABLE);
        const D3D11_SUBRESOURCE_DATA data{img.constBits(), UINT(img.bytesPerLine()), 0};
        if (SUCCEEDED(m_d3d.device->CreateTexture2D(&desc, &data, &texture))) m_d3d.device->CreateShaderResourceView(texture.Get(), nullptr, &srv);
        return srv;
    };
    const auto a = upload(from), b = upload(to);
    const auto out = RenderTarget::create(m_d3d.device.Get(), from.width(), from.height());
    if (!a || !b || !out) return {};
    constexpr float black[] = {0, 0, 0, 1};
    m_d3d.context->ClearRenderTargetView(out.rtv.Get(), black);
    blendTransition(type, progress, a.Get(), b.Get(), out);
    return out.toImage(m_d3d.context.Get());
}

QImage Compositor::effectFrame(const Effect& effect, double seconds, const QImage& picture)
{
    const QImage img = picture.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    auto* layers = effectLayers(img.width(), img.height());
    if (!layers) return {};
    m_d3d.context->UpdateSubresource(layers->a.texture.Get(), 0, nullptr, img.constBits(), UINT(img.bytesPerLine()), 0);
    return applyEffect(effect, seconds, *layers).toImage(m_d3d.context.Get());
}

void Compositor::prefetch(const Project& p, TimeUs t)
{
    constexpr TimeUs kLookahead = 1500'000;
    for (const auto& track : p.tracks) {
        if (track.kind != TrackKind::Video || track.hidden) continue;
        for (const auto& c : track.clips)
        {
            const auto* cut = ops::cutTransition(c);
            const TimeUs early = cut ? cut->offset : 0; // shown this much before its start
            if (c.start + early > t && c.start + early < t + kLookahead) m_sources->prefetch(p, c, std::max<TimeUs>(0, c.sourceTime(c.start + early)));
        }
    }
}

void Compositor::blit(const RenderTarget& src, ID3D11RenderTargetView* dst, int dw, int dh, QRectF vp, QColor background)
{
    const float bg[] = {background.redF(), background.greenF(), background.blueF(), 1};
    m_d3d.context->ClearRenderTargetView(dst, bg);
    const auto x = [&](double v) { return float(v / dw * 2 - 1); };
    const auto y = [&](double v) { return float(1 - v / dh * 2); };
    const Vertex v[4] = {{x(vp.left()), y(vp.top()), 0, 0}, {x(vp.right()), y(vp.top()), 1, 0}, {x(vp.left()), y(vp.bottom()), 0, 1}, {x(vp.right()), y(vp.bottom()), 1, 1}};
    drawQuad(dst, dw, dh, v, Params{}, m_psBlit.Get(), src.srv.Get(), nullptr, false);
}

void Compositor::drawOutline(ID3D11RenderTargetView* dst, int dw, int dh, const QPolygonF& quad, QColor color, double thickness, bool handles)
{
    if (quad.size() < 4) return;
    Params params;
    params.color[0] = color.redF();
    params.color[1] = color.greenF();
    params.color[2] = color.blueF();
    params.color[3] = color.alphaF();
    const auto fill = [&](const QPointF (&pts)[4]) {
        Vertex v[4];
        for (int i = 0; i < 4; ++i) v[i] = {float(pts[i].x() / dw * 2 - 1), float(1 - pts[i].y() / dh * 2), 0, 0};
        drawQuad(dst, dw, dh, v, params, m_psSolid.Get(), nullptr, nullptr, true);
    };
    for (int i = 0; i < 4; ++i) {
        const QPointF a = quad[i], b = quad[(i + 1) % 4];
        const double len = std::hypot(b.x() - a.x(), b.y() - a.y());
        if (len < 1e-3) continue;
        const QPointF along = (b - a) / len * (thickness / 2), across(-along.y(), along.x());
        fill({a - along - across, b + along - across, a - along + across, b + along + across});
    }
    if (!handles) return;
    for (int i = 0; i < 4; ++i) {
        const QPointF c = quad[i];
        const double r = thickness * 2.5;
        fill({c + QPointF(-r, -r), c + QPointF(r, -r), c + QPointF(-r, r), c + QPointF(r, r)});
    }
}

void Compositor::convertToYuv(const RenderTarget& src, const RenderTarget& luma, const RenderTarget& chroma)
{
    const Vertex full[4] = {{-1, 1, 0, 0}, {1, 1, 1, 0}, {-1, -1, 0, 1}, {1, -1, 1, 1}};
    Params params;
    params.misc[2] = 1.0f / float(src.width);
    drawQuad(luma.rtv.Get(), luma.width, luma.height, full, params, m_psLuma.Get(), src.srv.Get(), nullptr, false);
    drawQuad(chroma.rtv.Get(), chroma.width, chroma.height, full, params, m_psChroma.Get(), src.srv.Get(), nullptr, false);
}

} // namespace fw
