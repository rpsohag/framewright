#pragma once

#include "ui/CategoryPage.h"

namespace fw {

class Controller;

/// Caption styles by category, and ways to add many captions at once.
class CaptionPage : public CategoryPage {
    Q_OBJECT
public:
    explicit CaptionPage(Controller* c, QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* e) override;

private:
    void writeCaptions();
    void importFile();
    void loadPreviews();
    /// Marks the style of the selected captions, if they have the same.
    void markSelected();

    Controller* m_c;
    QList<PresetTile*> m_tiles; ///< in the order of captionStyles()
    bool m_previewsRequested = false;
};

} // namespace fw
