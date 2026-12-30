#include "ui/CaptionPage.h"

#include "render/CaptionPreviews.h"
#include "ui/Controller.h"
#include "ui/PresetTile.h"
#include "ui/Theme.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFuture>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPromise>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QThreadPool>
#include <QVBoxLayout>

namespace fw {

CaptionPage::CaptionPage(Controller* c, QWidget* parent) : CategoryPage(parent), m_c(c)
{
    auto* buttons = new QWidget;
    auto* rows = new QVBoxLayout(buttons);
    rows->setContentsMargins(0, 0, 4, 0);
    rows->setSpacing(6);
    auto* speech = new QPushButton(theme::icon("mic"), "Captions from speech");
    speech->setObjectName("captionSpeech");
    speech->setToolTip(c->actions.autoCaptions->toolTip());
    speech->setEnabled(c->actions.autoCaptions->isEnabled());
    connect(speech, &QPushButton::clicked, c->actions.autoCaptions, &QAction::trigger);
    connect(c->actions.autoCaptions, &QAction::enabledChanged, speech, &QWidget::setEnabled);
    rows->addWidget(speech);
    auto* row = new QHBoxLayout;
    row->setSpacing(6);
    rows->addLayout(row);
    auto* write = new QPushButton("Paste text");
    write->setObjectName("captionWrite");
    write->setToolTip("Write or paste everything that is said, and get a caption for each line");
    connect(write, &QPushButton::clicked, this, &CaptionPage::writeCaptions);
    auto* import = new QPushButton("Import");
    import->setObjectName("captionImport");
    import->setToolTip("Add the captions from a subtitle file (SRT or VTT), at the times it says");
    connect(import, &QPushButton::clicked, this, &CaptionPage::importFile);
    auto* save = new QPushButton("Export");
    save->setObjectName("captionExport");
    save->setToolTip(c->actions.exportCaptions->toolTip());
    save->setEnabled(c->actions.exportCaptions->isEnabled());
    connect(save, &QPushButton::clicked, c->actions.exportCaptions, &QAction::trigger);
    connect(c->actions.exportCaptions, &QAction::enabledChanged, save, &QWidget::setEnabled);
    for (auto* b : {write, import, save}) {
        b->setStyleSheet("padding: 6px 4px;"); // the panel can be narrow
        row->addWidget(b, 1);
    }

    QList<Item> items;
    for (int i = 0; i < captionStyles().size(); ++i) {
        const auto& style = captionStyles()[i];
        auto* t = new PresetTile(style.name, mime::kCaption, i, [](QPainter& p, QRectF r) {
            theme::icon("caption", theme::kTextFaint).paint(&p, QRectF(r.center() - QPointF(10, 10), QSizeF(20, 20)).toRect()); // until the previews are ready
        });
        t->setObjectName("caption-" + style.id);
        t->setToolTip(QStringLiteral("%1. Click to add a caption at the playhead or to change the selected ones, or drag it to the timeline or the picture.").arg(style.name));
        connect(t, &QAbstractButton::clicked, c, [c, i] { c->applyCaption(i); });
        m_tiles.append(t);
        items.append({style.name, style.category, style.keywords, t});
    }
    build({"caption", "Search caption styles", "Click to add a caption at the playhead, then type its words on the right. With captions selected, a click changes their style.",
           "No styles found. Try another word, such as karaoke, neon or wedding."}, items, {buttons});
    connect(&c->session, &EditorSession::projectChanged, this, &CaptionPage::markSelected);
    connect(&c->session, &EditorSession::selectionChanged, this, &CaptionPage::markSelected);
}

void CaptionPage::writeCaptions()
{
    QDialog d(window());
    d.setObjectName("captionDialog");
    d.setWindowTitle("Paste text");
    d.resize(460, 380);
    theme::styleWindow(&d);
    auto* l = new QVBoxLayout(&d);
    l->setContentsMargins(16, 14, 16, 14);
    l->setSpacing(10);
    auto* hint = new QLabel("Each line becomes a caption, and long lines are divided. They start at the playhead and last as long as they take to read. "
                            "Afterwards, drag them on the timeline to match the speech.");
    hint->setObjectName("dim");
    hint->setWordWrap(true);
    l->addWidget(hint);
    auto* text = new QPlainTextEdit;
    text->setPlaceholderText("Hello and welcome!\nToday I will show you something new.");
    text->setAccessibleName("Words of the captions");
    l->addWidget(text, 1);
    auto* count = new QLabel;
    count->setObjectName("dim");
    l->addWidget(count);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* add = box->addButton("Add captions", QDialogButtonBox::AcceptRole);
    add->setObjectName("primary");
    l->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    const auto update = [=] {
        const auto lines = captionsFromText(text->toPlainText(), 0);
        add->setEnabled(!lines.isEmpty());
        count->setText(lines.isEmpty() ? QStringLiteral("No captions yet")
                                       : QStringLiteral("%1, %2 long").arg(lines.size() == 1 ? QStringLiteral("1 caption") : QStringLiteral("%1 captions").arg(lines.size()),
                                                                           formatDuration(lines.last().start + lines.last().duration)));
    };
    connect(text, &QPlainTextEdit::textChanged, &d, update);
    update();
    text->setFocus();
    if (d.exec() == QDialog::Accepted) m_c->addCaptions(captionsFromText(text->toPlainText(), m_c->playhead()));
}

void CaptionPage::importFile()
{
    const QString folder = QSettings().value("import/folder", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)).toString();
    const QString file = QFileDialog::getOpenFileName(window(), "Import captions", folder, "Subtitles (*.srt *.vtt)");
    if (!file.isEmpty()) m_c->importCaptions(file);
}

void CaptionPage::markSelected()
{
    if (!isVisible()) return;
    QString style;
    bool same = true;
    for (const auto& id : m_c->session.selection()) {
        const auto* c = m_c->session.project().clip(id);
        if (!c || !isCaption(*c)) continue;
        same &= style.isEmpty() || style == c->text.caption;
        style = c->text.caption;
    }
    for (int i = 0; i < m_tiles.size(); ++i) m_tiles[i]->setOn(same && captionStyles()[i].id == style);
}

void CaptionPage::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    markSelected();
    loadPreviews();
}

void CaptionPage::loadPreviews()
{
    if (std::exchange(m_previewsRequested, true)) return;
    auto promise = std::make_shared<QPromise<CaptionPreviews>>();
    // Runs on this thread, and not at all if the page is gone by then.
    promise->future().then(this, [this](const CaptionPreviews& previews) {
        for (int i = 0; i < m_tiles.size(); ++i) {
            const auto& style = captionStyles()[i];
            const bool grows = style.look.motion == TextMotion::Reveal || style.look.motion == TextMotion::Type;
            m_tiles[i]->setFrames(previews.frames.value(style.id), grows ? 1 : 0.4);
        }
    });
    QThreadPool::globalInstance()->start([promise] {
        promise->start();
        promise->addResult(CaptionPreviews::render({240, 150}));
        promise->finish();
    });
}

} // namespace fw
