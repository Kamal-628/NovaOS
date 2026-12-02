#pragma once

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QString>

#include "nova/appkit/NovaNotificationClient.h"
#include "nova/appkit/NovaPreferences.h"

namespace nova::appkit {

/**
 * @brief Standardizes Nova OS application lifecycle, preferences, notifications,
 *        and QML module loading.
 */
class NovaApplication {
public:
    NovaApplication(int& argc,
                    char** argv,
                    const QString& appId,
                    const QString& displayName,
                    const QString& version = QStringLiteral("0.2.0"));

    QGuiApplication& guiApp() noexcept;
    QQmlApplicationEngine& engine() noexcept;
    NovaPreferences& preferences() noexcept;
    NovaNotificationClient& notifications() noexcept;
    bool isCompositorDecorated() const noexcept;

    int runModule(const QString& uri, const QString& typeName);

private:
    QGuiApplication m_app;
    NovaPreferences m_preferences;
    NovaNotificationClient m_notifications;
    QQmlApplicationEngine m_engine;
    bool m_compositorDecorated = false;
};

}  // namespace nova::appkit
