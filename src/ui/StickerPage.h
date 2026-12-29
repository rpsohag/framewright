#pragma once

#include <QList>
#include <QWidget>

class QButtonGroup;
class QLabel;
class QLineEdit;
class QScrollArea;

namespace fw {

class Controller;
class FlowBox;

/// The stickers that come with the program, by category and with a search field.
class StickerPage : public QWidget {
    Q_OBJECT
public:
    explicit StickerPage(Controller* c, QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* e) override;

private:
    class Tile;
    void filter();
    void loadPictures();

    Controller* m_c;
    QLineEdit* m_search;
    QButtonGroup* m_categories; ///< 0 is all of them
    QScrollArea* m_scroll;
    FlowBox* m_grid;
    QLabel* m_nothing;
    QList<Tile*> m_tiles;
    QList<QLabel*> m_headings; ///< one per category
    bool m_picturesRequested = false;
};

} // namespace fw
