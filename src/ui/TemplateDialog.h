#pragma once

#include "timeline/Templates.h"

#include <QDialog>
#include <QImage>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace fw {

class CalmComboBox;
class Controller;

/// Asks for the pictures, words, shape, pace and music of a template, and puts it on the timeline.
class TemplateDialog : public QDialog {
    Q_OBJECT
public:
    /// `frames` show what the template looks like; there may be none yet.
    TemplateDialog(Controller* c, const VideoTemplate& t, const QList<QImage>& frames, QWidget* parent = nullptr);
    void reject() override; ///< while the music is being made, only stops waiting for it

    /// Adds files to the choice, importing them first if necessary.
    void addFiles(const QStringList& files);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    void chooseFiles();
    /// Brings the list up to date with the media bin.
    void refreshMedia();
    void toggle(const QString& assetId);
    /// Numbers and marks in the list, and what is said about the result.
    void refresh();
    [[nodiscard]] TemplateChoices choices() const;
    void begin();
    /// Builds the template once the files it needs are in the media bin.
    void finish();
    void stopWaiting(const QString& message = {});

    Controller* m_c;
    const VideoTemplate& m_template;
    QStringList m_known;  ///< assets seen so far; newer ones were imported for this
    QStringList m_chosen; ///< in the order in which they are shown
    bool m_waiting = false;
    QString m_music;         ///< file to wait for; empty: none
    QStringList m_stickers;  ///< likewise, one for each sticker

    QListWidget* m_list;
    QLabel *m_empty, *m_summary, *m_status;
    CalmComboBox *m_format, *m_pace, *m_sound;
    QCheckBox *m_fill, *m_voices;
    QList<QLineEdit*> m_words;
    QWidget* m_form;
    QPushButton *m_add, *m_all, *m_none, *m_start, *m_cancel;
};

} // namespace fw
