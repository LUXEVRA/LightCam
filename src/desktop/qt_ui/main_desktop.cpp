#include "desktop/app_controller.hpp"
#include "desktop/qt_ui/MainWindow.hpp"
#include "transport/platform_adb_backend.hpp"
#include "transport/wireless_transport.hpp"

#include <QApplication>
#include <memory>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);

    auto adb_runner = std::make_shared<lightcam::transport::PlatformAdbProcessRunner>();
    auto adb_socket = std::make_shared<lightcam::transport::PlatformLoopbackSocket>();
    auto tls_provider = std::make_shared<lightcam::transport::UnlinkedTlsProvider>();

    auto controller = std::make_shared<lightcam::desktop::LightCamAppController>(
        std::move(adb_runner),
        std::move(adb_socket),
        std::move(tls_provider)
    );

    lightcam::desktop::MainWindow window(controller);
    window.show();
    return app.exec();
}
