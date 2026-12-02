#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>

#include "SystemInfoProvider.h"

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("NovaOS"));
    app.setApplicationName(QStringLiteral("nova-settings"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));

    nova::settings::SystemInfoProvider sysInfo;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("systemInfo"), &sysInfo);

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("Nova.Settings"), QStringLiteral("Main"));

    return app.exec();
}
