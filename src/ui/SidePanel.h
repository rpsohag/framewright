#pragma once

#include "core/Model.h"

#include <QFrame>
#include <QHash>

class QAction;
class QButtonGroup;
class QStackedWidget;

namespace fw {

class Controller;

/// Left side: an icon rail switching between media, templates, sounds, stickers, effects, filters, text presets, captions and transitions.
class SidePanel : public QFrame {
    Q_OBJECT
public:
    SidePanel(Controller* c, QAction* importAction, QWidget* parent = nullptr);
    enum Page { Media, Templates, Audio, Stickers, Effects, Filters, Text, Captions, Transitions };
    void showPage(int page);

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
