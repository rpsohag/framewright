#pragma once

#include "timeline/Silence.h"

#include <QDialog>

class QLabel;
class QPushButton;

namespace fw {

class Controller;
class SliderRow;

/// Looks for the silent parts of the video and shows them on the timeline while it is open.
class SilenceDialog : public QDialog {
    Q_OBJECT
public:
    explicit SilenceDialog(Controller* c, QWidget* parent = nullptr);
    ~SilenceDialog() override;
    [[nodiscard]] const QList<TimeSpan>& parts() const { return m_parts; }

private:
    void listen(); ///< as soon as the sound has been analysed
    void refresh();

    Controller* m_c;
    QSet<QString> m_clips;
    SoundLevels m_levels;
    QList<TimeSpan> m_parts;
    SliderRow *m_level, *m_shortest, *m_keep;
    QLabel* m_result;
    QPushButton* m_remove;
};

} // namespace fw
