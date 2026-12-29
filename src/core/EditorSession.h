#pragma once

#include "core/Model.h"

#include <QObject>
#include <QSet>
#include <functional>
#include <memory>

namespace fw {

/// The open document: current project, selection, undo history and file state. Lives on the UI thread; other threads
/// only ever see immutable snapshots.
class EditorSession : public QObject {
    Q_OBJECT
public:
    explicit EditorSession(QObject* parent = nullptr);

    [[nodiscard]] const Project& project() const { return *m_project; }
    [[nodiscard]] std::shared_ptr<const Project> snapshot() const { return m_project; }

    void reset(Project project, const QString& path, bool dirty = false);

    /// Runs `fn` on a copy of the project; if it returns true and something changed, the copy becomes current and the
    /// change is undoable. Consecutive edits with the same non-empty mergeKey collapse into one undo step.
    bool edit(const QString& label, const std::function<bool(Project&)>& fn, const QString& mergeKey = {});
    /// Ends merging, e.g. when a slider is released.
    void sealMerge() { m_mergeKey.clear(); }

    /// Live drags: each preview replaces the last one without touching the history, until committed or cancelled.
    void previewEdit(Project next);
    void commitPreview(const QString& label);
    void cancelPreview();
    [[nodiscard]] bool isPreviewing() const { return m_previewBase != nullptr; }

    /// The media bin is not part of the undo history: undoing a cut should not make imported files vanish.
    void updateAssets(const std::function<void(QList<MediaAsset>&)>& fn, bool markDirty = true);
    void setName(const QString& name);

    void undo();
    void redo();
    [[nodiscard]] bool canUndo() const { return !m_undo.isEmpty(); }
    [[nodiscard]] bool canRedo() const { return !m_redo.isEmpty(); }
    [[nodiscard]] QString undoLabel() const { return m_undo.isEmpty() ? QString() : m_undo.last().label; }
    [[nodiscard]] QString redoLabel() const { return m_redo.isEmpty() ? QString() : m_redo.last().label; }

    [[nodiscard]] const QSet<QString>& selection() const { return m_selection; }
    void select(const QSet<QString>& clipIds);
    /// A transition or effect is selected on its own, never together with clips.
    [[nodiscard]] const QString& selectedBlock() const { return m_block; }
    [[nodiscard]] QString selectedTransition() const { return m_project->block(m_block).transition ? m_block : QString(); }
    [[nodiscard]] QString selectedEffect() const { return m_project->block(m_block).effect ? m_block : QString(); }
    void selectBlock(const QString& id);

    [[nodiscard]] QString path() const { return m_path; }
    [[nodiscard]] bool isDirty() const { return m_dirty; }
    /// Increases on every change; lets autosave tell whether there is anything new to write.
    [[nodiscard]] quint64 revision() const { return m_revision; }
    void markSaved(const QString& path);

signals:
    void projectChanged();
    void assetsChanged();
    void selectionChanged();
    void historyChanged();
    void documentStateChanged(); ///< name, path or dirty flag

private:
    struct Entry {
        QString label;
        std::shared_ptr<const Project> project;
    };
    void setCurrent(std::shared_ptr<const Project> p);
    void setDirty(bool dirty);
    void pruneSelection();
    void push(const QString& label, std::shared_ptr<const Project> before);
    [[nodiscard]] std::shared_ptr<const Project> withCurrentAssets(const Project& old) const;

    std::shared_ptr<const Project> m_project;
    std::shared_ptr<const Project> m_previewBase;
    QList<Entry> m_undo;
    QList<Entry> m_redo;
    QString m_mergeKey;
    QSet<QString> m_selection;
    QString m_block;
    QString m_path;
    bool m_dirty = false;
    quint64 m_revision = 0;
};

} // namespace fw
