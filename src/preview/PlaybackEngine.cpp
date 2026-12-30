#include "preview/PlaybackEngine.h"

#include "core/Keyframes.h"
#include "core/Log.h"
#include "preview/AudioOutput.h"
#include "render/AudioMixer.h"
#include "render/ClipLayout.h"
#include "render/Compositor.h"

#include <algorithm>
#include <vector>

#include <windows.h>

namespace fw {
namespace {

std::int64_t ticks()
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

TimeUs ticksToUs(std::int64_t d)
{
    static const double frequency = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return double(f.QuadPart);
    }();
    return TimeUs(double(d) * 1e6 / frequency);
}

const QColor kSurround(0x12, 0x13, 0x16);
const QColor kHighlightColor(0xff, 0x7a, 0x47);

} // namespace

PlaybackEngine::PlaybackEngine(QObject* parent) : QObject(parent), m_project(std::make_shared<Project>())
{
    m_timer.setTimerType(Qt::PreciseTimer);
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, &PlaybackEngine::poll);
}

PlaybackEngine::~PlaybackEngine() { shutdown(); }

void PlaybackEngine::attach(HWND__* window, QSize size)
{
    shutdown();
    m_quit = false;
    m_window = window;
    m_size = size;
    m_contentDirty = m_presentDirty = true;
    m_render = std::thread([this] { renderThread(); });
    m_audio = std::thread([this] { audioThread(); });
}

void PlaybackEngine::shutdown()
{
    {
        const std::lock_guard lock(m_mutex);
        m_quit = true;
        m_playing = false;
    }
    m_wake.notify_all();
    if (m_render.joinable()) m_render.join();
    if (m_audio.joinable()) m_audio.join();
    m_timer.stop();
}

void PlaybackEngine::resize(QSize size)
{
    {
        const std::lock_guard lock(m_mutex);
        if (m_size == size) return;
        m_size = size;
        m_presentDirty = true;
    }
    m_wake.notify_all();
}

void PlaybackEngine::attachSecond(HWND__* window, QSize size)
{
    detachSecond();
    {
        const std::lock_guard lock(m_mutex);
        m_second = window;
        m_secondSize = size;
        m_presentDirty = true;
    }
    m_wake.notify_all();
}

void PlaybackEngine::resizeSecond(QSize size)
{
    {
        const std::lock_guard lock(m_mutex);
        if (m_secondSize == size) return;
        m_secondSize = size;
        m_presentDirty = true;
    }
    m_wake.notify_all();
}

void PlaybackEngine::detachSecond()
{
    std::unique_lock lock(m_mutex);
    m_second = nullptr;
    m_presentDirty = true;
    m_wake.notify_all();
    m_wake.wait(lock, [&] { return !m_secondInUse; });
}

void PlaybackEngine::setProject(std::shared_ptr<const Project> project)
{
    {
        const std::lock_guard lock(m_mutex);
        m_project = std::move(project);
        m_contentDirty = true;
    }
    m_wake.notify_all();
}

void PlaybackEngine::setHighlight(const QString& clipId)
{
    {
        const std::lock_guard lock(m_mutex);
        if (m_highlight == clipId) return;
        m_highlight = clipId;
        m_presentDirty = true;
    }
    m_wake.notify_all();
}

void PlaybackEngine::sampleColor(const QString& clipId, std::optional<QPointF> at)
{
    {
        const std::lock_guard lock(m_mutex);
        m_sample = Sample{clipId, at};
    }
    m_wake.notify_all();
}

QColor PlaybackEngine::screenColor(const QImage& picture)
{
    // The subject may touch the bottom, so only the top and the sides count.
    struct Sum { double r = 0, g = 0, b = 0; int n = 0; } hues[12];
    int seen = 0;
    const int w = picture.width(), h = picture.height(), inset = std::max(1, std::min(w, h) / 40);
    const auto look = [&](int x, int y) {
        ++seen;
        const QColor c = picture.pixelColor(std::clamp(x, 0, w - 1), std::clamp(y, 0, h - 1));
        if (c.hsvSaturationF() < 0.3f || c.valueF() < 0.15f) return;
        auto& s = hues[(c.hsvHue() + 15) / 30 % 12];
        s.r += c.redF(), s.g += c.greenF(), s.b += c.blueF(), ++s.n;
    };
    for (int x = 0; x < w; x += 2) look(x, inset);
    for (int y = 0; y < h * 3 / 4; y += 2) look(inset, y), look(w - 1 - inset, y);
    const auto& best = *std::max_element(std::begin(hues), std::end(hues), [](const Sum& a, const Sum& b) { return a.n < b.n; });
    if (best.n * 3 < seen) return {};
    return QColor::fromRgb(int(std::lround(best.r / best.n * 255)), int(std::lround(best.g / best.n * 255)), int(std::lround(best.b / best.n * 255)));
}

/// The clip alone, as it is in the file; with its place on the canvas if a point there was given.
static QColor sampledColor(Compositor& compositor, const Project& project, const QString& clipId, TimeUs t, std::optional<QPointF> at)
{
    const auto* original = project.clip(clipId);
    if (!original) return {};
    Clip c = posedAt(*original, std::clamp(t, original->start, original->end() - 1));
    c.transitions.clear();
    c.effects.clear();
    c.key.on = false;
    c.filter.clear();
    c.opacity = 1;
    c.brightness = c.contrast = c.saturation = 0;
    if (!at) {
        c.cropLeft = c.cropTop = c.cropRight = c.cropBottom = c.posX = c.posY = c.rotation = 0;
        c.scale = 1;
    }
    Project alone = project;
    alone.tracks = {Track{.id = "sample", .kind = TrackKind::Video, .clips = {c}}};
    const QSize size = QSize(project.width, project.height).scaled(960, 960, Qt::KeepAspectRatio).expandedTo({8, 8});
    const auto target = RenderTarget::create(compositor.device().device.Get(), size.width(), size.height());
    if (!target) return {};
    compositor.render(alone, std::clamp(t, c.start, c.end() - 1), target);
    const QImage img = target.toImage(compositor.device().context.Get());
    if (!at) return PlaybackEngine::screenColor(img.copy(contentRect(alone, c, size).translated(size.width() / 2.0, size.height() / 2.0).toRect().intersected(img.rect())));
    // A few pixels together, because of noise.
    int r = 0, g = 0, b = 0, n = 0;
    const QPoint middle(int(at->x() * size.width()), int(at->y() * size.height()));
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            if (const QPoint p = middle + QPoint(x, y); img.rect().contains(p)) {
                const QRgb v = img.pixel(p);
                r += qRed(v), g += qGreen(v), b += qBlue(v), ++n;
            }
    return n ? QColor::fromRgb(r / n, g / n, b / n) : QColor();
}

TimeUs PlaybackEngine::clockNow() const { return m_clockBase + (m_clockTicks ? ticksToUs(ticks() - m_clockTicks) : 0); }

TimeUs PlaybackEngine::position() const
{
    const std::lock_guard lock(m_mutex);
    return m_playing ? std::clamp<TimeUs>(clockNow(), 0, m_project->duration()) : m_seekPos;
}

void PlaybackEngine::play()
{
    {
        const std::lock_guard lock(m_mutex);
        if (m_playing || m_quit || m_project->isEmpty()) return;
        if (m_seekPos >= m_project->duration() - frameDuration(m_project->fps)) m_seekPos = 0;
        m_clockBase = m_seekPos;
        m_clockTicks = 0; // the audio thread starts the clock once sound is flowing
        ++m_playGeneration;
        m_playing = true;
    }
    m_wake.notify_all();
    m_timer.start();
    emit playingChanged(true);
}

void PlaybackEngine::pause()
{
    TimeUs pos = 0;
    {
        const std::lock_guard lock(m_mutex);
        if (!m_playing) return;
        const TimeUs end = m_project->duration();
        pos = std::min(clockNow(), end);
        if (pos < end) pos = frameToTime(frameAt(pos, m_project->fps), m_project->fps);
        m_seekPos = pos;
        m_playing = false;
        m_contentDirty = true;
    }
    m_wake.notify_all();
    m_timer.stop();
    m_lastEmitted = pos;
    emit positionChanged(pos);
    emit playingChanged(false);
}

void PlaybackEngine::seek(TimeUs t)
{
    {
        const std::lock_guard lock(m_mutex);
        t = std::max<TimeUs>(0, roundToFrame(t, m_project->fps));
        m_seekPos = t;
        m_contentDirty = true;
        if (m_playing) {
            m_clockBase = std::min(t, m_project->duration());
            m_clockTicks = 0;
            ++m_playGeneration;
        }
    }
    m_wake.notify_all();
    if (t != m_lastEmitted) {
        m_lastEmitted = t;
        emit positionChanged(t);
    }
}

void PlaybackEngine::poll()
{
    if (!m_playing) return;
    const TimeUs t = position();
    TimeUs end = 0;
    {
        const std::lock_guard lock(m_mutex);
        end = m_project->duration();
    }
    if (t >= end) {
        pause();
        return;
    }
    if (t != m_lastEmitted) {
        m_lastEmitted = t;
        emit positionChanged(t);
    }
}

QRectF PlaybackEngine::pictureRect(QSizeF view, const Project& p, bool withMargin)
{
    const double margin = withMargin ? std::min({view.width(), view.height(), 24.0 * 40}) / 40.0 : 0;
    const QSizeF box(std::max(1.0, view.width() - 2 * margin), std::max(1.0, view.height() - 2 * margin));
    const QSizeF s = QSizeF(p.width, p.height).scaled(box, Qt::KeepAspectRatio);
    return {QPointF((view.width() - s.width()) / 2, (view.height() - s.height()) / 2), s};
}

void PlaybackEngine::renderThread()
{
    SetThreadDescription(GetCurrentThread(), L"fw-render");
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    for (int attempt = 0; renderSession(); ++attempt) {
        if (attempt >= 5) {
            emit fatalError(QStringLiteral("The graphics device keeps resetting, so the preview was stopped. Restart Framewright; if it happens again, update the graphics driver."));
            break;
        }
        qCWarning(lcRender) << "Graphics device lost; rebuilding the preview";
        Sleep(300);
    }
    CoUninitialize();
}

bool PlaybackEngine::renderSession()
{
    QString error;
    auto compositor = Compositor::create(D3DDevice::create(&error), &error);
    if (!compositor || !compositor->device()) {
        emit fatalError(error);
        return false;
    }
    compositor->setUseProxies(true);
    const auto d3d = compositor->device();
    if (d3d.software) emit warning(QStringLiteral("No compatible GPU was found. The preview runs on the CPU and may be slow."));

    ComPtr<IDXGIDevice1> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    HRESULT hr = d3d.device.As(&dxgi);
    if (SUCCEEDED(hr)) hr = dxgi->GetAdapter(&adapter);
    if (SUCCEEDED(hr)) hr = adapter->GetParent(IID_PPV_ARGS(&factory));

    struct Screen {
        HWND window = nullptr;
        QSize size;
        ComPtr<IDXGISwapChain1> swap;
        ComPtr<ID3D11RenderTargetView> backBuffer;
    };
    const auto open = [&](Screen& s, HWND window, QSize size) {
        s = {window, size, nullptr, nullptr};
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = UINT(size.width());
        sd.Height = UINT(size.height());
        sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        sd.Scaling = DXGI_SCALING_NONE;
        const HRESULT result = factory->CreateSwapChainForHwnd(d3d.device.Get(), window, &sd, nullptr, nullptr, &s.swap);
        if (SUCCEEDED(result)) factory->MakeWindowAssociation(window, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);
        return result;
    };
    /// Makes the back buffer match the window; false if the device is gone.
    const auto fit = [&](Screen& s, QSize size) {
        if (size == s.size && s.backBuffer) return true;
        s.backBuffer.Reset();
        d3d.context->ClearState();
        if (size != s.size && FAILED(s.swap->ResizeBuffers(0, UINT(size.width()), UINT(size.height()), DXGI_FORMAT_UNKNOWN, 0))) return false;
        s.size = size;
        ComPtr<ID3D11Texture2D> tex;
        return SUCCEEDED(s.swap->GetBuffer(0, IID_PPV_ARGS(&tex))) && SUCCEEDED(d3d.device->CreateRenderTargetView(tex.Get(), nullptr, &s.backBuffer));
    };
    Screen main, second;
    const auto releaseSecond = [&] {
        second = {};
        d3d.context->ClearState();
        d3d.context->Flush(); // the swap chain is only really gone after this
        {
            const std::lock_guard lock(m_mutex);
            m_secondInUse = nullptr;
        }
        m_wake.notify_all();
    };
    // However this function ends, detachSecond() must not be left waiting.
    const auto atEnd = [](const auto* f) { (*f)(); };
    const std::unique_ptr<const decltype(releaseSecond), decltype(atEnd)> guard(&releaseSecond, atEnd);

    if (SUCCEEDED(hr)) {
        HWND window = nullptr;
        QSize size;
        {
            const std::lock_guard lock(m_mutex);
            window = m_window;
            size = m_size.expandedTo({8, 8});
        }
        hr = open(main, window, size);
    }
    if (FAILED(hr)) {
        qCCritical(lcRender) << "Swap chain creation failed" << hresultString(hr);
        emit fatalError(QStringLiteral("The preview window could not be connected to the graphics device (%1).").arg(hresultString(hr)));
        return false;
    }
    dxgi->SetMaximumFrameLatency(1);

    RenderTarget canvas;
    std::int64_t shownFrame = -1;
    for (;;) {
        std::shared_ptr<const Project> project;
        QString highlight;
        std::optional<Sample> sample;
        QSize size, secondSize;
        HWND secondWindow = nullptr;
        TimeUs t = 0;
        bool playing = false, content = false, present = false;
        {
            std::unique_lock lock(m_mutex);
            m_wake.wait(lock, [&] { return m_quit || m_playing || m_contentDirty || m_presentDirty || m_sample; });
            if (m_quit) return false;
            sample = std::exchange(m_sample, std::nullopt);
            project = m_project;
            highlight = m_highlight;
            size = m_size.expandedTo({8, 8});
            secondWindow = m_second;
            secondSize = m_secondSize.expandedTo({8, 8});
            if (secondWindow) m_secondInUse = secondWindow;
            playing = m_playing;
            t = playing ? clockNow() : m_seekPos;
            content = std::exchange(m_contentDirty, false);
            present = std::exchange(m_presentDirty, false);
        }
        if (second.window && second.window != secondWindow) releaseSecond();
        if (secondWindow && second.window != secondWindow) {
            if (const HRESULT result = open(second, secondWindow, secondSize); FAILED(result)) {
                qCWarning(lcRender) << "Second swap chain failed" << hresultString(result);
                second.swap.Reset(); // not tried again for this window
                emit warning(QStringLiteral("The player window could not be connected to the graphics device (%1).").arg(hresultString(result)));
            }
        }
        // Past the end, hold the last frame rather than flash black.
        const TimeUs end = project->duration();
        t = std::clamp<TimeUs>(t, 0, std::max<TimeUs>(0, end - frameDuration(project->fps)));
        const auto frame = frameAt(t, project->fps);
        if (sample) emit colorSampled(sample->clipId, sampledColor(*compositor, *project, sample->clipId, t, sample->at), sample->at.has_value());
        if (!content && !present && frame == shownFrame) {
            if (playing) Sleep(1);
            continue;
        }
        if (content || frame != shownFrame) {
            // Composite at project size, but no more than 1080p: previewing 4K projects at full size wastes the GPU.
            const double scale = std::min(1.0, 1080.0 / std::min(project->width, project->height));
            const int w = std::max(2, int(std::lround(project->width * scale))), h = std::max(2, int(std::lround(project->height * scale)));
            if (!canvas || canvas.width != w || canvas.height != h) canvas = RenderTarget::create(d3d.device.Get(), w, h, DXGI_FORMAT_B8G8R8A8_UNORM, true);
            if (!canvas) return true;
            compositor->render(*project, frameToTime(frame, project->fps), canvas);
            d3d.context->GenerateMips(canvas.srv.Get());
            if (playing) compositor->prefetch(*project, t);
            shownFrame = frame;
            for (const auto& e : compositor->takeErrors()) emit warning(e);
        }

        if (!fit(main, size)) return true;
        const QRectF picture = pictureRect(size, *project);
        compositor->blit(canvas, main.backBuffer.Get(), size.width(), size.height(), picture, kSurround);
        if (const auto* c = playing || highlight.isEmpty() ? nullptr : project->clip(highlight); c && t >= c->start && t < c->end()) {
            const QPolygonF quad = clipQuad(*project, posedAt(*c, frameToTime(frame, project->fps)), picture.size());
            compositor->drawOutline(main.backBuffer.Get(), size.width(), size.height(), quad.translated(picture.topLeft()), kHighlightColor,
                                    std::max(1.5, size.height() / 400.0), true);
        }
        if (second.swap) {
            if (!fit(second, secondSize)) return true;
            compositor->blit(canvas, second.backBuffer.Get(), secondSize.width(), secondSize.height(), pictureRect(secondSize, *project, false), Qt::black);
        }
        // Only one of them waits for the screen, or the frame rate would be cut in half.
        hr = main.swap->Present(second.swap ? 0 : 1, 0);
        if (SUCCEEDED(hr) && second.swap) hr = second.swap->Present(1, 0);
        if (FAILED(hr)) {
            qCWarning(lcRender) << "Present failed" << hresultString(hr) << "reason" << hresultString(d3d.device->GetDeviceRemovedReason());
            return true;
        }
    }
}

void PlaybackEngine::audioThread()
{
    SetThreadDescription(GetCurrentThread(), L"fw-audio");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    {
        std::unique_ptr<AudioOutput> output;
        AudioMixer mixer;
        std::vector<float> block;
        quint64 generation = 0;
        bool warned = false;
        for (;;) {
            TimeUs start = 0;
            {
                std::unique_lock lock(m_mutex);
                m_wake.wait(lock, [&] { return m_quit || (m_playing && m_playGeneration != generation); });
                if (m_quit) break;
                generation = m_playGeneration;
                start = m_clockBase;
            }
            if (!output) {
                QString error;
                output = AudioOutput::open(&error);
                if (!output && !std::exchange(warned, true)) emit warning(error);
            }
            const auto current = [&] { return !m_quit && m_playing && m_playGeneration == generation; }; // m_mutex held
            std::int64_t sample = timeToSample(start);
            const auto feed = [&] {
                std::shared_ptr<const Project> project;
                {
                    const std::lock_guard lock(m_mutex);
                    project = m_project;
                }
                const int room = output->writable();
                if (room < 0) return false;
                if (room == 0) return true;
                block.resize(std::size_t(room) * kAudioChannels);
                mixer.mix(*project, sample, room, block.data());
                const float gain = m_muted ? 0.0f : m_volume.load();
                for (float& s : block) s *= gain;
                sample += room;
                const bool ok = output->write(block.data(), room);
                mixer.prefetch(*project, sample);
                return ok;
            };
            bool alive = output && feed() && output->start();
            {
                const std::lock_guard lock(m_mutex);
                if (current()) m_clockTicks = ticks();
            }
            for (;;) {
                if (alive) {
                    output->wait(50);
                    alive = feed();
                    const double played = alive ? output->playedSeconds() : 0;
                    const std::lock_guard lock(m_mutex);
                    if (!current()) break;
                    if (alive && played > 0) {
                        m_clockBase = start + TimeUs(played * 1e6);
                        m_clockTicks = ticks();
                    }
                } else {
                    // No device: the clock free-runs. If the device just vanished, a new one is tried on the next play or seek.
                    if (output) {
                        qCWarning(lcPlayback) << "Audio device lost during playback";
                        output.reset();
                    }
                    std::unique_lock lock(m_mutex);
                    m_wake.wait_for(lock, std::chrono::milliseconds(100));
                    if (!current()) break;
                }
            }
            if (output) output->stop();
        }
    }
    CoUninitialize();
}

} // namespace fw
