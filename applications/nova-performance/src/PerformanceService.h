#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include "nova/appkit/NovaPolkitHelper.h"

namespace nova::performance {

class PerformanceService;

/**
 * @brief D-Bus `org.novaos.Performance1` adaptor backed by Rust `nova-perfd`
 *        for unprivileged telemetry and Polkit-gated profile switching.
 */
class PerformanceDbusAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.novaos.Performance1")

public:
    explicit PerformanceDbusAdaptor(PerformanceService* parent);

public slots:
    QString GetSnapshotJson();
    QStringList ListProfiles() const;
    QString SetProfile(const QString& profileName, const QDBusMessage& message);

signals:
    void SnapshotUpdated(const QString& json);
    void ProfileChanged(const QString& profileName);

private:
    PerformanceService* m_service = nullptr;
};

class PerformanceService : public QObject {
    Q_OBJECT

public:
    explicit PerformanceService(const QDBusConnection& serviceBus = QDBusConnection::sessionBus(),
                                const QDBusConnection& systemBus = QDBusConnection::systemBus(),
                                QString perfdExecutable = QString(),
                                QObject* parent = nullptr);
    ~PerformanceService() override;

    bool startService(const QString& serviceName = QStringLiteral("org.novaos.Performance1"));
    void stopService();

    QString collectSnapshotJson();
    QStringList listProfiles() const;
    QString applyProfile(const QString& profileName,
                         QString& errorNameOut,
                         QString& errorMsgOut,
                         const QString& callerBusName = QString());

    // Exposed cleanly so tests can swap custom system D-Bus power daemons
    QDBusConnection serviceBus() const { return m_serviceBus; }
    nova::appkit::PolkitHelper* polkitHelper() { return &m_polkit; }

private:
    QString resolvePerfdBinary() const;
    bool ensureInteractiveWorker();
    void restartInteractiveWorker();
    void enrichWithDbusPowerProfiles(QString& json) const;

    QDBusConnection m_serviceBus;
    QDBusConnection m_systemBus;
    QString m_perfdExecutable;
    QString m_serviceName;
    bool m_registered = false;
    nova::appkit::PolkitHelper m_polkit;
    PerformanceDbusAdaptor* m_adaptor = nullptr;
    QProcess m_workerProc;
};

}  // namespace nova::performance
