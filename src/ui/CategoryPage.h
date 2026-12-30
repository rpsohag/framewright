#pragma once

#include <QList>
#include <QSize>
#include <QWidget>

class QButtonGroup;
class QLabel;
class QLineEdit;
class QScrollArea;
class QVBoxLayout;

namespace fw {

class FlowBox;
class PresetTile;

/// Tiles by category, with a search field and a button for each category.
class CategoryPage : public QWidget {
protected:
    struct Item {
        QString name;
        QString category;
        QString keywords;
        PresetTile* tile = nullptr;
    };
    struct Texts {
        QString id;      ///< begins the object names
        QString search;  ///< in the empty search field
        QString hint;
        QString nothing; ///< when the search finds nothing
        QSize cell{84, 92}; ///< of a tile; it gets wider to fill the line
    };
    explicit CategoryPage(QWidget* parent) : QWidget(parent) {}
    /// Items of a category must be together.
    void build(const Texts& texts, const QList<Item>& items, const QList<QWidget*>& above = {});

private:
    void filter();

    QLineEdit* m_search = nullptr;
    QButtonGroup* m_categories = nullptr; ///< 0 is all of them
    QScrollArea* m_scroll = nullptr;
    FlowBox* m_grid = nullptr;
    QLabel* m_nothing = nullptr;
    QStringList m_categoryNames;
    QList<Item> m_items;
    QList<QLabel*> m_headings; ///< one per category
};

} // namespace fw
