#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>

namespace nova::settings {

/**
 * @brief Lightweight client for `org.freedesktop.PolicyKit1.Authority` that checks
 *        privilege authorization before mutating system network state, without ever
 *        running GUI processes as root or bypassing SELinux.
 */
class PolkitHelper : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool polkitAvailable READ isPolkitAvailable NOTIFY statusChanged)
    Q_PROPERTY(QString statusSummary READ statusSummary NOTIFY statusChanged)

public:
    enum class AuthResult {
        Authorized,
        NeedsAuthOrAuthorized,
        Denied,
        ServiceUnavailable
    };
    Q_ENUM(AuthResult)

    explicit PolkitHelper(const QDBusConnection& systemBus = QDBusConnection::systemBus(),
                          QObject* parent = nullptr);

    bool isPolkitAvailable() const noexcept { return m_available; }
    QString statusSummary() const noexcept { return m_statusSummary; }

    Q_INVOKABLE void refreshStatus();
    AuthResult checkAction(const QString& actionId, bool allowUserInteraction = true);

signals:
    void statusChanged();

private:
    QDBusConnection m_bus;
    bool m_available = false;
    QString m_statusSummary;
};

}  // namespace nova::settings
