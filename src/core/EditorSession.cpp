#include "core/EditorSession.h"

namespace fw {

namespace {
constexpr int kMaxHistory = 200;
}

EditorSession::EditorSession(QObject* parent) : QObject(parent), m_project(std::make_shared<Project>(Project::create())) {}

void EditorSession::reset(Project project, const QString& path, bool dirty)
{
    m_undo.clear();
    m_redo.clear();
    m_mergeKey.clear();
    m_previewBase.reset();
    m_selection.clear();
    m_transition.clear();
    m_path = path;
    m_dirty = dirty;
    m_project = std::make_shared<Project>(std::move(project));
    ++m_revision;
    emit assetsChanged();
    emit selectionChanged();
    emit projectChanged();
    emit historyChanged();
    emit documentStateChanged();
}

void EditorSession::setCurrent(std::shared_ptr<const Project> p)
{
    m_project = std::move(p);
    ++m_revision;
    pruneSelection();
    emit projectChanged();
}

void EditorSession::setDirty(bool dirty)
{
    if (m_dirty == dirty) return;
    m_dirty = dirty;
    emit documentStateChanged();
}

void EditorSession::pruneSelection()
{
    QSet<QString> kept;
    for (const auto& id : m_selection)
        if (m_project->clip(id)) kept.insert(id);
    const bool gone = !m_transition.isEmpty() && !m_project->transition(m_transition);
    if (gone) m_transition.clear();
    if (kept != m_selection || gone) {
        m_selection = kept;
        emit selectionChanged();
    }
}

void EditorSession::push(const QString& label, std::shared_ptr<const Project> before)
{
    m_undo.append({label, std::move(before)});
    if (m_undo.size() > kMaxHistory) m_undo.removeFirst();
    m_redo.clear();
}

bool EditorSession::edit(const QString& label, const std::function<bool(Project&)>& fn, const QString& mergeKey)
{
    if (m_previewBase) cancelPreview();
    auto next = std::make_shared<Project>(*m_project);
    if (!fn(*next) || *next == *m_project) return false;
    const bool merge = !mergeKey.isEmpty() && mergeKey == m_mergeKey && !m_undo.isEmpty();
    if (!merge) push(label, m_project);
    m_mergeKey = mergeKey;
    setCurrent(std::move(next));
    setDirty(true);
    emit historyChanged();
    return true;
}

void EditorSession::previewEdit(Project next)
{
    if (!m_previewBase) m_previewBase = m_project;
    if (next == *m_project) return;
    setCurrent(std::make_shared<Project>(std::move(next)));
}

void EditorSession::commitPreview(const QString& label)
{
    if (!m_previewBase) return;
    const auto base = std::exchange(m_previewBase, nullptr);
    if (*base == *m_project) return;
    push(label, base);
    m_mergeKey.clear();
    setDirty(true);
    emit historyChanged();
}

void EditorSession::cancelPreview()
{
    if (!m_previewBase) return;
    setCurrent(withCurrentAssets(*std::exchange(m_previewBase, nullptr)));
}

void EditorSession::updateAssets(const std::function<void(QList<MediaAsset>&)>& fn, bool markDirty)
{
    auto next = std::make_shared<Project>(*m_project);
    fn(next->assets);
    if (next->assets == m_project->assets) return;
    setCurrent(std::move(next));
    emit assetsChanged();
    if (markDirty) setDirty(true);
}

void EditorSession::setName(const QString& name)
{
    if (name.trimmed().isEmpty() || name == m_project->name) return;
    auto next = std::make_shared<Project>(*m_project);
    next->name = name.trimmed();
    setCurrent(std::move(next));
    m_dirty = true;
    emit documentStateChanged();
}

std::shared_ptr<const Project> EditorSession::withCurrentAssets(const Project& old) const
{
    auto p = std::make_shared<Project>(old);
    p->name = m_project->name;
    p->assets = m_project->assets;
    // Bring back assets that were removed from the bin since, if this state's clips still need them.
    for (const auto& a : old.assets) {
        if (p->asset(a.id)) continue;
        for (const auto& t : old.tracks)
            for (const auto& c : t.clips)
                if (c.assetId == a.id && !p->asset(a.id)) p->assets.append(a);
    }
    return p;
}

void EditorSession::undo()
{
    if (m_previewBase) {
        cancelPreview();
        return;
    }
    if (m_undo.isEmpty()) return;
    const auto e = m_undo.takeLast();
    m_redo.append({e.label, m_project});
    m_mergeKey.clear();
    setCurrent(withCurrentAssets(*e.project));
    emit assetsChanged();
    setDirty(true);
    emit historyChanged();
}

void EditorSession::redo()
{
    if (m_previewBase || m_redo.isEmpty()) return;
    const auto e = m_redo.takeLast();
    m_undo.append({e.label, m_project});
    m_mergeKey.clear();
    setCurrent(withCurrentAssets(*e.project));
    emit assetsChanged();
    setDirty(true);
    emit historyChanged();
}

void EditorSession::select(const QSet<QString>& clipIds)
{
    if (clipIds == m_selection && m_transition.isEmpty()) return;
    m_selection = clipIds;
    m_transition.clear();
    m_mergeKey.clear();
    emit selectionChanged();
}

void EditorSession::selectTransition(const QString& id)
{
    if (id == m_transition || !m_project->transition(id)) return;
    m_selection.clear();
    m_transition = id;
    m_mergeKey.clear();
    emit selectionChanged();
}

void EditorSession::markSaved(const QString& path)
{
    m_path = path;
    m_dirty = false;
    emit documentStateChanged();
}

} // namespace fw
