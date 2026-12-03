#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include "nova/appkit/NovaPolkitHelper.h"

namespace nova::updater {

class UpdaterService;

/**
 * @brief D-Bus `org.novaos.Updater1` adaptor backed by Rust `nova-updaterd`,
 *        optional system `org.rpm.dnf.v0` (dnf5daemon-server), and Polkit.
 */
class UpdaterDbusAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.novaos.Updater1")

public:
    explicit UpdaterDbusAdaptor(UpdaterService* parent);

public slots:
    QString GetStatusJson();
    QString RefreshMetadata(const QDBusMessage& message);
    QString PlanSnapshotAction(const QString& action,
                               const QString& snapshotId,
                               const QDBusMessage& message);
    QString VerifyRpmPackage(const QString& rpmPath, const QDBusMessage& message);

signals:
    void StatusUpdated(const QString& json);

private:
    UpdaterService* m_service = nullptr;
};

class UpdaterService : public QObject {
    Q_OBJECT

public:
    explicit UpdaterService(const QDBusConnection& serviceBus = QDBusConnection::sessionBus(),
                            const QDBusConnection& systemBus = QDBusConnection::systemBus(),
                            QString updaterdExecutable = QString(),
                            QObject* parent = nullptr);
    ~UpdaterService() override;

    bool startService(const QString& serviceName = QStringLiteral("org.novaos.Updater1"));
    void stopService();

    QString collectStatusJson();
    QString refreshMetadata(QString& errorNameOut,
                            QString& errorMsgOut,
                            const QString& callerBusName = QString());
    QString planSnapshotAction(const QString& action,
                               const QString& snapshotId,
                               QString& errorNameOut,
                               QString& errorMsgOut,
                               const QString& callerBusName = QString());
    QString verifyRpmPackage(const QString& rpmPath,
                             QString& errorNameOut,
                             QString& errorMsgOut,
                             const QString& callerBusName = QString());
    void setWorkerTimeoutMs(int timeoutMs);

    QDBusConnection serviceBus() const { return m_serviceBus; }
    nova::appkit::PolkitHelper* polkitHelper() { return &m_polkit; }

private:
    QString resolveUpdaterdBinary() const;
    bool ensureInteractiveWorker();
    void restartInteractiveWorker();
    QByteArray queryWorkerLine(const QByteArray& command, bool& timedOutOrFailed);
    void enrichStatusJson(QString& json);
    void recordAuditEvent(const QString& event);

    QDBusConnection m_serviceBus;
    QDBusConnection m_systemBus;
    QString m_updaterdExecutable;
    QString m_serviceName;
    bool m_registered = false;
    int m_workerTimeoutMs = 15000;
    QStringList m_auditTrail;
    nova::appkit::PolkitHelper m_polkit;
    UpdaterDbusAdaptor* m_adaptor = nullptr;
    QProcess m_workerProc;
};

}  // namespace nova::updater
