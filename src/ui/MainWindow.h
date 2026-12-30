#pragma once

#include "ui/Controller.h"

#include <QMainWindow>
#include <QPointer>

class QLabel;
class QLineEdit;
class QMenu;
class QPushButton;
class QSplitter;

namespace fw {

class Banner;
class Inspector;
class PlayerWindow;
class PreviewPanel;
class TimelinePanel;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    bool openProject(const QString& path);
    /// Offers to restore work left behind by a crash.
    void offerRecovery();
    [[nodiscard]] Controller& controller() { return m_c; }
    [[nodiscard]] TimelinePanel* timeline() const { return m_timeline; }

protected:
    void closeEvent(QCloseEvent* e) override;
    void changeEvent(QEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    void createMenus();
    void createLayout();
    void newProject();
    bool save();
    bool saveAs();
    /// False if the user chose to stay with the unsaved project.
    bool confirmDiscard();
    void importDialog();
    void exportDialog();
    void exportCaptions();
    void refreshTitle();
    void refreshRecents();
    void openPlayer(bool fullScreen);
    void showShortcuts();
    void showAbout();

    Controller m_c;
    QAction *m_new, *m_open, *m_save, *m_saveAs, *m_import, *m_export;
    QMenu* m_recentMenu;
    QLineEdit* m_name;
    QLabel* m_state;
    Banner* m_banner;
    PreviewPanel* m_preview;
    QPointer<PlayerWindow> m_player; ///< null unless open
    Inspector* m_inspector;
    TimelinePanel* m_timeline;
    QSplitter *m_columns, *m_rows;
};

} // namespace fw
