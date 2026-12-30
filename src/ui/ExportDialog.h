#pragma once

#include "export/Exporter.h"

#include <QDialog>
#include <QElapsedTimer>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QStackedWidget;

namespace fw {

/// Settings, progress and result of one export, in one dialog.
class ExportDialog : public QDialog {
    Q_OBJECT
public:
    ExportDialog(std::shared_ptr<const Project> project, const QString& suggestedPath, QWidget* parent = nullptr);

protected:
    void reject() override;

private:
    [[nodiscard]] ExportSettings settings() const;
    [[nodiscard]] QString captionsPath() const; ///< next to the video; empty if they are not wanted
    void updateEstimate();
    void begin();
    void showResult(bool ok, const QString& title, const QString& html);

    std::shared_ptr<const Project> m_project;
    Exporter m_exporter;
    QStackedWidget* m_pages;
    QLineEdit* m_path;
    QComboBox *m_resolution, *m_fps, *m_quality, *m_encoder;
    QCheckBox* m_captions; ///< hidden if there are none
    QLabel* m_estimate;
    QPushButton* m_start;
    QProgressBar* m_bar;
    QLabel *m_percent, *m_detail, *m_encoderLabel;
    QPushButton* m_cancel;
    QLabel *m_resultIcon, *m_resultTitle, *m_resultText;
    QPushButton *m_reveal, *m_play, *m_again;
    QElapsedTimer m_clock;
};

} // namespace fw
