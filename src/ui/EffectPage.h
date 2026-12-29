#pragma once

#include "ui/CategoryPage.h"

namespace fw {

class Controller;

/// The effects to put on the timeline, by category and with a search field.
class EffectPage : public CategoryPage {
    Q_OBJECT
public:
    explicit EffectPage(Controller* c, QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* e) override;

private:
    void loadPreviews();
    /// Marks the kind of the selected effect.
    void markSelected();

    Controller* m_c;
    QList<PresetTile*> m_tiles; ///< in the order of effectInfos()
    bool m_previewsRequested = false;
};

} // namespace fw
