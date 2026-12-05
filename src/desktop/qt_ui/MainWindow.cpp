#include "MainWindow.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QStackedWidget>
#include <QTextEdit>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

namespace lightcam::desktop {

MainWindow::MainWindow(std::shared_ptr<LightCamAppController> controller, QWidget* parent)
    : QMainWindow(parent),
      controller_(std::move(controller)) {
    setWindowTitle("LightCam — High-Quality Android Screen Mirroring & Creator Studio");
    resize(1280, 760);
    apply_dark_theme();
    build_ui();

    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &MainWindow::refresh_dashboard);
    timer->start(1000);
    refresh_dashboard();
}

void MainWindow::apply_dark_theme() {
    setStyleSheet(R"(
        QMainWindow, QWidget { background-color: #111318; color: #E8ECF1; font-family: 'Segoe UI', sans-serif; font-size: 13px; }
        QListWidget { background-color: #181B22; border: 1px solid #262B36; border-radius: 6px; padding: 6px; }
        QListWidget::item { padding: 10px 12px; border-radius: 5px; }
        QListWidget::item:selected { background-color: #2563EB; color: #FFFFFF; font-weight: 600; }
        QPushButton { background-color: #2563EB; color: #FFFFFF; border: none; border-radius: 6px; padding: 8px 16px; font-weight: 600; }
        QPushButton:hover { background-color: #1D4ED8; }
        QComboBox, QLineEdit, QTextEdit { background-color: #1C2029; border: 1px solid #2F3645; border-radius: 6px; padding: 6px; color: #E8ECF1; }
    )");
}

void MainWindow::build_ui() {
    auto* central = new QWidget(this);
    auto* root = new QHBoxLayout(central);

    nav_sidebar_ = new QListWidget(central);
    nav_sidebar_->setFixedWidth(220);
    nav_sidebar_->addItems({
        "Home", "Device Manager", "Live Screen Mirroring", "Video Quality",
        "Audio Settings", "Recording Studio", "OBS Integration", "Performance Dashboard",
        "Wireless Connections", "Advanced Settings", "Diagnostics"
    });

    pages_ = new QStackedWidget(central);

    // 1. Home
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        auto* title = new QLabel("<h2>LightCam Studio</h2><p>Hardware-aware Android-to-Windows mirroring (1080p / 1440p QHD / 4K UHD — no artificial 1080p cap).</p>");
        home_status_label_ = new QLabel("Status: Idle");
        l->addWidget(title);
        l->addWidget(home_status_label_);
        l->addStretch();
        pages_->addWidget(p);
    }

    // 2. Device Manager
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        device_list_ = new QListWidget();
        auto* row = new QHBoxLayout();
        auto* refresh_btn = new QPushButton("Scan ADB Devices");
        auto* connect_btn = new QPushButton("Connect Selected");
        auto* disconnect_btn = new QPushButton("Disconnect");
        connect(refresh_btn, &QPushButton::clicked, this, [this]() {
            device_list_->clear();
            for (const auto& d : controller_->refresh_usb_devices()) {
                device_list_->addItem(QString::fromStdString(d.id + " [" + transport::to_string(d.auth_state) + "] " + d.display_name));
            }
        });
        connect(connect_btn, &QPushButton::clicked, this, [this]() {
            if (auto* item = device_list_->currentItem()) {
                const std::string serial = item->text().section(' ', 0, 0).toStdString();
                const auto st = controller_->connect_usb_device(serial);
                home_status_label_->setText(QString::fromStdString(st.message));
                refresh_dashboard();
            }
        });
        connect(disconnect_btn, &QPushButton::clicked, this, [this]() {
            controller_->disconnect_active_session();
            refresh_dashboard();
        });
        row->addWidget(refresh_btn);
        row->addWidget(connect_btn);
        row->addWidget(disconnect_btn);
        l->addWidget(new QLabel("<h3>Connected Android Devices (USB ADB)</h3>"));
        l->addWidget(device_list_);
        l->addLayout(row);
        pages_->addWidget(p);
    }

    // 3. Live Screen Mirroring
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        preview_surface_ = new QWidget();
        preview_surface_->setAttribute(Qt::WA_NativeWindow);
        preview_surface_->setStyleSheet("background-color: #050608; border: 1px solid #2F3645;");
        auto* fs_btn = new QPushButton("Toggle Fullscreen Preview");
        connect(fs_btn, &QPushButton::clicked, this, [this]() {
            isFullScreen() ? showNormal() : showFullScreen();
        });
        l->addWidget(preview_surface_, 1);
        l->addWidget(fs_btn);
        pages_->addWidget(p);
    }

    // 4. Video Quality
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        mode_combo_ = new QComboBox();
        mode_combo_->addItems({"AUTO QUALITY", "AUTO PERFORMANCE", "ULTRA QUALITY", "LOW LATENCY", "CUSTOM"});
        abr_combo_ = new QComboBox();
        abr_combo_->addItems({"Quality First", "Balanced", "Smoothness First", "Manual"});
        quality_reason_label_ = new QLabel("Evaluate capabilities to view quality decision rationale.");
        quality_reason_label_->setWordWrap(true);
        connect(mode_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            controller_->set_optimization_mode(static_cast<quality::OptimizationMode>(idx));
            refresh_dashboard();
        });
        connect(abr_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
            controller_->set_abr_policy(static_cast<quality::AbrPolicy>(idx));
            refresh_dashboard();
        });
        l->addWidget(new QLabel("<h3>Video Quality & Intelligent Quality Engine</h3>"));
        l->addWidget(new QLabel("Optimization Mode:"));
        l->addWidget(mode_combo_);
        l->addWidget(new QLabel("Adaptive Bitrate Policy:"));
        l->addWidget(abr_combo_);
        l->addWidget(quality_reason_label_);
        l->addStretch();
        pages_->addWidget(p);
    }

    // 5. Audio Settings
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        volume_slider_ = new QSlider(Qt::Horizontal);
        volume_slider_->setRange(0, 100);
        volume_slider_->setValue(100);
        mute_btn_ = new QPushButton("Mute Audio");
        connect(volume_slider_, &QSlider::valueChanged, this, [this](int v) {
            controller_->set_audio_volume(static_cast<float>(v) / 100.0f);
        });
        connect(mute_btn_, &QPushButton::clicked, this, [this]() {
            const bool next = !controller_->is_audio_muted();
            controller_->set_audio_muted(next);
            mute_btn_->setText(next ? "Unmute Audio" : "Mute Audio");
            refresh_dashboard();
        });
        l->addWidget(new QLabel("<h3>Audio Routing & WASAPI Playback</h3>"));
        l->addWidget(new QLabel("Output Volume:"));
        l->addWidget(volume_slider_);
        l->addWidget(mute_btn_);
        l->addStretch();
        pages_->addWidget(p);
    }

    // 6. Recording Studio
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        rec_path_edit_ = new QLineEdit("lightcam_capture.mkv");
        rec_status_label_ = new QLabel("Recording: Idle (Matroska Stream-Copy Passthrough)");
        auto* start_rec = new QPushButton("Start MKV Recording");
        auto* stop_rec = new QPushButton("Stop & Verify Integrity");
        connect(start_rec, &QPushButton::clicked, this, [this]() {
            const auto st = controller_->start_mkv_recording(rec_path_edit_->text().toStdString(), 1920, 1080);
            rec_status_label_->setText(QString::fromStdString(st.message));
            refresh_dashboard();
        });
        connect(stop_rec, &QPushButton::clicked, this, [this]() {
            const auto rep = controller_->stop_recording();
            rec_status_label_->setText(QString::fromStdString(recording::to_string(rep.status) + ": " + rep.summary));
            refresh_dashboard();
        });
        l->addWidget(new QLabel("<h3>Recording Studio (Independent Passthrough Branch)</h3>"));
        l->addWidget(rec_path_edit_);
        l->addWidget(start_rec);
        l->addWidget(stop_rec);
        l->addWidget(rec_status_label_);
        l->addStretch();
        pages_->addWidget(p);
    }

    // 7. OBS Integration
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        obs_vcam_label_ = new QLabel(QString::fromStdString(controller_->virtual_camera_status().detail));
        obs_vcam_label_->setWordWrap(true);
        auto* ss_btn = new QPushButton("Capture Test Screenshot (BMP)");
        connect(ss_btn, &QPushButton::clicked, this, [this]() {
            std::vector<uint8_t> rgb(64 * 64 * 3, 40);
            const bool ok = controller_->capture_screenshot_bmp("lightcam_screenshot.bmp", 64, 64, rgb.data());
            obs_vcam_label_->setText(ok ? "Saved lightcam_screenshot.bmp" : "Screenshot write failed");
        });
        l->addWidget(new QLabel("<h3>OBS Studio Integration & Creator Tools</h3>"));
        l->addWidget(new QLabel("Recommended V1 Workflow: OBS Window Capture targeting 'LightCam Preview'."));
        l->addWidget(obs_vcam_label_);
        l->addWidget(ss_btn);
        l->addStretch();
        pages_->addWidget(p);
    }

    // 8. Performance Dashboard
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        perf_dashboard_text_ = new QTextEdit();
        perf_dashboard_text_->setReadOnly(true);
        l->addWidget(new QLabel("<h3>Real-Time Performance Dashboard (Requested vs. Actual)</h3>"));
        l->addWidget(perf_dashboard_text_);
        pages_->addWidget(p);
    }

    // 9. Wireless Connections
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        l->addWidget(new QLabel("<h3>Wireless LAN Connections (Authenticated TLS + OOB SHA-256 Pinning)</h3>"));
        l->addWidget(new QLabel("Public network interfaces disabled by default. Pair only over trusted local LAN."));
        l->addStretch();
        pages_->addWidget(p);
    }

    // 10. Advanced Settings
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        l->addWidget(new QLabel("<h3>Advanced Settings</h3>"));
        auto* aoa_chk = new QCheckBox("Enable Experimental AOA USB Transport (Disabled by Default — Never Replaces Drivers)");
        aoa_chk->setChecked(false);
        l->addWidget(aoa_chk);
        l->addStretch();
        pages_->addWidget(p);
    }

    // 11. Diagnostics
    {
        auto* p = new QWidget();
        auto* l = new QVBoxLayout(p);
        diagnostics_text_ = new QTextEdit();
        diagnostics_text_->setReadOnly(true);
        auto* exp_btn = new QPushButton("Refresh Redacted Diagnostics");
        connect(exp_btn, &QPushButton::clicked, this, [this]() {
            diagnostics_text_->setPlainText(QString::fromStdString(controller_->export_redacted_diagnostics_summary()));
        });
        l->addWidget(new QLabel("<h3>Diagnostics & Redacted Support Export</h3>"));
        l->addWidget(exp_btn);
        l->addWidget(diagnostics_text_);
        pages_->addWidget(p);
    }

    connect(nav_sidebar_, &QListWidget::currentRowChanged, pages_, &QStackedWidget::setCurrentIndex);
    nav_sidebar_->setCurrentRow(0);

    root->addWidget(nav_sidebar_);
    root->addWidget(pages_, 1);
    setCentralWidget(central);
}

void MainWindow::refresh_dashboard() {
    const auto vm = controller_->dashboard_snapshot();
    home_status_label_->setText(QString::fromStdString("Session: " + vm.session_state + " | Device: " + vm.active_device));
    quality_reason_label_->setText(QString::fromStdString(vm.quality_explanation));
    perf_dashboard_text_->setPlainText(QString::fromStdString(controller_->export_redacted_diagnostics_summary()));
    diagnostics_text_->setPlainText(QString::fromStdString(controller_->export_redacted_diagnostics_summary()));
}

} // namespace lightcam::desktop
