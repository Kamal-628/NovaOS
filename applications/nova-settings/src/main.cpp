#include <QQmlContext>

#include "BluetoothBackend.h"
#include "NetworkManagerBackend.h"
#include "PolkitHelper.h"
#include "SystemBackend.h"
#include "SystemInfoProvider.h"
#include "nova/appkit/NovaApplication.h"

int main(int argc, char* argv[]) {
    nova::appkit::NovaApplication app(argc, argv,
                                      QStringLiteral("nova-settings"),
                                      QStringLiteral("Nova System Settings"));

    nova::settings::SystemInfoProvider sysInfo;
    nova::settings::SystemBackend sysBackend;
    nova::settings::PolkitHelper polkitHelper;
    nova::settings::NetworkManagerBackend networkBackend(QDBusConnection::systemBus(), &polkitHelper);
    nova::settings::BluetoothBackend bluetoothBackend(QDBusConnection::systemBus());

    app.engine().rootContext()->setContextProperty(QStringLiteral("systemInfo"), &sysInfo);
    app.engine().rootContext()->setContextProperty(QStringLiteral("systemBackend"), &sysBackend);
    app.engine().rootContext()->setContextProperty(QStringLiteral("polkitHelper"), &polkitHelper);
    app.engine().rootContext()->setContextProperty(QStringLiteral("networkBackend"), &networkBackend);
    app.engine().rootContext()->setContextProperty(QStringLiteral("bluetoothBackend"), &bluetoothBackend);

    return app.runModule(QStringLiteral("Nova.Settings"), QStringLiteral("Main"));
}
