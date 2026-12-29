#pragma once

#include "core/Types.h"

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QThreadPool>

namespace fw {

/// The music and sound effects that come with the program. They are synthesized on first use (see Recipes.h) and kept as
/// WAV files in the data folder, so on the timeline they are ordinary media. A lost file can always be made again.
class SoundLibrary : public QObject {
    Q_OBJECT
public:
    struct Sound {
        QString id;
        QString name;
        QString group; ///< heading in the list; music has none
        QString mood;  ///< a few words on what it is like
        TimeUs duration = 0;
        bool music = false;
    };

    explicit SoundLibrary(QObject* parent = nullptr);
    ~SoundLibrary() override;

    [[nodiscard]] static const QList<Sound>& sounds();
    [[nodiscard]] static const Sound* find(const QString& id);
    [[nodiscard]] static QString filePath(const Sound& s);
    /// The library sound a project's media path refers to, also if it was saved on another computer. Null for other files.
    [[nodiscard]] static const Sound* fromPath(const QString& path);

    /// Makes the file if there is none yet. Always answers later, through ready() or failed().
    void prepare(const QString& id);
    /// The same, right here; takes up to a few seconds for music. Returns an error message, empty if all went well.
    [[nodiscard]] static QString create(const Sound& s);

signals:
    void ready(const QString& id, const QString& path);
    void failed(const QString& id, const QString& message);

private:
    QThreadPool m_pool;
    QSet<QString> m_busy;
};

} // namespace fw
