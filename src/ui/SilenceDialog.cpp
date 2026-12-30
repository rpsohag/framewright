#include "ui/SilenceDialog.h"

#include "ui/Controller.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QDialogButtonBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>

namespace fw {

SilenceDialog::SilenceDialog(Controller* c, QWidget* parent) : QDialog(parent), m_c(c), m_clips(c->speechClips())
{
    setObjectName("silenceDialog");
    setWindowTitle("Remove silent parts");
    setMinimumWidth(420);
    theme::styleWindow(this);
    auto* l = new QVBoxLayout(this);
    l->setContentsMargins(16, 14, 16, 14);
    l->setSpacing(10);
    const bool selected = !(m_clips & c->session.selection()).isEmpty();
    auto* hint = new QLabel(QStringLiteral("%1 The marked parts are cut out of all tracks, so everything stays together. Music with \"Lower under other sound\" plays on.")
                                .arg(selected ? "Looks for pauses in the selected clips." : "Looks for pauses in the whole video. To judge by one voice only, select its clips first."));
    hint->setObjectName("dim");
    hint->setWordWrap(true);
    l->addWidget(hint);
    const auto add = [&](SliderRow* row, const char* name, const QString& tip) {
        row->setObjectName(name);
        row->setToolTip(tip);
        connect(row, &SliderRow::valueEdited, this, &SilenceDialog::refresh);
        l->addWidget(row);
        return row;
    };
    const PauseOptions usual;
    m_level = add(new SliderRow("Quieter than", {-45, -15, 1, -34, 0, " dB"}), "silenceLevel", "Raise this if pauses with background noise are not found, lower it if quiet words are");
    m_shortest = add(new SliderRow("Longer than", {0.2, 3, 0.1, double(usual.shortest) / kSecond, 1, " s"}), "silenceShortest", "Shorter pauses stay");
    m_keep = add(new SliderRow("Leave", {0, 0.5, 0.05, double(usual.keep) / kSecond, 2, " s"}), "silenceKeep", "How much of each pause stays next to the words, so that they are not cut off");
    m_shortest->setValue(double(usual.shortest) / kSecond);
    m_keep->setValue(double(usual.keep) / kSecond);
    m_result = new QLabel;
    m_result->setObjectName("silenceResult");
    l->addWidget(m_result);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_remove = box->addButton("Remove", QDialogButtonBox::AcceptRole);
    m_remove->setObjectName("primary");
    l->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(&c->media, &MediaService::visualsChanged, this, &SilenceDialog::listen);
    listen();
}

SilenceDialog::~SilenceDialog() { m_c->mark({}); }

void SilenceDialog::listen()
{
    if (!m_levels.empty()) return;
    const auto& p = m_c->session.project();
    bool waiting = false;
    for (const auto& id : m_clips) waiting |= m_c->media.peaks(*p.asset(p.clip(id)->assetId)).isEmpty(); // asks for all of them
    if (waiting) {
        m_result->setText(QString::fromUtf8("Listening to the sound…"));
        m_remove->setEnabled(false);
        return;
    }
    m_levels = soundLevels(p, m_clips, [this](const MediaAsset& a) { return m_c->media.peaks(a); });
    m_level->setValue(std::round(20 * std::log10(suggestedPauseLevel(m_levels))));
    refresh();
}

void SilenceDialog::refresh()
{
    if (m_levels.empty()) return;
    m_parts = pauses(m_levels, {.level = std::pow(10, m_level->value() / 20), .shortest = TimeUs(m_shortest->value() * kSecond), .keep = TimeUs(m_keep->value() * kSecond)});
    TimeUs total = 0;
    for (const auto& s : m_parts) total += s.end - s.start;
    m_result->setText(m_parts.isEmpty() ? QStringLiteral("No silent parts found")
                                        : QStringLiteral("%1, %2 s in total").arg(m_parts.size() == 1 ? QStringLiteral("1 silent part") : QStringLiteral("%1 silent parts").arg(m_parts.size())).arg(double(total) / kSecond, 0, 'f', 1));
    m_remove->setEnabled(!m_parts.isEmpty());
    m_c->mark(m_parts);
}

} // namespace fw
