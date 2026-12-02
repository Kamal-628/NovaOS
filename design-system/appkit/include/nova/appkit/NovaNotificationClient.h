#pragma once

#include <QObject>
#include <QString>

namespace nova::appkit {

/**
 * @brief Sends desktop notifications over `org.freedesktop.Notifications`,
 *        recording a local history fallback when D-Bus is unavailable.
 */
class NovaNotificationClient : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool dbusConnected READ isDBusConnected CONSTANT)
    Q_PROPERTY(QString lastNotificationSummary READ lastNotificationSummary NOTIFY notificationSent)

public:
    explicit NovaNotificationClient(const QString& appName = QStringLiteral("Nova OS"),
                                    QObject* parent = nullptr);

    bool isDBusConnected() const;
    QString lastNotificationSummary() const noexcept;

    Q_INVOKABLE bool sendNotification(const QString& summary,
                                      const QString& body = QString(),
                                      const QString& iconName = QStringLiteral("dialog-information"),
                                      int expireTimeoutMs = 4500);

signals:
    void notificationSent(const QString& summary, const QString& body, bool deliveredViaDBus);

private:
    QString m_appName;
    QString m_lastSummary;
};

}  // namespace nova::appkit
