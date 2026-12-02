#include "nova/appkit/NovaNotificationClient.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QVariantMap>

namespace nova::appkit {

NovaNotificationClient::NovaNotificationClient(const QString& appName, QObject* parent)
    : QObject(parent), m_appName(appName) {}

bool NovaNotificationClient::isDBusConnected() const {
    const QDBusConnection bus = QDBusConnection::sessionBus();
    return bus.isConnected() && bus.interface() != nullptr &&
           bus.interface()->isServiceRegistered(QStringLiteral("org.freedesktop.Notifications")).value();
}

QString NovaNotificationClient::lastNotificationSummary() const noexcept {
    return m_lastSummary;
}

bool NovaNotificationClient::sendNotification(const QString& summary,
                                              const QString& body,
                                              const QString& iconName,
                                              int expireTimeoutMs) {
    m_lastSummary = summary;
    bool delivered = false;

    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        QDBusInterface iface(QStringLiteral("org.freedesktop.Notifications"),
                             QStringLiteral("/org/freedesktop/Notifications"),
                             QStringLiteral("org.freedesktop.Notifications"),
                             bus);
        if (iface.isValid()) {
            const QDBusReply<uint> reply = iface.call(
                QStringLiteral("Notify"),
                m_appName,
                static_cast<uint>(0),
                iconName,
                summary,
                body,
                QStringList{},
                QVariantMap{},
                expireTimeoutMs);
            delivered = reply.isValid();
        }
    }

    emit notificationSent(summary, body, delivered);
    return delivered;
}

}  // namespace nova::appkit
