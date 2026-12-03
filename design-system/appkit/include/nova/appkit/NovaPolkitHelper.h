#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>

#include <functional>

namespace nova::appkit {

/**
 * @brief Client for `org.freedesktop.PolicyKit1.Authority` verifying caller process
 *        identity (PID, UID, and kernel start-time) and enforcing fail-closed Polkit
 *        authorization without running GUIs as root or bypassing SELinux.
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
        ServiceUnavailable,
        CallerIdentityInvalid
    };
    Q_ENUM(AuthResult)

    using ProcessInfoResolver = std::function<bool(
        quint32 pid, quint32& realUidOut, quint64& startTimeOut, QString& errorOut)>;
    using BusPeerResolver = std::function<bool(const QDBusConnection& bus,
                                               const QString& serviceName,
                                               quint32& pidOut,
                                               quint32& uidOut,
                                               QString& errorOut)>;

    explicit PolkitHelper(const QDBusConnection& bus = QDBusConnection::systemBus(),
                          QObject* parent = nullptr);

    bool isPolkitAvailable() const noexcept { return m_available; }
    QString statusSummary() const noexcept { return m_statusSummary; }
    QString lastAuthError() const noexcept { return m_lastAuthError; }

    Q_INVOKABLE void refreshStatus();

    /**
     * @brief Authorizes an action for the current process itself (`unix-process` subject).
     */
    AuthResult checkAction(const QString& actionId, bool allowUserInteraction = true);

    /**
     * @brief Verifies the caller D-Bus peer on @p callerBus (PID, UID, and start-time)
     *        and checks @p actionId against Polkit using a verified `unix-process` subject.
     *        Never passes session-bus names as `system-bus-name`. Fails closed on any
     *        missing, invalid, or mismatched caller identity.
     */
    AuthResult checkCallerAction(const QString& actionId,
                                 const QDBusConnection& callerBus,
                                 const QString& callerBusName,
                                 bool allowUserInteraction = true);

    /**
     * @brief Resolves and cross-checks caller PID, UID, and kernel start-time on @p callerBus.
     */
    bool verifyCallerIdentity(const QDBusConnection& callerBus,
                              const QString& callerBusName,
                              quint32* pidOut = nullptr,
                              quint32* uidOut = nullptr,
                              quint64* startTimeOut = nullptr,
                              QString* errorOut = nullptr);

    void setProcessInfoResolver(ProcessInfoResolver resolver);
    void setBusPeerResolver(BusPeerResolver resolver);

signals:
    void statusChanged();

private:
    AuthResult authorizeUnixProcessSubject(const QString& actionId,
                                           quint32 pid,
                                           quint64 startTime,
                                           quint32 uid,
                                           bool allowUserInteraction);

    QDBusConnection m_bus;
    bool m_available = false;
    QString m_statusSummary;
    QString m_lastAuthError;
    ProcessInfoResolver m_processResolver;
    BusPeerResolver m_busPeerResolver;
};

}  // namespace nova::appkit
