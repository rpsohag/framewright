#include "ui/AudioPage.h"

#include "ui/Controller.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QApplication>
#include <QButtonGroup>
#include <QDrag>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <functional>

namespace fw {

/// One sound: play button, name, length, add button.
class AudioPage::Row : public QWidget {
public:
    Row(const SoundLibrary::Sound& s, std::function<void()> listen, std::function<void()> add) : m_sound(s), m_listen(std::move(listen))
    {
        setAttribute(Qt::WA_Hover);
        setFixedHeight(46);
        setToolTip("Click to listen, or drag to the timeline");
        auto* l = new QHBoxLayout(this);
        l->setContentsMargins(6, 0, 6, 0);
        l->setSpacing(8);
        m_play = iconButton("play", {});
        QObject::connect(m_play, &QToolButton::clicked, this, [this] { m_listen(); });
        l->addWidget(m_play);
        auto* words = new QVBoxLayout;
        words->setSpacing(0);
        words->addStretch();
        auto* name = new QLabel(s.name);
        m_detail = new QLabel;
        m_detail->setObjectName("dim");
        for (auto* label : {name, m_detail}) {
            label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            label->setAttribute(Qt::WA_TransparentForMouseEvents);
            words->addWidget(label);
        }
        words->addStretch();
        l->addLayout(words, 1);
        auto* plus = iconButton("add", QStringLiteral("Add %1 at the playhead").arg(s.name));
        QObject::connect(plus, &QToolButton::clicked, this, [add = std::move(add)] { add(); });
        l->addWidget(plus);
        setState(false, false, 0);
    }
    void setState(bool active, bool waiting, double seconds)
    {
        const double total = double(m_sound.duration) / kSecond;
        m_progress = active && !waiting ? std::clamp(seconds / total, 0.0, 1.0) : -1;
        const QString length = total < 10 ? QStringLiteral("%1 s").arg(total, 0, 'f', 1) : formatDuration(m_sound.duration);
        m_detail->setText(waiting ? QStringLiteral("Preparing…") : m_sound.mood.isEmpty() ? length : length + QStringLiteral("  ·  ") + m_sound.mood);
        if (active != m_active || m_play->toolTip().isEmpty()) {
            m_active = active;
            const QString tip = QStringLiteral("%1 %2").arg(active ? "Stop" : "Listen to", m_sound.name);
            m_play->setIcon(theme::icon(active ? "pause" : "play", active ? theme::kAccent : theme::kText));
            m_play->setToolTip(tip);
            m_play->setAccessibleName(tip);
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        if (underMouse() || m_active) {
            p.setBrush(underMouse() ? theme::kHover : theme::kRaised);
            p.drawRoundedRect(rect(), 6, 6);
        }
        if (m_progress < 0) return;
        const QRectF bar(42, height() - 4, width() - 84, 2);
        p.setBrush(QColor(0x45, 0x49, 0x54));
        p.drawRoundedRect(bar, 1, 1);
        p.setBrush(theme::kAccent);
        p.drawRoundedRect(QRectF(bar.topLeft(), QSizeF(bar.width() * m_progress, bar.height())), 1, 1);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        m_pressed = e->button() == Qt::LeftButton;
        m_press = e->pos();
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && std::exchange(m_pressed, false) && rect().contains(e->pos())) m_listen();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!m_pressed || (e->pos() - m_press).manhattanLength() < QApplication::startDragDistance()) return;
        m_pressed = false;
        QDrag drag(this);
        auto* m = new QMimeData;
        m->setData(mime::kSound, m_sound.id.toUtf8());
        drag.setMimeData(m);
        drag.setPixmap(grab());
        drag.setHotSpot({12, 12});
        drag.exec(Qt::CopyAction);
    }

private:
    SoundLibrary::Sound m_sound;
    std::function<void()> m_listen;
    QToolButton* m_play;
    QLabel* m_detail;
    QPoint m_press;
    bool m_pressed = false;
    bool m_active = false;
    double m_progress = -1; ///< 0 to 1 while playing
};

AudioPage::AudioPage(Controller* c, QAction* importAction, QWidget* parent) : QWidget(parent), m_c(c)
{
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(10, 12, 6, 8);
    l->setSpacing(8);
    auto* tabs = new QHBoxLayout;
    tabs->setSpacing(4);
    tabs->setContentsMargins(0, 0, 4, 0);
    auto* group = new QButtonGroup(this);
    auto* pages = new QStackedWidget;
    for (const bool music : {true, false}) {
        auto* b = new QToolButton;
        b->setObjectName("segment");
        b->setText(music ? "Music" : "Sound effects");
        b->setCheckable(true);
        b->setChecked(music);
        b->setFocusPolicy(Qt::TabFocus);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        group->addButton(b, pages->count());
        tabs->addWidget(b);
        pages->addWidget(createList(music));
    }
    connect(group, &QButtonGroup::idClicked, pages, &QStackedWidget::setCurrentIndex);
    l->addLayout(tabs);
    auto* hint = new QLabel("Click to listen. Press + to add at the playhead, or drag onto the timeline.");
    hint->setObjectName("dim");
    hint->setWordWrap(true);
    l->addWidget(hint);
    l->addWidget(pages, 1);
    auto* voice = new QPushButton(theme::icon("mic"), "Record voice-over");
    voice->setObjectName("recordVoice");
    voice->setToolTip(c->actions.recordVoice->toolTip());
    connect(voice, &QPushButton::clicked, c->actions.recordVoice, &QAction::trigger);
    l->addWidget(voice);
    auto* own = new QPushButton(theme::icon("import"), "Import your own audio");
    own->setToolTip(importAction->toolTip());
    connect(own, &QPushButton::clicked, importAction, &QAction::trigger);
    l->addWidget(own);

    connect(&c->sounds, &SoundLibrary::ready, this, [this](const QString& id, const QString& path) {
        if (id != m_current || !m_waiting) return;
        m_waiting = false;
        m_c->soundPlayer.play(path);
        refresh();
    });
    connect(&c->sounds, &SoundLibrary::failed, this, [this](const QString& id) { if (id == m_current) stop(); }); // the controller reports it
    connect(&c->soundPlayer, &SoundPlayer::finished, this, &AudioPage::stop);
    connect(&c->soundPlayer, &SoundPlayer::failed, this, [this](const QString& message) {
        stop();
        emit m_c->notify(Controller::Level::Warning, message.toHtmlEscaped());
    });
    connect(&c->engine, &PlaybackEngine::playingChanged, this, [this](bool playing) { if (playing) stop(); }); // never both at once
    m_tick.setInterval(40);
    connect(&m_tick, &QTimer::timeout, this, &AudioPage::refresh);
}

QWidget* AudioPage::createList(bool music)
{
    auto* content = new QWidget;
    auto* l = new QVBoxLayout(content);
    l->setContentsMargins(0, 0, 4, 0);
    l->setSpacing(2);
    QString group;
    for (const auto& s : SoundLibrary::sounds()) {
        if (s.music != music) continue;
        if (s.group != group) {
            auto* title = new QLabel(s.group);
            title->setObjectName("sectionTitle");
            title->setContentsMargins(6, group.isEmpty() ? 0 : 10, 0, 2);
            l->addWidget(title);
            group = s.group;
        }
        auto* row = new Row(s, [this, id = s.id] { listen(id); }, [this, id = s.id] { m_c->addSound(id); });
        row->setObjectName("sound-" + s.id);
        m_rows.insert(s.id, row);
        l->addWidget(row);
    }
    l->addStretch();
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(content);
    return scroll;
}

void AudioPage::listen(const QString& id)
{
    const bool same = id == m_current;
    stop();
    if (same) return;
    m_c->engine.pause();
    m_current = id;
    m_waiting = true;
    m_tick.start();
    refresh();
    m_c->sounds.prepare(id);
}

void AudioPage::stop()
{
    if (m_current.isEmpty()) return;
    m_c->soundPlayer.stop();
    m_tick.stop();
    m_rows[m_current]->setState(false, false, 0);
    m_current.clear();
    m_waiting = false;
}

void AudioPage::refresh()
{
    if (m_current.isEmpty()) return;
    m_c->soundPlayer.setVolume(m_c->engine.outputGain()); // follows the volume of the preview
    m_rows[m_current]->setState(true, m_waiting, m_c->soundPlayer.position());
}

void AudioPage::hideEvent(QHideEvent* e)
{
    stop();
    QWidget::hideEvent(e);
}

} // namespace fw
