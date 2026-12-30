#pragma once

#include "ui/CategoryPage.h"

namespace fw {

class Controller;

/// The ready-made videos, by category and with a search field. A click opens a TemplateDialog.
class TemplatePage : public CategoryPage {
    Q_OBJECT
public:
    explicit TemplatePage(Controller* c, QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* e) override;

private:
    void loadPreviews();

    QList<PresetTile*> m_tiles; ///< in the order of videoTemplates()
    bool m_previewsRequested = false;
};

} // namespace fw
