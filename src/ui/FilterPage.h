#pragma once

#include "ui/CategoryPage.h"

namespace fw {

class Controller;

/// Ready-made looks for the colours of a clip, by category and with a search field, and a way to use LUT files.
class FilterPage : public CategoryPage {
    Q_OBJECT
public:
    explicit FilterPage(Controller* c, QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* e) override;

private:
    /// Marks the filter that the selected clips have.
    void markSelected();

    Controller* m_c;
    QList<PresetTile*> m_tiles; ///< in the order of filterInfos()
    bool m_previewsMade = false;
};

} // namespace fw
