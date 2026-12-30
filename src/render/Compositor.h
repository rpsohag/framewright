#pragma once

#include "core/Model.h"
#include "render/D3D.h"
#include "render/SourceCache.h"

#include <QTransform>
#include <cstdint>
#include <map>
#include <memory>
#include <stop_token>
#include <vector>

namespace fw {

/// Draws a project at a point in time. Preview and export both use this class, which is what keeps them identical.
/// Owned and used by a single thread.
class Compositor {
public:
    [[nodiscard]] static std::unique_ptr<Compositor> create(D3DDevice device, QString* error);

    /// For the preview: shows the small copies of videos that have one.
    void setUseProxies(bool on) { m_sources->setUseProxies(on); }
    /// Renders to `out`, whose size may differ from the project's; everything scales with it.
    void render(const Project& p, TimeUs t, const RenderTarget& out);
    /// Opens the media needed shortly after `t` in the background, so cuts do not stall playback.
    void prefetch(const Project& p, TimeUs t);

    /// Copies `src` into `viewport` of a target, scaling it, with everything around it filled with `background`.
    void blit(const RenderTarget& src, ID3D11RenderTargetView* dst, int dstWidth, int dstHeight, QRectF viewport, QColor background);
    /// Outline of a quad given in destination pixels.
    void drawOutline(ID3D11RenderTargetView* dst, int dstWidth, int dstHeight, const QPolygonF& quad, QColor color, double thickness, bool handles);
    /// One frame of a transition between two opaque pictures of the same size, for previews in the interface.
    [[nodiscard]] QImage transitionFrame(TransitionType type, double progress, const QImage& from, const QImage& to);
    /// A picture with one effect on it, `seconds` after it started.
    [[nodiscard]] QImage effectFrame(const Effect& effect, double seconds, const QImage& picture);
    /// Compiles all effects, for any compositor, on several threads. Without this each is compiled when it is first shown.
    static void prepareEffects(std::stop_token stop = {});
    /// Splits a BGRA target into NV12-style luma and half-size chroma planes for the encoder.
    void convertToYuv(const RenderTarget& src, const RenderTarget& luma, const RenderTarget& chroma);

    [[nodiscard]] const D3DDevice& device() const { return m_d3d; }
    /// Problems opening or decoding media since the last call, already worded for users.
    [[nodiscard]] QStringList takeErrors() { return std::exchange(m_errors, {}) + m_sources->takeErrors(); }

private:
    struct Params;
    struct Vertex { float x, y, u, v; };

    explicit Compositor(D3DDevice device) : m_d3d(std::move(device)) {}
    bool init(QString* error);
    void drawClip(const Project& p, const Clip& clip, TimeUs t, const Block& effect, const RenderTarget& out);
    void drawQuad(ID3D11RenderTargetView* rtv, int w, int h, const Vertex (&v)[4], const Params& params, ID3D11PixelShader* ps,
                  ID3D11ShaderResourceView* t0, ID3D11ShaderResourceView* t1, bool blend, ID3D11ShaderResourceView* table = nullptr);
    void blendTransition(TransitionType type, double progress, ID3D11ShaderResourceView* from, ID3D11ShaderResourceView* to, const RenderTarget& out);
    void ensureLayers(int w, int h);
    /// A picture without and with an effect.
    struct EffectLayers {
        RenderTarget a, b;
        std::uint64_t lastUsed = 0;
    };
    [[nodiscard]] EffectLayers* effectLayers(int w, int h);
    [[nodiscard]] ID3D11PixelShader* effectShader(EffectType type);
    /// Applies it to `layers.a`; returns the layer with the result.
    [[nodiscard]] const RenderTarget& applyEffect(const Effect& effect, double seconds, EffectLayers& layers);

    D3DDevice m_d3d;
    std::unique_ptr<SourceCache> m_sources;
    ComPtr<ID3D11VertexShader> m_vs;
    ComPtr<ID3D11InputLayout> m_layout;
    ComPtr<ID3D11PixelShader> m_psLayer, m_psTransition, m_psBlit, m_psSolid, m_psLuma, m_psChroma;
    ComPtr<ID3D11Buffer> m_vertices, m_params;
    ComPtr<ID3D11SamplerState> m_sampler;
    ComPtr<ID3D11BlendState> m_blend;
    ComPtr<ID3D11RasterizerState> m_raster;
    RenderTarget m_layerA, m_layerB;
    std::vector<EffectLayers> m_effectLayers; ///< by size
    std::uint64_t m_effectUse = 0;
    struct FilterTable {
        ComPtr<ID3D11ShaderResourceView> srv; ///< null: did not work
        int size = 0;
    };
    [[nodiscard]] const FilterTable& filterTable(const QString& filter);
    std::map<QString, FilterTable> m_filters;
    QStringList m_errors;
    std::map<EffectType, ComPtr<ID3D11PixelShader>> m_effects; ///< null: did not work
};

} // namespace fw
