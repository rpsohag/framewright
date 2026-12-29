#pragma once

#include <QHash>
#include <QTimer>
#include <QWidget>

class QAction;

namespace fw {

class Controller;

/// The built-in music and sound effects: listen, add at the playhead, or drag to the timeline.
class AudioPage : public QWidget {
    Q_OBJECT
public:
    AudioPage(Controller* c, QAction* importAction, QWidget* parent = nullptr);

protected:
    void hideEvent(QHideEvent* e) override;

private:
    class Row;
    [[nodiscard]] QWidget* createList(bool music);
    void listen(const QString& id); ///< starts a sound, or stops it if it is the one playing
    void stop();
    void refresh();

    Controller* m_c;
    QHash<QString, Row*> m_rows;
    QString m_current; ///< being listened to; empty for none
    bool m_waiting = false; ///< its file is still being made
    QTimer m_tick;
};

} // namespace fw
