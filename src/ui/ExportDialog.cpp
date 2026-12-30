#include "ui/ExportDialog.h"

#include "ui/Controller.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace fw {

ExportDialog::ExportDialog(std::shared_ptr<const Project> project, const QString& suggestedPath, QWidget* parent)
    : QDialog(parent), m_project(std::move(project))
{
    setWindowTitle("Export video");
    setMinimumWidth(480);
    theme::styleWindow(this);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(20, 18, 20, 18);
    m_pages = new QStackedWidget;
    outer->addWidget(m_pages);
    const QSettings saved;

    // Settings
    auto* form = new QWidget;
    auto* fl = new QVBoxLayout(form);
    fl->setContentsMargins(0, 0, 0, 0);
    fl->setSpacing(14);
    auto* grid = new QFormLayout;
    grid->setHorizontalSpacing(16);
    grid->setVerticalSpacing(10);
    m_path = new QLineEdit(QDir::toNativeSeparators(suggestedPath));
    auto* browse = new QPushButton("Browse…");
    auto* pathRow = new QHBoxLayout;
    pathRow->setSpacing(8);
    pathRow->addWidget(m_path, 1);
    pathRow->addWidget(browse);
    grid->addRow("Save as", pathRow);

    m_resolution = new QComboBox;
    const int shortSide = std::min(m_project->width, m_project->height);
    const auto scaled = [&](int side) {
        const double k = double(side) / shortSide;
        return QSize(int(std::lround(m_project->width * k / 2)) * 2, int(std::lround(m_project->height * k / 2)) * 2);
    };
    const auto addSize = [&](const QString& name, QSize s) { m_resolution->addItem(QStringLiteral("%1  (%2 × %3)").arg(name).arg(s.width()).arg(s.height()), s); };
    addSize("Same as project", {m_project->width & ~1, m_project->height & ~1});
    for (const auto& [name, side] : {std::pair{"4K", 2160}, {"1440p", 1440}, {"1080p", 1080}, {"720p", 720}, {"480p", 480}})
        if (side != shortSide && std::max(scaled(side).width(), scaled(side).height()) <= 7680) addSize(name, scaled(side));
    grid->addRow("Resolution", m_resolution);

    m_fps = new QComboBox;
    m_fps->addItem(QStringLiteral("Same as project  (%1 fps)").arg(m_project->fps.value(), 0, 'g', 4), QPoint(m_project->fps.num, m_project->fps.den));
    for (const auto r : {Rational{24, 1}, {25, 1}, {30, 1}, {50, 1}, {60, 1}})
        if (r != m_project->fps) m_fps->addItem(QStringLiteral("%1 fps").arg(r.num), QPoint(r.num, r.den));
    grid->addRow("Frame rate", m_fps);

    m_quality = new QComboBox;
    m_quality->addItems({"Small file", "Balanced", "High quality"});
    m_quality->setCurrentIndex(std::clamp(saved.value("export/quality", 1).toInt(), 0, 2));
    grid->addRow("Quality", m_quality);

    m_encoder = new QComboBox;
    m_encoder->addItems({"Automatic (graphics hardware if available)", "Software (slower, works everywhere)"});
    m_encoder->setCurrentIndex(std::clamp(saved.value("export/encoder", 0).toInt(), 0, 1));
    grid->addRow("Encoder", m_encoder);
    m_captions = new QCheckBox("Also save the captions as a subtitle file (SRT)");
    m_captions->setObjectName("exportCaptions");
    m_captions->setToolTip("For sites such as YouTube, where viewers can turn captions on and off. They stay in the picture too.");
    const bool any = !captionsOf(*m_project).isEmpty();
    m_captions->setVisible(any);
    m_captions->setChecked(any && saved.value("export/captions", false).toBool());
    if (any) grid->addRow("Captions", m_captions);
    else m_captions->setParent(form);
    fl->addLayout(grid);
    m_estimate = new QLabel;
    m_estimate->setObjectName("dim");
    fl->addWidget(m_estimate);
    fl->addStretch();
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    auto* close = new QPushButton("Close");
    m_start = new QPushButton("Export");
    m_start->setObjectName("primary");
    m_start->setDefault(true);
    buttons->addWidget(close);
    buttons->addWidget(m_start);
    fl->addLayout(buttons);
    m_pages->addWidget(form);

    // Progress
    auto* running = new QWidget;
    auto* rl = new QVBoxLayout(running);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(10);
    rl->addStretch();
    m_percent = new QLabel;
    m_percent->setObjectName("emptyTitle");
    m_bar = new QProgressBar;
    m_bar->setTextVisible(false);
    m_bar->setRange(0, 1000);
    m_detail = new QLabel;
    m_detail->setObjectName("dim");
    m_encoderLabel = new QLabel;
    m_encoderLabel->setObjectName("dim");
    for (QWidget* w : std::initializer_list<QWidget*>{m_percent, m_bar, m_detail, m_encoderLabel}) rl->addWidget(w);
    rl->addStretch();
    m_cancel = new QPushButton("Cancel export");
    rl->addWidget(m_cancel, 0, Qt::AlignRight);
    m_pages->addWidget(running);

    // Result
    auto* result = new QWidget;
    auto* dl = new QVBoxLayout(result);
    dl->setContentsMargins(0, 0, 0, 0);
    dl->setSpacing(10);
    dl->addStretch();
    m_resultIcon = new QLabel;
    m_resultTitle = new QLabel;
    m_resultTitle->setObjectName("emptyTitle");
    m_resultText = new QLabel;
    m_resultText->setWordWrap(true);
    m_resultText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    dl->addWidget(m_resultIcon);
    dl->addWidget(m_resultTitle);
    dl->addWidget(m_resultText);
    dl->addStretch();
    auto* row = new QHBoxLayout;
    m_again = new QPushButton("Change settings");
    m_reveal = new QPushButton("Show in folder");
    m_play = new QPushButton("Play video");
    auto* done = new QPushButton("Done");
    done->setObjectName("primary");
    row->addWidget(m_again);
    row->addStretch();
    for (auto* b : {m_reveal, m_play, done}) row->addWidget(b);
    dl->addLayout(row);
    m_pages->addWidget(result);

    connect(browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getSaveFileName(this, "Export video", m_path->text(), "MP4 video (*.mp4)", nullptr, QFileDialog::DontConfirmOverwrite);
        if (!f.isEmpty()) m_path->setText(QDir::toNativeSeparators(f));
    });
    connect(m_path, &QLineEdit::textChanged, this, &ExportDialog::updateEstimate);
    for (auto* c : {m_resolution, m_fps, m_quality, m_encoder}) connect(c, &QComboBox::currentIndexChanged, this, &ExportDialog::updateEstimate);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(done, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_start, &QPushButton::clicked, this, &ExportDialog::begin);
    connect(m_again, &QPushButton::clicked, this, [this] { m_pages->setCurrentIndex(0); });
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        m_cancel->setEnabled(false);
        m_percent->setText("Cancelling…");
        m_exporter.cancel();
    });
    connect(m_reveal, &QPushButton::clicked, this, [this] { QProcess::startDetached("explorer.exe", {"/select,", QDir::toNativeSeparators(settings().path)}); });
    connect(m_play, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(settings().path)); });

    connect(&m_exporter, &Exporter::encoderChosen, this, [this](const QString& name) { m_encoderLabel->setText(QStringLiteral("Encoding with %1").arg(name)); });
    connect(&m_exporter, &Exporter::progress, this, [this](double f, double fps) {
        if (!m_cancel->isEnabled()) return;
        m_bar->setValue(int(f * 1000));
        m_percent->setText(QStringLiteral("Exporting… %1%").arg(int(f * 100)));
        const double elapsed = double(m_clock.elapsed()) / 1000;
        if (f > 0.02 && elapsed > 1)
            m_detail->setText(QStringLiteral("About %1 left, %2 frames per second").arg(formatDuration(TimeUs(elapsed / f * (1 - f) * kSecond))).arg(int(fps)));
    });
    connect(&m_exporter, &Exporter::finished, this, [this](const QString& path, QStringList warnings) {
        if (const QString captions = captionsPath(); !captions.isEmpty())
            if (const QString error = Controller::writeCaptions(*m_project, captions); !error.isEmpty()) warnings.append(error);
        QString text = QStringLiteral("%1<br><span style='color:#a3a7b2'>%2, exported in %3</span>").arg(QDir::toNativeSeparators(path).toHtmlEscaped(), formatFileSize(QFileInfo(path).size()), formatDuration(TimeUs(m_clock.elapsed()) * 1000));
        if (!warnings.isEmpty()) text += "<br><br><span style='color:#f2c14e'>Check these:</span><br>" + warnings.join("\n").toHtmlEscaped().replace("\n", "<br>");
        showResult(true, "Export finished", text);
    });
    connect(&m_exporter, &Exporter::failed, this, [this](const QString& m) { showResult(false, "Export failed", m.toHtmlEscaped() + "<br><br>Nothing was written to disk. Details are in the log (Help menu)."); });
    connect(&m_exporter, &Exporter::cancelled, this, [this] { m_pages->setCurrentIndex(0); });
    updateEstimate();
    m_start->setFocus();
}

ExportSettings ExportDialog::settings() const
{
    ExportSettings s;
    s.path = QDir::fromNativeSeparators(m_path->text().trimmed());
    if (!s.path.isEmpty() && QFileInfo(s.path).suffix().compare("mp4", Qt::CaseInsensitive) != 0) s.path += ".mp4";
    const QSize size = m_resolution->currentData().toSize();
    s.width = size.width();
    s.height = size.height();
    const QPoint r = m_fps->currentData().toPoint();
    s.fps = {r.x(), r.y()};
    s.quality = ExportSettings::Quality(m_quality->currentIndex());
    s.encoder = ExportSettings::Encoder(m_encoder->currentIndex());
    return s;
}

QString ExportDialog::captionsPath() const
{
    const QFileInfo video(settings().path);
    return m_captions->isChecked() ? video.absolutePath() + '/' + video.completeBaseName() + ".srt" : QString();
}

void ExportDialog::updateEstimate()
{
    const auto s = settings();
    m_estimate->setText(QStringLiteral("%1 long, about %2 (H.264 video, AAC audio)").arg(formatDuration(m_project->duration()), formatFileSize(s.estimatedBytes(m_project->duration()))));
    m_start->setEnabled(!s.path.isEmpty() && QFileInfo(s.path).isAbsolute());
}

void ExportDialog::begin()
{
    const auto s = settings();
    QStringList existing;
    for (const auto& path : {s.path, captionsPath()})
        if (!path.isEmpty() && QFileInfo::exists(path)) existing.append(QFileInfo(path).fileName());
    if (!existing.isEmpty()
        && QMessageBox::question(this, "Replace file?", existing.size() == 1 ? QStringLiteral("%1 already exists. Replace it?").arg(existing[0]) : QStringLiteral("%1 already exist. Replace them?").arg(existing.join(" and "))) != QMessageBox::Yes)
        return;
    QSettings saved;
    saved.setValue("export/quality", m_quality->currentIndex());
    saved.setValue("export/encoder", m_encoder->currentIndex());
    saved.setValue("export/folder", QFileInfo(s.path).absolutePath());
    if (!captionsOf(*m_project).isEmpty()) saved.setValue("export/captions", m_captions->isChecked());
    m_bar->setValue(0);
    m_percent->setText("Starting…");
    m_detail->setText(" ");
    m_encoderLabel->setText(" ");
    m_cancel->setEnabled(true);
    m_pages->setCurrentIndex(1);
    m_clock.start();
    m_exporter.start(m_project, s);
}

void ExportDialog::showResult(bool ok, const QString& title, const QString& html)
{
    m_resultIcon->setPixmap(theme::icon(ok ? "check" : "warning", ok ? theme::kAccent : theme::kError).pixmap(QSize(32, 32), devicePixelRatioF()));
    m_resultTitle->setText(title);
    m_resultText->setText(html);
    m_reveal->setVisible(ok);
    m_play->setVisible(ok);
    m_again->setVisible(!ok);
    m_pages->setCurrentIndex(2);
}

void ExportDialog::reject()
{
    if (m_exporter.isRunning()) {
        if (QMessageBox::question(this, "Cancel export?", "The export is still running. Stop it and discard the unfinished file?") != QMessageBox::Yes) return;
        if (m_exporter.isRunning()) {
            if (m_cancel->isEnabled()) m_cancel->click();
            return; // back to the settings once it has stopped
        }
        if (m_pages->currentIndex() == 2) return; // it finished while the question was open; show the result
    }
    QDialog::reject();
}

} // namespace fw
