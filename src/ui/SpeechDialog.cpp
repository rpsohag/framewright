#include "ui/SpeechDialog.h"

#include "ui/Controller.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

namespace fw {

SpeechDialog::SpeechDialog(Controller* c, QWidget* parent) : QDialog(parent), m_c(c)
{
    setObjectName("speechDialog");
    setWindowTitle("Captions from speech");
    setFixedWidth(460);
    theme::styleWindow(this);
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(16, 14, 16, 14);
    l->setSpacing(10);
    const bool selected = !(c->speechClips() & c->session.selection()).isEmpty();
    auto* hint = new QLabel(QStringLiteral("Writes down what is said in %1. This happens on your computer: your sound is not sent anywhere. Read the captions afterwards, because some words may be wrong.")
                                .arg(selected ? "the selected clips" : "the video"));
    hint->setObjectName("dim");
    hint->setWordWrap(true);
    l->addWidget(hint);

    auto* form = new QFormLayout;
    form->setHorizontalSpacing(12);
    m_language = new CalmComboBox;
    m_language->setAccessibleName("Language");
    QList<QPair<QString, QString>> languages;
    for (const auto& code : SpeechRecognizer::languages())
        if (const auto language = QLocale::codeToLanguage(code); language != QLocale::AnyLanguage) languages.append({QLocale::languageToString(language), code});
    std::sort(languages.begin(), languages.end());
    m_language->addItem("Find out by itself", QString());
    for (const auto& [name, code] : languages) m_language->addItem(name, code);
    m_language->setCurrentIndex(std::max(0, m_language->findData(QSettings().value("speech/language").toString())));
    form->addRow("Language", m_language);
    m_model = new CalmComboBox;
    m_model->setObjectName("speechModel");
    m_model->setAccessibleName("Quality");
    m_model->setToolTip("Quick is good enough for clear English. Most other languages need Better or Best, which take longer.");
    for (const auto& m : SpeechRecognizer::models()) m_model->addItem(QStringLiteral("%1 (%2)").arg(m.name, formatFileSize(m.size)), m.id);
    m_model->setCurrentIndex(std::max(0, m_model->findData(QSettings().value("speech/model", "small").toString())));
    form->addRow("Quality", m_model);
    l->addLayout(form);

    m_replace = new QCheckBox("Remove the captions that are there now");
    m_replace->setObjectName("speechReplace");
    m_replace->setVisible(c->actions.exportCaptions->isEnabled());
    l->addWidget(m_replace);
    m_status = new QLabel;
    m_status->setObjectName("speechStatus");
    m_status->setWordWrap(true);
    l->addWidget(m_status);
    m_bar = new QProgressBar;
    m_bar->setTextVisible(false);
    m_bar->setRange(0, 1000);
    l->addWidget(m_bar);
    auto* row = new QHBoxLayout;
    row->addStretch();
    m_cancel = new QPushButton("Cancel");
    m_cancel->setAutoDefault(false);
    row->addWidget(m_cancel);
    m_start = new QPushButton;
    m_start->setObjectName("primary");
    m_start->setDefault(true);
    row->addWidget(m_start);
    l->addLayout(row);

    connect(m_start, &QPushButton::clicked, this, &SpeechDialog::begin);
    connect(m_cancel, &QPushButton::clicked, this, &SpeechDialog::reject);
    connect(m_model, &QComboBox::currentIndexChanged, this, &SpeechDialog::refresh);
    connect(&m_recognizer, &SpeechRecognizer::progress, this, [this](const QString& step, double done) {
        m_status->setText(QStringLiteral("%1: %2 %").arg(step).arg(int(done * 100)));
        m_bar->setValue(int(done * 1000));
    });
    connect(&m_recognizer, &SpeechRecognizer::finished, this, [this](const QList<CaptionLine>& lines) {
        if (lines.isEmpty()) {
            refresh();
            m_status->setText("No words were understood. Try a better quality, or choose the language yourself.");
            return;
        }
        m_c->addCaptions(lines, m_replace->isChecked());
        accept();
    });
    connect(&m_recognizer, &SpeechRecognizer::failed, this, [this](const QString& message) {
        refresh();
        m_status->setText(message);
    });
    connect(&m_recognizer, &SpeechRecognizer::cancelled, this, &SpeechDialog::refresh);
    refresh();
}

const SpeechRecognizer::Model& SpeechDialog::model() const { return SpeechRecognizer::models()[m_model->currentIndex()]; }

void SpeechDialog::refresh()
{
    const bool busy = m_recognizer.isRunning();
    const qint64 missing = SpeechRecognizer::bytesToDownload(model());
    for (QWidget* w : {static_cast<QWidget*>(m_model), static_cast<QWidget*>(m_language), static_cast<QWidget*>(m_replace), static_cast<QWidget*>(m_start)}) w->setEnabled(!busy);
    m_bar->setVisible(busy);
    m_start->setText(missing ? "Download and start" : "Make captions");
    m_cancel->setText(busy ? "Stop" : "Cancel");
    if (!busy)
        m_status->setText(missing ? QStringLiteral("Needs to download %1 once, from github.com and huggingface.co. After that it works without the internet.").arg(formatFileSize(missing)) : QString());
}

void SpeechDialog::begin()
{
    QSettings().setValue("speech/model", m_model->currentData());
    QSettings().setValue("speech/language", m_language->currentData());
    Project p = m_c->session.project();
    const auto clips = m_c->speechClips();
    for (auto& t : p.tracks) t.clips.removeIf([&](const Clip& c) { return !clips.contains(c.id); });
    m_recognizer.start(std::make_shared<const Project>(std::move(p)), model(), m_language->currentData().toString());
    refresh();
    m_status->setText(QString::fromUtf8("Starting…"));
    m_bar->setValue(0);
}

void SpeechDialog::reject()
{
    if (m_recognizer.isRunning()) m_recognizer.cancel();
    else QDialog::reject();
}

} // namespace fw
