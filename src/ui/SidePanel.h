#pragma once

#include "core/Model.h"

#include <QFrame>
#include <QHash>

class QAction;
class QButtonGroup;
class QStackedWidget;

namespace fw {

class Controller;

/// Left side: an icon rail switching between media, text presets and transitions.
class SidePanel : public QFrame {
    Q_OBJECT
public:
    SidePanel(Controller* c, QAction* importAction, QWidget* parent = nullptr);
    void showPage(int index); ///< 0 media, 1 text, 2 transitions

private:
    [[nodiscard]] QWidget* createTextPage(Controller* c);
    [[nodiscard]] QWidget* createTransitionPage(Controller* c);
    void loadTransitionPreviews();

    QStackedWidget* m_pages;
    QButtonGroup* m_group;
    QHash<TransitionType, QWidget*> m_transitionTiles;
    bool m_previewsRequested = false;
};

} // namespace fw
