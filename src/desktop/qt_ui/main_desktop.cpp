#include "desktop/app_controller.hpp"
#include "desktop/qt_ui/MainWindow.hpp"
#include "transport/platform_adb_backend.hpp"
#include "transport/wireless_transport.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QStringList>
#include <iostream>
#include <memory>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName("LightCam");
    QCoreApplication::setOrganizationName("LightCam");
    QCoreApplication::setApplicationVersion("1.0.0-rc2");

    const QStringList args = QCoreApplication::arguments();
    if (args.contains("--version")) {
        std::cout << "LightCamDesktop " << QCoreApplication::applicationVersion().toStdString() << "\n";
        return 0;
    }

    auto adb_runner = std::make_shared<lightcam::transport::PlatformAdbProcessRunner>();
    auto adb_socket = std::make_shared<lightcam::transport::PlatformLoopbackSocket>();
    auto tls_provider = std::make_shared<lightcam::transport::UnlinkedTlsProvider>();

    auto controller = std::make_shared<lightcam::desktop::LightCamAppController>(
        std::move(adb_runner),
        std::move(adb_socket),
        std::move(tls_provider)
    );

    lightcam::desktop::MainWindow window(controller);
    if (args.contains("--smoke-test")) {
        window.show();
        QCoreApplication::processEvents();
        window.close();
        std::cout << "[PASS] LightCamDesktop " << QCoreApplication::applicationVersion().toStdString()
                  << " deployment smoke test succeeded.\n";
        return 0;
    }

    window.show();
    return app.exec();
}
