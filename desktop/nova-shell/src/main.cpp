#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>

#include "ShellController.h"

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("NovaOS"));
    app.setApplicationName(QStringLiteral("nova-shell"));
    app.setApplicationVersion(QStringLiteral("0.2.0"));

    nova::shell::ShellController controller;

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("shellController"), &controller);

    QObject::connect(
        &engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);

    engine.loadFromModule(QStringLiteral("Nova.Shell"), QStringLiteral("Main"));

    return app.exec();
}
