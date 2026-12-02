#include <QDBusConnection>
#include <QQmlContext>

#include "BluetoothBackend.h"
#include "NetworkManagerBackend.h"
#include "PolkitHelper.h"
#include "SettingsNavigator.h"
#include "SystemBackend.h"
#include "SystemInfoProvider.h"
#include "nova/appkit/NovaApplication.h"

int main(int argc, char* argv[]) {
    nova::appkit::NovaApplication app(argc, argv,
                                      QStringLiteral("nova-settings"),
                                      QStringLiteral("Nova System Settings"));

    nova::settings::SettingsNavigator navigator;
    for (int i = 1; i + 1 < argc; ++i) {
        if (QString::fromLocal8Bit(argv[i]) == QLatin1String("--page")) {
            navigator.openPage(QString::fromLocal8Bit(argv[i + 1]));
            break;
        }
    }

    nova::settings::SystemInfoProvider sysInfo;
    nova::settings::SystemBackend sysBackend;
    nova::settings::PolkitHelper polkitHelper;
    nova::settings::NetworkManagerBackend networkBackend(QDBusConnection::systemBus(), &polkitHelper);
    nova::settings::BluetoothBackend bluetoothBackend(QDBusConnection::systemBus());

    app.wallpaperController().updateKnownMonitors(sysInfo.displayModel()->toVariantList());
    QObject::connect(sysInfo.displayModel(),
                     &nova::compositor::DisplayModel::displaysChanged,
                     &app.wallpaperController(),
                     [&sysInfo, &app]() {
                         app.wallpaperController().updateKnownMonitors(
                             sysInfo.displayModel()->toVariantList());
                     });

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.registerService(QStringLiteral("org.novaos.Settings1"));
        bus.registerObject(QStringLiteral("/Settings"),
                           &navigator,
                           QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAllInvokables);
    }

    app.engine().rootContext()->setContextProperty(QStringLiteral("settingsNavigator"), &navigator);
    app.engine().rootContext()->setContextProperty(QStringLiteral("systemInfo"), &sysInfo);
    app.engine().rootContext()->setContextProperty(QStringLiteral("systemBackend"), &sysBackend);
    app.engine().rootContext()->setContextProperty(QStringLiteral("polkitHelper"), &polkitHelper);
    app.engine().rootContext()->setContextProperty(QStringLiteral("networkBackend"), &networkBackend);
    app.engine().rootContext()->setContextProperty(QStringLiteral("bluetoothBackend"), &bluetoothBackend);

    return app.runModule(QStringLiteral("Nova.Settings"), QStringLiteral("Main"));
}
