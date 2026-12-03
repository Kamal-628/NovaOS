#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QProcess>
#include <QString>

#include "nova/appkit/NovaPolkitHelper.h"

namespace nova::security {

class SecurityService;

/**
 * @brief D-Bus `org.novaos.Security1` adaptor backed by Rust `nova-securityd`,
 *        live system `org.fedoraproject.FirewallD1`, session XDG portal, and
 *        `nova::appkit::PolkitHelper`.
 */
class SecurityDbusAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.novaos.Security1")

public:
    explicit SecurityDbusAdaptor(SecurityService* parent);

public slots:
    QString GetAssessmentJson();
    QString PrepareSecurityAction(const QString& actionId, const QDBusMessage& message);

signals:
    void AssessmentUpdated(const QString& json);

private:
    SecurityService* m_service = nullptr;
};

class SecurityService : public QObject {
    Q_OBJECT

public:
    explicit SecurityService(const QDBusConnection& serviceBus = QDBusConnection::sessionBus(),
                             const QDBusConnection& systemBus = QDBusConnection::systemBus(),
                             QString securitydExecutable = QString(),
                             QObject* parent = nullptr);
    ~SecurityService() override;

    bool startService(const QString& serviceName = QStringLiteral("org.novaos.Security1"));
    void stopService();

    QString collectAssessmentJson();
    QString prepareSecurityAction(const QString& actionId,
                                  QString& errorNameOut,
                                  QString& errorMsgOut,
                                  const QString& callerBusName = QString());
    void setWorkerTimeoutMs(int timeoutMs);

    QDBusConnection serviceBus() const { return m_serviceBus; }
    nova::appkit::PolkitHelper* polkitHelper() { return &m_polkit; }

private:
    QString resolveSecuritydBinary() const;
    bool ensureInteractiveWorker();
    void restartInteractiveWorker();
    void enrichAssessmentJson(QString& json);

    QDBusConnection m_serviceBus;
    QDBusConnection m_systemBus;
    QString m_securitydExecutable;
    QString m_serviceName;
    bool m_registered = false;
    int m_workerTimeoutMs = 10000;
    nova::appkit::PolkitHelper m_polkit;
    SecurityDbusAdaptor* m_adaptor = nullptr;
    QProcess m_workerProc;
};

}  // namespace nova::security
