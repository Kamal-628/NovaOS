#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace nova::backup {

/**
 * @brief Unprivileged Qt6/QML async D-Bus client for `org.novaos.Backup1`.
 */
class BackupClient : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool serviceAvailable READ isServiceAvailable NOTIFY dashboardUpdated)
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(QString actionStatus READ actionStatus NOTIFY actionStatusChanged)

    Q_PROPERTY(QString cryptoSummary READ cryptoSummary NOTIFY dashboardUpdated)
    Q_PROPERTY(bool keyringAvailable READ keyringAvailable NOTIFY dashboardUpdated)
    Q_PROPERTY(QString systemdTimerState READ systemdTimerState NOTIFY dashboardUpdated)
    Q_PROPERTY(QString systemdPreview READ systemdPreview NOTIFY systemdPreviewChanged)
    Q_PROPERTY(QString lastNotification READ lastNotification NOTIFY dashboardUpdated)

    // Active destination & storage
    Q_PROPERTY(QString destPath READ destPath WRITE setDestPath NOTIFY destPathChanged)
    Q_PROPERTY(bool destConnected READ destConnected NOTIFY dashboardUpdated)
    Q_PROPERTY(bool destWritable READ destWritable NOTIFY dashboardUpdated)
    Q_PROPERTY(QString destSpaceSummary READ destSpaceSummary NOTIFY dashboardUpdated)
    Q_PROPERTY(QString destDetail READ destDetail NOTIFY dashboardUpdated)

    // Collections
    Q_PROPERTY(QVariantList destinations READ destinations NOTIFY dashboardUpdated)
    Q_PROPERTY(QVariantList backups READ backups NOTIFY dashboardUpdated)
    Q_PROPERTY(QVariantList backupFiles READ backupFiles NOTIFY filesUpdated)
    Q_PROPERTY(QString selectedBackupId READ selectedBackupId NOTIFY filesUpdated)

    // Restore Preview & Conflicts
    Q_PROPERTY(QString previewSummary READ previewSummary NOTIFY restorePreviewChanged)
    Q_PROPERTY(bool hasPendingConflict READ hasPendingConflict NOTIFY restorePreviewChanged)
    Q_PROPERTY(QStringList conflictList READ conflictList NOTIFY restorePreviewChanged)

    // Schedule Config (non-secret)
    Q_PROPERTY(QString scheduleFrequency READ scheduleFrequency NOTIFY dashboardUpdated)
    Q_PROPERTY(int scheduleKeepCount READ scheduleKeepCount NOTIFY dashboardUpdated)
    Q_PROPERTY(bool scheduleAutoDetect READ scheduleAutoDetect NOTIFY dashboardUpdated)
    Q_PROPERTY(bool schedulePaused READ schedulePaused NOTIFY dashboardUpdated)
    Q_PROPERTY(QStringList scheduleSources READ scheduleSources NOTIFY dashboardUpdated)

    // Polkit & Audit
    Q_PROPERTY(bool polkitAvailable READ polkitAvailable NOTIFY dashboardUpdated)
    Q_PROPERTY(QString polkitSummary READ polkitSummary NOTIFY dashboardUpdated)
    Q_PROPERTY(QStringList auditTrail READ auditTrail NOTIFY dashboardUpdated)

public:
    explicit BackupClient(const QDBusConnection& bus = QDBusConnection::sessionBus(),
                          bool autoSpawnDaemon = true,
                          QObject* parent = nullptr);
    ~BackupClient() override;

    bool isServiceAvailable() const noexcept { return m_serviceAvailable; }
    bool isBusy() const noexcept { return m_inFlight; }
    QString lastError() const noexcept { return m_lastError; }
    QString actionStatus() const noexcept { return m_actionStatus; }

    QString cryptoSummary() const noexcept { return m_cryptoSummary; }
    bool keyringAvailable() const noexcept { return m_keyringAvailable; }
    QString systemdTimerState() const noexcept { return m_systemdTimerState; }
    QString systemdPreview() const noexcept { return m_systemdPreview; }
    QString lastNotification() const noexcept { return m_lastNotification; }

    QString destPath() const noexcept { return m_destPath; }
    void setDestPath(const QString& path);
    bool destConnected() const noexcept { return m_destConnected; }
    bool destWritable() const noexcept { return m_destWritable; }
    QString destSpaceSummary() const noexcept { return m_destSpaceSummary; }
    QString destDetail() const noexcept { return m_destDetail; }

    QVariantList destinations() const noexcept { return m_destinations; }
    QVariantList backups() const noexcept { return m_backups; }
    QVariantList backupFiles() const noexcept { return m_backupFiles; }
    QString selectedBackupId() const noexcept { return m_selectedBackupId; }

    QString previewSummary() const noexcept { return m_previewSummary; }
    bool hasPendingConflict() const noexcept { return m_hasPendingConflict; }
    QStringList conflictList() const noexcept { return m_conflictList; }

    QString scheduleFrequency() const noexcept { return m_scheduleFrequency; }
    int scheduleKeepCount() const noexcept { return m_scheduleKeepCount; }
    bool scheduleAutoDetect() const noexcept { return m_scheduleAutoDetect; }
    bool schedulePaused() const noexcept { return m_schedulePaused; }
    QStringList scheduleSources() const noexcept { return m_scheduleSources; }

    bool polkitAvailable() const noexcept { return m_polkitAvailable; }
    QString polkitSummary() const noexcept { return m_polkitSummary; }
    QStringList auditTrail() const noexcept { return m_auditTrail; }

    Q_INVOKABLE void refreshNow();
    Q_INVOKABLE void startBackup(const QStringList& sources,
                                 const QString& mode,
                                 const QString& passphrase);
    Q_INVOKABLE void verifyBackup(const QString& backupId, const QString& passphrase);
    Q_INVOKABLE void loadBackupFiles(const QString& backupId, const QString& passphrase);
    Q_INVOKABLE void previewRestore(const QString& backupId,
                                    const QString& filterRel,
                                    const QString& targetDir,
                                    const QString& passphrase);
    Q_INVOKABLE void executeRestore(const QString& backupId,
                                    const QString& filterRel,
                                    const QString& targetDir,
                                    const QString& passphrase,
                                    bool confirmOverwrite);
    Q_INVOKABLE void pruneBackups(int keepCount, const QString& passphrase);
    Q_INVOKABLE void saveSchedule(const QString& frequency,
                                  int customHours,
                                  int keepCount,
                                  bool autoDetect,
                                  const QStringList& sources,
                                  bool paused);

signals:
    void dashboardUpdated();
    void busyChanged();
    void errorChanged();
    void actionStatusChanged();
    void filesUpdated();
    void restorePreviewChanged();
    void destPathChanged();
    void systemdPreviewChanged();

private:
    void ensureDaemonStarted();
    void applyDashboardJson(const QString& json);

    QDBusConnection m_bus;
    bool m_autoSpawnDaemon = true;
    QProcess m_daemonProc;
    QDBusServiceWatcher m_watcher;

    bool m_serviceAvailable = false;
    bool m_inFlight = false;
    bool m_pendingRefresh = false;
    QString m_lastError;
    QString m_actionStatus;

    QString m_cryptoSummary;
    bool m_keyringAvailable = false;
    QString m_systemdTimerState;
    QString m_systemdPreview;
    QString m_lastNotification;

    QString m_destPath;
    bool m_destConnected = false;
    bool m_destWritable = false;
    QString m_destSpaceSummary;
    QString m_destDetail;

    QVariantList m_destinations;
    QVariantList m_backups;
    QVariantList m_backupFiles;
    QString m_selectedBackupId;

    QString m_previewSummary;
    bool m_hasPendingConflict = false;
    QStringList m_conflictList;

    QString m_scheduleFrequency = QStringLiteral("Manual");
    int m_scheduleKeepCount = 5;
    bool m_scheduleAutoDetect = true;
    bool m_schedulePaused = false;
    QStringList m_scheduleSources;

    bool m_polkitAvailable = false;
    QString m_polkitSummary;
    QStringList m_auditTrail;
};

}  // namespace nova::backup
