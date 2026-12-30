#include "ui/TemplateDialog.h"

#include "media/MediaProbe.h"
#include "ui/Controller.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

namespace fw {
namespace {

constexpr QSize kThumb(116, 72);

/// Plays the frames over and over.
class Player : public QWidget {
public:
    explicit Player(QList<QImage> frames) : m_frames(std::move(frames))
    {
        setFixedSize(240, 240);
        setAccessibleName("Example");
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [this] {
            m_frame = (m_frame + 1) % (int(m_frames.size()) + 8); // rests at the end
            update();
        });
        if (!m_frames.isEmpty()) timer->start(110);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        QPainterPath path;
        path.addRoundedRect(QRectF(rect()), 8, 8);
        p.fillPath(path, theme::kSurround);
        p.setClipPath(path);
        if (m_frames.isEmpty()) {
            theme::icon("template", theme::kTextFaint).paint(&p, rect().adjusted(100, 100, -100, -100));
            return;
        }
        const QImage& img = m_frames[std::min<qsizetype>(m_frame, m_frames.size() - 1)];
        const QSizeF s = QSizeF(img.size()).scaled(size(), Qt::KeepAspectRatio);
        p.drawImage(QRectF(QRectF(rect()).center() - QPointF(s.width() / 2, s.height() / 2), s), img);
    }

private:
    QList<QImage> m_frames;
    int m_frame = 0;
};

/// `number` is its place among the chosen ones, or 0.
QIcon thumbnail(const QImage& picture, const MediaAsset& a, int number, double ratio)
{
    QPixmap pix(kThumb * ratio);
    pix.setDevicePixelRatio(ratio);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    const QRectF box = QRectF(QPointF(), QSizeF(kThumb)).adjusted(1, 1, -1, -1);
    QPainterPath path;
    path.addRoundedRect(box, 6, 6);
    p.fillPath(path, theme::kRaised);
    p.setClipPath(path);
    if (picture.isNull()) {
        theme::icon(a.kind == MediaKind::Image ? "image" : "film", theme::kTextFaint).paint(&p, QRectF(box.center() - QPointF(12, 12), QSizeF(24, 24)).toRect());
    } else {
        const QSizeF s = QSizeF(picture.size()).scaled(box.size(), Qt::KeepAspectRatio);
        if (!number) p.setOpacity(0.55);
        p.drawImage(QRectF(box.center() - QPointF(s.width() / 2, s.height() / 2), s), picture);
        p.setOpacity(1);
    }
    QFont f = p.font();
    f.setPixelSize(11);
    f.setBold(true);
    p.setFont(f);
    if (a.kind == MediaKind::Video) {
        const QString text = formatDuration(a.duration);
        const double w = p.fontMetrics().horizontalAdvance(text) + 10;
        const QRectF r(box.right() - w - 4, box.bottom() - 20, w, 16);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 170));
        p.drawRoundedRect(r, 4, 4);
        p.setPen(Qt::white);
        p.drawText(r, Qt::AlignCenter, text);
    }
    if (number) {
        const QString text = QString::number(number);
        const QRectF r(box.left() + 5, box.top() + 5, std::max(18, p.fontMetrics().horizontalAdvance(text) + 10), 18);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::kAccent);
        p.drawRoundedRect(r, 9, 9);
        p.setPen(theme::kAccentText);
        p.drawText(r, Qt::AlignCenter, text);
        p.setClipping(false);
        p.setPen(QPen(theme::kAccent, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(box, 6, 6);
    }
    p.end();
    return QIcon(pix);
}

bool samePath(const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) == 0; }

/// The asset with this file, if it can be used.
QString assetAt(const Project& p, const QString& path)
{
    for (const auto& a : p.assets)
        if (!a.missing && samePath(a.path, path)) return a.id;
    return {};
}

} // namespace

TemplateDialog::TemplateDialog(Controller* c, const VideoTemplate& t, const QList<QImage>& frames, QWidget* parent) : QDialog(parent), m_c(c), m_template(t)
{
    setObjectName("templateDialog");
    setWindowTitle(QStringLiteral("Template: %1").arg(t.name));
    theme::styleWindow(this);
    const Project& p = c->session.project();
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(16, 14, 16, 14);
    l->setSpacing(12);
    auto* columns = new QHBoxLayout;
    columns->setSpacing(16);
    l->addLayout(columns, 1);

    auto* left = new QVBoxLayout;
    left->setSpacing(10);
    left->addWidget(new Player(frames));
    m_summary = new QLabel;
    m_summary->setObjectName("templateSummary");
    m_summary->setWordWrap(true);
    m_summary->setFixedWidth(240);
    left->addWidget(m_summary);
    left->addStretch();
    columns->addLayout(left);

    m_form = new QWidget;
    auto* right = new QVBoxLayout(m_form);
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(8);
    columns->addWidget(m_form, 1);
    auto* row = new QHBoxLayout;
    auto* title = new QLabel("Your pictures and videos");
    title->setObjectName("sectionTitle");
    row->addWidget(title);
    row->addStretch();
    const auto link = [&](const char* text, const char* name) {
        auto* b = new QPushButton(text);
        b->setObjectName(name);
        b->setAutoDefault(false);
        row->addWidget(b);
        return b;
    };
    m_all = link("Choose all", "templateAll");
    m_none = link("Clear", "templateNone");
    m_add = link("Add files", "templateAdd");
    m_add->setIcon(theme::icon("import"));
    right->addLayout(row);
    m_list = new QListWidget;
    m_list->setObjectName("templateMedia");
    m_list->setAccessibleName("Your pictures and videos");
    m_list->setViewMode(QListView::IconMode);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setMovement(QListView::Static);
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    m_list->setIconSize(kThumb);
    m_list->setGridSize({kThumb.width() + 8, kThumb.height() + 28});
    m_list->setTextElideMode(Qt::ElideMiddle);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setMinimumSize(4 * (kThumb.width() + 8) + 24, 2 * (kThumb.height() + 28) + 6);
    m_list->installEventFilter(this);
    right->addWidget(m_list, 1);
    m_empty = new QLabel("There are no pictures or videos in this project yet. Press Add files to bring some in.", m_list);
    m_empty->setObjectName("dim");
    m_empty->setWordWrap(true);
    m_empty->setAlignment(Qt::AlignCenter);
    auto* cover = new QVBoxLayout(m_list);
    cover->addWidget(m_empty);

    // The words get two columns, or templates with many would become too tall for small screens.
    auto* options = new QGridLayout;
    options->setHorizontalSpacing(12);
    options->setVerticalSpacing(8);
    int cell = 0;
    const auto add = [&](const QString& label, QWidget* field, int span = 1) {
        auto* name = new QLabel(label);
        name->setObjectName("dim");
        name->setBuddy(field);
        field->setAccessibleName(label);
        field->setMinimumWidth(190);
        field->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed); // both columns are equally wide
        options->addWidget(name, cell / 2, cell % 2 * 2);
        options->addWidget(field, cell / 2, cell % 2 * 2 + 1, 1, span);
        ++cell;
    };
    options->setColumnStretch(1, 1);
    options->setColumnStretch(3, 1);
    for (const auto& text : t.texts) {
        auto* field = new QLineEdit(text.words);
        field->setObjectName(QStringLiteral("templateWords%1").arg(m_words.size()));
        field->setPlaceholderText("No text");
        m_words.append(field);
        add(text.label, field);
    }
    if (cell % 2) ++cell;
    m_format = new CalmComboBox;
    m_format->setObjectName("templateFormat");
    if (p.isEmpty()) {
        const std::pair<const char*, QSize> shapes[] = {{"16:9 Landscape", {1920, 1080}}, {"9:16 Vertical", {1080, 1920}}, {"1:1 Square", {1080, 1080}}, {"4:5 Portrait feed", {1080, 1350}}};
        for (const auto& [name, size] : shapes) m_format->addItem(name, size);
        m_format->setCurrentIndex(std::max(0, m_format->findData(t.format)));
    } else {
        m_format->addItem(QStringLiteral("As now, %1 × %2").arg(p.width).arg(p.height), QSize());
        m_format->setEnabled(false);
        m_format->setToolTip("The template goes after what is on the timeline and takes the same shape.");
    }
    add("Shape", m_format);
    m_pace = new CalmComboBox;
    m_pace->setObjectName("templatePace");
    for (const auto& [name, pace] : {std::pair{"Fast", 0.7}, {"Normal", 1.0}, {"Slow", 1.5}, {"Very slow", 2.2}}) m_pace->addItem(name, pace);
    m_pace->setCurrentIndex(1);
    add("Pace", m_pace);
    m_sound = new CalmComboBox;
    m_sound->setObjectName("templateMusic");
    m_sound->addItem("No music", QString());
    for (const auto& s : SoundLibrary::sounds())
        if (s.music) m_sound->addItem(QStringLiteral("%1 (%2)").arg(s.name, s.mood.toLower()), s.id);
    m_sound->setCurrentIndex(std::max(0, m_sound->findData(t.music)));
    add("Music", m_sound, 3);
    right->addLayout(options);
    m_fill = new QCheckBox("Fill the frame");
    m_fill->setObjectName("templateFill");
    m_fill->setToolTip("Cuts off the sides of pictures with another shape. Without this, all of each picture is shown, with black beside it.");
    m_fill->setChecked(true);
    m_voices = new QCheckBox("Keep the sound of my videos");
    m_voices->setObjectName("templateVoices");
    m_voices->setToolTip("The music gets quieter while it can be heard.");
    auto* checks = new QHBoxLayout;
    checks->setSpacing(18);
    checks->addWidget(m_fill);
    checks->addWidget(m_voices);
    checks->addStretch();
    right->addLayout(checks);

    auto* bottom = new QHBoxLayout;
    m_status = new QLabel;
    m_status->setObjectName("templateStatus");
    m_status->setWordWrap(true);
    bottom->addWidget(m_status, 1);
    m_cancel = new QPushButton("Cancel");
    m_cancel->setAutoDefault(false);
    bottom->addWidget(m_cancel);
    m_start = new QPushButton(p.isEmpty() ? "Create video" : "Add to timeline");
    m_start->setObjectName("primary");
    m_start->setDefault(true);
    bottom->addWidget(m_start);
    l->addLayout(bottom);

    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { toggle(item->data(Qt::UserRole).toString()); });
    connect(m_add, &QPushButton::clicked, this, &TemplateDialog::chooseFiles);
    connect(m_all, &QPushButton::clicked, this, [this] {
        for (int i = 0; i < m_list->count(); ++i)
            if (const QString id = m_list->item(i)->data(Qt::UserRole).toString(); !m_chosen.contains(id)) m_chosen.append(id);
        refresh();
    });
    connect(m_none, &QPushButton::clicked, this, [this] {
        m_chosen.clear();
        refresh();
    });
    for (auto* box : {m_format, m_pace, m_sound}) connect(box, &QComboBox::currentIndexChanged, this, &TemplateDialog::refresh);
    connect(m_start, &QPushButton::clicked, this, &TemplateDialog::begin);
    connect(m_cancel, &QPushButton::clicked, this, &TemplateDialog::reject);
    connect(&c->session, &EditorSession::assetsChanged, this, [this] {
        if (m_waiting) finish();
        else refreshMedia();
    });
    auto* soon = new QTimer(this); // many small pictures can become ready at about the same time
    soon->setSingleShot(true);
    soon->setInterval(100);
    connect(soon, &QTimer::timeout, this, &TemplateDialog::refresh);
    connect(&c->media, &MediaService::visualsChanged, soon, [soon] { if (!soon->isActive()) soon->start(); });
    connect(&c->media, &MediaService::importFailed, this, [this](const QString& path, const QString& message) {
        const QString text = QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), message);
        const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        if (!m_waiting) m_status->setText(text);
        else if (samePath(clean, m_music) || m_stickers.contains(clean, Qt::CaseInsensitive)) stopWaiting(text);
    });
    connect(&c->sounds, &SoundLibrary::ready, this, [this](const QString&, const QString& path) {
        if (m_waiting && samePath(path, m_music) && assetAt(m_c->session.project(), m_music).isEmpty()) m_c->importFiles({path});
    });
    connect(&c->sounds, &SoundLibrary::failed, this, [this](const QString& id, const QString& message) {
        if (m_waiting && id == m_sound->currentData().toString()) stopWaiting(message);
    });

    refreshMedia();
    // As many as there are places to begin with. More can be added with a click.
    m_chosen.clear();
    for (int i = 0; i < std::min<qsizetype>(m_list->count(), t.shots.size()); ++i) m_chosen.append(m_list->item(i)->data(Qt::UserRole).toString());
    refresh();
}

bool TemplateDialog::eventFilter(QObject* o, QEvent* e)
{
    if (o == m_list && e->type() == QEvent::KeyPress)
        if (const int key = static_cast<QKeyEvent*>(e)->key(); key == Qt::Key_Space && m_list->currentItem()) {
            toggle(m_list->currentItem()->data(Qt::UserRole).toString());
            return true;
        }
    return QDialog::eventFilter(o, e);
}

void TemplateDialog::chooseFiles()
{
    const auto pattern = [](const QStringList& ext) { return "*." + ext.join(" *."); };
    const QString folder = QSettings().value("import/folder", QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).toString();
    const auto files = QFileDialog::getOpenFileNames(this, "Add pictures and videos", folder,
                                                     QStringLiteral("Pictures and videos (%1 %2)").arg(pattern(MediaProbe::imageExtensions()), pattern(MediaProbe::videoExtensions())));
    if (files.isEmpty()) return;
    QSettings().setValue("import/folder", QFileInfo(files.first()).absolutePath());
    addFiles(files);
}

void TemplateDialog::addFiles(const QStringList& files)
{
    QStringList fresh;
    for (const auto& f : files) {
        const QString id = assetAt(m_c->session.project(), QDir::cleanPath(QFileInfo(f).absoluteFilePath()));
        if (id.isEmpty()) fresh.append(f);
        else if (m_known.contains(id) && !m_chosen.contains(id)) m_chosen.append(id);
    }
    m_status->setText(fresh.isEmpty() ? QString() : QString::fromUtf8("Reading files…"));
    refresh();
    if (!fresh.isEmpty()) m_c->importFiles(fresh); // they are chosen as they arrive
}

void TemplateDialog::refreshMedia()
{
    const auto& p = m_c->session.project();
    QStringList usable;
    for (const auto& a : p.assets)
        if (a.hasVideo() && !a.missing && !StickerLibrary::fromPath(a.path)) usable.append(a.id);
    m_chosen.removeIf([&](const QString& id) { return !usable.contains(id); });
    for (const auto& id : usable)
        if (!m_known.contains(id)) m_chosen.append(id);
    if (usable != m_known) {
        m_known = usable;
        m_status->clear();
        m_list->clear();
        for (const auto& id : usable) {
            auto* item = new QListWidgetItem(p.asset(id)->name, m_list);
            item->setData(Qt::UserRole, id);
            item->setToolTip(p.asset(id)->name);
        }
    }
    refresh();
}

void TemplateDialog::toggle(const QString& assetId)
{
    if (!m_chosen.removeOne(assetId)) m_chosen.append(assetId);
    refresh();
}

TemplateChoices TemplateDialog::choices() const
{
    TemplateChoices out{.media = m_chosen, .format = m_format->currentData().toSize(), .pace = m_pace->currentData().toDouble(), .fill = m_fill->isChecked(), .sound = m_voices->isChecked()};
    for (const auto* field : m_words) out.words.append(field->text());
    return out;
}

void TemplateDialog::refresh()
{
    const auto& p = m_c->session.project();
    for (int i = 0; i < m_list->count(); ++i) {
        auto* item = m_list->item(i);
        const QString id = item->data(Qt::UserRole).toString();
        const auto* a = p.asset(id);
        if (!a) continue;
        const int number = int(m_chosen.indexOf(id)) + 1;
        item->setIcon(thumbnail(m_c->media.thumbnail(*a), *a, number, devicePixelRatioF()));
        item->setData(Qt::AccessibleDescriptionRole, number ? QStringLiteral("Chosen, number %1").arg(number) : QStringLiteral("Not chosen"));
    }
    m_empty->setVisible(!m_list->count());
    for (auto* b : {m_all, m_none}) b->setEnabled(m_list->count());

    // Tried out, to know how long it will be.
    Project trial = Project::create();
    trial.assets = p.assets;
    trial.fps = p.fps;
    ops::addTemplate(trial, m_template, choices());
    const auto places = std::max(m_template.shots.size(), m_chosen.size());
    QString text = QStringLiteral("<b>%1</b><br>").arg(m_template.name.toHtmlEscaped());
    if (m_chosen.isEmpty()) text += QStringLiteral("Made for %1 pictures or videos. More or fewer work too.").arg(m_template.shots.size());
    else text += QStringLiteral("%1 chosen for %2 places, %3 long.").arg(m_chosen.size()).arg(places).arg(formatDuration(trial.duration()));
    if (!m_chosen.isEmpty() && m_chosen.size() < places) text += QStringLiteral(" Some are shown more than once.");
    m_summary->setText(text);
    m_form->setEnabled(!m_waiting);
    m_start->setEnabled(!m_waiting && !m_chosen.isEmpty());
    m_start->setToolTip(m_chosen.isEmpty() ? QStringLiteral("Choose at least one picture or video first") : QString());
    m_cancel->setText(m_waiting ? "Stop" : "Cancel");
}

void TemplateDialog::begin()
{
    m_music.clear();
    m_stickers.clear();
    const auto& p = m_c->session.project();
    QStringList files;
    for (const auto& wanted : m_template.stickers) {
        const auto* s = StickerLibrary::find(wanted.id);
        const QString error = s ? StickerLibrary::create(*s) : QString();
        if (!s || !error.isEmpty()) { // it is only decoration
            qWarning("Template sticker %s: %s", qPrintable(wanted.id), qPrintable(error));
            m_stickers.append(QString());
            continue;
        }
        m_stickers.append(StickerLibrary::filePath(*s));
        if (assetAt(p, m_stickers.last()).isEmpty() && !files.contains(m_stickers.last())) files.append(m_stickers.last());
    }
    if (const auto* music = SoundLibrary::find(m_sound->currentData().toString())) m_music = SoundLibrary::filePath(*music);
    m_waiting = true;
    m_status->setText(m_music.isEmpty() ? QString::fromUtf8("Putting it together…") : QString::fromUtf8("Preparing the music…"));
    refresh();
    if (!files.isEmpty()) m_c->importFiles(files);
    if (!m_music.isEmpty() && assetAt(m_c->session.project(), m_music).isEmpty()) m_c->sounds.prepare(m_sound->currentData().toString());
    finish();
}

void TemplateDialog::finish()
{
    if (!m_waiting) return;
    const auto& p = m_c->session.project();
    auto made = choices();
    for (const auto& path : m_stickers) {
        made.stickers.append(path.isEmpty() ? QString() : assetAt(p, path));
        if (!path.isEmpty() && made.stickers.last().isEmpty()) return; // on its way
    }
    if (!m_music.isEmpty() && (made.music = assetAt(p, m_music)).isEmpty()) return;
    m_waiting = false;
    if (m_c->addTemplate(m_template, made)) accept();
    else stopWaiting("These pictures and videos cannot be used. Choose others.");
}

void TemplateDialog::stopWaiting(const QString& message)
{
    m_waiting = false;
    refreshMedia();
    m_status->setText(message);
}

void TemplateDialog::reject()
{
    if (m_waiting) stopWaiting();
    else QDialog::reject();
}

} // namespace fw
