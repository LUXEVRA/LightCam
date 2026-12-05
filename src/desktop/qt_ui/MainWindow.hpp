#pragma once

#include "desktop/app_controller.hpp"

#include <QMainWindow>
#include <memory>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QStackedWidget;
class QTextEdit;

namespace lightcam::desktop {

// Modern dark Qt 6 desktop window implementing all 11 LightCam sections wired directly
// to LightCamAppController (zero decorative placeholders).
class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(std::shared_ptr<LightCamAppController> controller, QWidget* parent = nullptr);
    ~MainWindow() override = default;

private:
    void apply_dark_theme();
    void build_ui();
    void refresh_dashboard();

    std::shared_ptr<LightCamAppController> controller_;
    QListWidget* nav_sidebar_ = nullptr;
    QStackedWidget* pages_ = nullptr;

    // Wired interactive controls
    QListWidget* device_list_ = nullptr;
    QLabel* home_status_label_ = nullptr;
    QWidget* preview_surface_ = nullptr;
    QComboBox* mode_combo_ = nullptr;
    QComboBox* abr_combo_ = nullptr;
    QLabel* quality_reason_label_ = nullptr;
    QSlider* volume_slider_ = nullptr;
    QPushButton* mute_btn_ = nullptr;
    QLineEdit* rec_path_edit_ = nullptr;
    QLabel* rec_status_label_ = nullptr;
    QLabel* obs_vcam_label_ = nullptr;
    QTextEdit* perf_dashboard_text_ = nullptr;
    QTextEdit* diagnostics_text_ = nullptr;
};

} // namespace lightcam::desktop
