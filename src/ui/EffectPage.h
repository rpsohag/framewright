#pragma once

#include "core/Effects.h"

#include <QList>
#include <QWidget>

class QButtonGroup;
class QLabel;
class QLineEdit;
class QScrollArea;

namespace fw {

class Controller;
class FlowBox;
class PresetTile;

/// The effects to put on the timeline, by category and with a search field.
class EffectPage : public QWidget {
    Q_OBJECT
public:
    explicit EffectPage(Controller* c, QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* e) override;

private:
    void filter();
    void loadPreviews();
    /// Marks the kind of the selected effect.
    void markSelected();

    Controller* m_c;
    QLineEdit* m_search;
    QButtonGroup* m_categories; ///< 0 is all of them
    QScrollArea* m_scroll;
    FlowBox* m_grid;
    QLabel* m_nothing;
    QStringList m_categoryNames;
    QList<PresetTile*> m_tiles; ///< in the order of effectInfos()
    QList<QLabel*> m_headings;  ///< one per category
    bool m_previewsRequested = false;
};

} // namespace fw
