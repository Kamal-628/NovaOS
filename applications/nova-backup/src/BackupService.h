#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QString>
#include <QStringList>

#include "nova/appkit/NovaNotificationClient.h"
#include "nova/appkit/NovaPolkitHelper.h"
#include "nova/appkit/NovaPreferences.h"

namespace nova::backup {

class BackupService;

/**
 * @brief D-Bus `org.novaos.Backup1` adaptor backed by Rust `nova-backupd`,
 *        Polkit for privileged paths/policies, and desktop notifications.
 */
class BackupDbusAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.novaos.Backup1")

public:
    explicit BackupDbusAdaptor(BackupService* parent);

public slots:
    QString GetDashboardJson(const QString& destDir, const QDBusMessage& message);
    QString StartBackup(const QString& destDir,
                        const QStringList& sources,
                        const QString& mode,
                        const QString& passphrase,
                        const QDBusMessage& message);
    QString VerifyBackup(const QString& destDir,
                         const QString& backupId,
                         const QString& passphrase,
                         const QDBusMessage& message);
    QString ListFilesJson(const QString& destDir,
                          const QString& backupId,
                          const QString& passphrase,
                          const QDBusMessage& message);
    QString PreviewRestore(const QString& destDir,
                           const QString& backupId,
                           const QString& filterRel,
                           const QString& targetDir,
                           const QString& passphrase,
                           const QDBusMessage& message);
    QString ExecuteRestore(const QString& destDir,
                           const QString& backupId,
                           const QString& filterRel,
                           const QString& targetDir,
                           const QString& passphrase,
                           bool confirmOverwrite,
                           const QDBusMessage& message);
    QString PruneBackups(const QString& destDir,
                         int keepCount,
                         const QString& passphrase,
                         const QDBusMessage& message);
    QString SaveScheduleConfig(const QString& frequency,
                               int customHours,
                               int keepCount,
                               bool autoDetect,
                               const QString& destDir,
                               const QStringList& sources,
                               bool paused,
                               const QDBusMessage& message);
    QString KeyringAction(const QString& action,
                          const QString& profileId,
                          const QString& passphrase,
                          const QDBusMessage& message);

signals:
    void BackupUpdated(const QString& json);

private:
    BackupService* m_service = nullptr;
};

class BackupService : public QObject {
    Q_OBJECT

public:
    explicit BackupService(const QDBusConnection& serviceBus = QDBusConnection::sessionBus(),
                           const QDBusConnection& systemBus = QDBusConnection::systemBus(),
                           QString backupdExecutable = QString(),
                           QObject* parent = nullptr);
    ~BackupService() override;

    bool startService(const QString& serviceName = QStringLiteral("org.novaos.Backup1"));
    void stopService();

    QString getDashboardJson(const QString& destDir,
                             QString& errorNameOut,
                             QString& errorMsgOut,
                             const QString& callerBusName = QString());
    QString runBackupOp(const QString& destDir,
                        const QStringList& sources,
                        const QString& mode,
                        const QString& passphrase,
                        QString& errorNameOut,
                        QString& errorMsgOut,
                        const QString& callerBusName = QString());
    QString verifyBackupOp(const QString& destDir,
                           const QString& backupId,
                           const QString& passphrase,
                           QString& errorNameOut,
                           QString& errorMsgOut,
                           const QString& callerBusName = QString());
    QString listFilesOp(const QString& destDir,
                        const QString& backupId,
                        const QString& passphrase,
                        QString& errorNameOut,
                        QString& errorMsgOut,
                        const QString& callerBusName = QString());
    QString previewRestoreOp(const QString& destDir,
                             const QString& backupId,
                             const QString& filterRel,
                             const QString& targetDir,
                             const QString& passphrase,
                             QString& errorNameOut,
                             QString& errorMsgOut,
                             const QString& callerBusName = QString());
    QString executeRestoreOp(const QString& destDir,
                             const QString& backupId,
                             const QString& filterRel,
                             const QString& targetDir,
                             const QString& passphrase,
                             bool confirmOverwrite,
                             QString& errorNameOut,
                             QString& errorMsgOut,
                             const QString& callerBusName = QString());
    QString pruneBackupsOp(const QString& destDir,
                           int keepCount,
                           const QString& passphrase,
                           QString& errorNameOut,
                           QString& errorMsgOut,
                           const QString& callerBusName = QString());
    QString saveScheduleOp(const QString& frequency,
                           int customHours,
                           int keepCount,
                           bool autoDetect,
                           const QString& destDir,
                           const QStringList& sources,
                           bool paused,
                           QString& errorNameOut,
                           QString& errorMsgOut,
                           const QString& callerBusName = QString());
    QString keyringActionOp(const QString& action,
                            const QString& profileId,
                            const QString& passphrase,
                            QString& errorNameOut,
                            QString& errorMsgOut,
                            const QString& callerBusName = QString());

    void setWorkerTimeoutMs(int timeoutMs);
    void setRestorePreviewTtlMs(qint64 ttlMs);
    void setRestorePreviewMaxEntries(int maxEntries);
    QDBusConnection serviceBus() const { return m_serviceBus; }
    nova::appkit::PolkitHelper* polkitHelper() { return &m_polkit; }

private:
    bool verifyUnprivilegedCaller(const QString& callerBusName,
                                  QString& errName,
                                  QString& errMsg);

private:
    QString resolveBackupdBinary() const;
    bool ensureInteractiveWorker();
    void restartInteractiveWorker();
    QByteArray queryWorkerJson(const QByteArray& jsonLine, bool& timedOutOrFailed);
    bool checkPrivilegedPathPolkit(const QString& path,
                                   const QString& actionId,
                                   QString& errName,
                                   QString& errMsg,
                                   const QString& callerBusName = QString());
    void recordAuditEvent(const QString& event);
    void enrichDashboard(QString& json);

    struct RestorePreviewEntry {
        QString token;
        qint64 issuedMs = 0;
    };

    QDBusConnection m_serviceBus;
    QDBusConnection m_systemBus;
    QString m_backupdExecutable;
    QString m_serviceName;
    bool m_registered = false;
    int m_workerTimeoutMs = 15000;
    qint64 m_restorePreviewTtlMs = 300000;
    int m_restorePreviewMaxEntries = 64;
    QElapsedTimer m_previewClock;
    QStringList m_auditTrail;
    QHash<QString, RestorePreviewEntry> m_restorePreviewTokens;
    QStringList m_restorePreviewOrder;
    QSet<QString> m_requiresFreshPreviewKeys;
    nova::appkit::PolkitHelper m_polkit;
    nova::appkit::NovaNotificationClient m_notifier;
    nova::appkit::NovaPreferences m_prefs;
    BackupDbusAdaptor* m_adaptor = nullptr;
    QProcess m_workerProc;
};

}  // namespace nova::backup
