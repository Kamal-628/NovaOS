#include "nova/appkit/NovaApplication.h"

#include "nova/designsystem/NovaTheme.h"

#include <QCoreApplication>
#include <QQmlContext>

namespace nova::appkit {

NovaApplication::NovaApplication(int& argc,
                                 char** argv,
                                 const QString& appId,
                                 const QString& displayName,
                                 const QString& version)
    : m_app(argc, argv),
      m_preferences(appId),
      m_notifications(displayName),
      m_themeController(nova::designsystem::NovaTheme::instance(), true),
      m_wallpaperController(false) {
    m_app.setOrganizationName(QStringLiteral("NovaOS"));
    m_app.setOrganizationDomain(QStringLiteral("novaos.org"));
    m_app.setApplicationName(appId);
    m_app.setApplicationDisplayName(displayName);
    m_app.setApplicationVersion(version);

    m_compositorDecorated =
        qEnvironmentVariableIntValue("NOVA_COMPOSITOR_DECORATED") == 1 ||
        qEnvironmentVariable("WAYLAND_DISPLAY").startsWith(QLatin1String("nova-"));

    m_engine.rootContext()->setContextProperty(QStringLiteral("novaPreferences"), &m_preferences);
    m_engine.rootContext()->setContextProperty(QStringLiteral("novaThemeController"), &m_themeController);
    m_engine.rootContext()->setContextProperty(QStringLiteral("novaWallpaperController"), &m_wallpaperController);
    m_engine.rootContext()->setContextProperty(QStringLiteral("novaNotifications"), &m_notifications);
    m_engine.rootContext()->setContextProperty(QStringLiteral("novaCompositorDecorated"), m_compositorDecorated);

    QObject::connect(&m_app, &QCoreApplication::aboutToQuit, &m_preferences, &NovaPreferences::sync);
    QObject::connect(&m_app, &QCoreApplication::aboutToQuit, &m_themeController, &NovaThemeController::sync);
    QObject::connect(&m_app, &QCoreApplication::aboutToQuit, &m_wallpaperController, &NovaWallpaperController::sync);
}

QGuiApplication& NovaApplication::guiApp() noexcept {
    return m_app;
}

QQmlApplicationEngine& NovaApplication::engine() noexcept {
    return m_engine;
}

NovaPreferences& NovaApplication::preferences() noexcept {
    return m_preferences;
}

NovaThemeController& NovaApplication::themeController() noexcept {
    return m_themeController;
}

NovaWallpaperController& NovaApplication::wallpaperController() noexcept {
    return m_wallpaperController;
}

NovaNotificationClient& NovaApplication::notifications() noexcept {
    return m_notifications;
}

bool NovaApplication::isCompositorDecorated() const noexcept {
    return m_compositorDecorated;
}

int NovaApplication::runModule(const QString& uri, const QString& typeName) {
    QObject::connect(
        &m_engine,
        &QQmlApplicationEngine::objectCreationFailed,
        &m_app,
        []() { QCoreApplication::exit(-1); },
        Qt::QueuedConnection);

    m_engine.loadFromModule(uri, typeName);
    return m_app.exec();
}

}  // namespace nova::appkit
