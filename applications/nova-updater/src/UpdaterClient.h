#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace nova::updater {

/**
 * @brief Unprivileged Qt6/QML async D-Bus client for `org.novaos.Updater1`.
 */
class UpdaterClient : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool serviceAvailable READ isServiceAvailable NOTIFY statusUpdated)
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(QString actionStatus READ actionStatus NOTIFY actionStatusChanged)
    Q_PROPERTY(QString rpmVerifyStatus READ rpmVerifyStatus NOTIFY rpmVerifyStatusChanged)
    Q_PROPERTY(QString assessedAt READ assessedAt NOTIFY statusUpdated)

    // DNF5 Updates & Trust
    Q_PROPERTY(bool dnfAvailable READ dnfAvailable NOTIFY statusUpdated)
    Q_PROPERTY(QString dnf5Version READ dnf5Version NOTIFY statusUpdated)
    Q_PROPERTY(QString libdnf5Version READ libdnf5Version NOTIFY statusUpdated)
    Q_PROPERTY(QString dnfState READ dnfState NOTIFY statusUpdated)
    Q_PROPERTY(QString dnfMessage READ dnfMessage NOTIFY statusUpdated)
    Q_PROPERTY(QString metadataError READ metadataError NOTIFY statusUpdated)
    Q_PROPERTY(int totalUpdates READ totalUpdates NOTIFY statusUpdated)
    Q_PROPERTY(int securityUpdates READ securityUpdates NOTIFY statusUpdated)
    Q_PROPERTY(int trustedRepos READ trustedRepos NOTIFY statusUpdated)
    Q_PROPERTY(int untrustedRepos READ untrustedRepos NOTIFY statusUpdated)
    Q_PROPERTY(int interruptedTransactions READ interruptedTransactions NOTIFY statusUpdated)
    Q_PROPERTY(bool pendingOfflineStaged READ pendingOfflineStaged NOTIFY statusUpdated)
    Q_PROPERTY(QVariantList repos READ repos NOTIFY statusUpdated)
    Q_PROPERTY(QVariantList updates READ updates NOTIFY statusUpdated)
    Q_PROPERTY(QVariantList history READ history NOTIFY statusUpdated)
    Q_PROPERTY(QVariantList gpgKeys READ gpgKeys NOTIFY statusUpdated)

    // Btrfs Snapshots
    Q_PROPERTY(QString rootFstype READ rootFstype NOTIFY statusUpdated)
    Q_PROPERTY(bool isBtrfsRoot READ isBtrfsRoot NOTIFY statusUpdated)
    Q_PROPERTY(QString btrfsProgsVersion READ btrfsProgsVersion NOTIFY statusUpdated)
    Q_PROPERTY(bool snapperAvailable READ snapperAvailable NOTIFY statusUpdated)
    Q_PROPERTY(QString activeBootedSubvol READ activeBootedSubvol NOTIFY statusUpdated)
    Q_PROPERTY(QString layoutKind READ layoutKind NOTIFY statusUpdated)
    Q_PROPERTY(bool supportsSafeSnapshot READ supportsSafeSnapshot NOTIFY statusUpdated)
    Q_PROPERTY(QString snapshotReadinessState READ snapshotReadinessState NOTIFY statusUpdated)
    Q_PROPERTY(QString snapshotReadinessDetail READ snapshotReadinessDetail NOTIFY statusUpdated)
    Q_PROPERTY(QString rootSpaceSummary READ rootSpaceSummary NOTIFY statusUpdated)
    Q_PROPERTY(bool hasUpdateSpace READ hasUpdateSpace NOTIFY statusUpdated)
    Q_PROPERTY(QVariantList subvolumes READ subvolumes NOTIFY statusUpdated)
    Q_PROPERTY(QVariantList snapshots READ snapshots NOTIFY statusUpdated)
    Q_PROPERTY(QVariantList prunableIds READ prunableIds NOTIFY statusUpdated)

    // Rollback & Recovery
    Q_PROPERTY(QString recoveryEnvState READ recoveryEnvState NOTIFY statusUpdated)
    Q_PROPERTY(QString recoveryEnvDetail READ recoveryEnvDetail NOTIFY statusUpdated)
    Q_PROPERTY(QString bootMode READ bootMode NOTIFY statusUpdated)
    Q_PROPERTY(QString bootEntriesState READ bootEntriesState NOTIFY statusUpdated)
    Q_PROPERTY(QString bootEntriesDetail READ bootEntriesDetail NOTIFY statusUpdated)
    Q_PROPERTY(QString activeBootedSystem READ activeBootedSystem NOTIFY statusUpdated)
    Q_PROPERTY(QString rollbackStatus READ rollbackStatus NOTIFY statusUpdated)
    Q_PROPERTY(bool rollbackEligible READ rollbackEligible NOTIFY statusUpdated)
    Q_PROPERTY(qulonglong rollbackCandidateId READ rollbackCandidateId NOTIFY statusUpdated)
    Q_PROPERTY(QString rollbackExplanation READ rollbackExplanation NOTIFY statusUpdated)
    Q_PROPERTY(QStringList recoveryInstructions READ recoveryInstructions NOTIFY statusUpdated)
    Q_PROPERTY(QStringList implementedCapabilities READ implementedCapabilities NOTIFY statusUpdated)
    Q_PROPERTY(QStringList plannedCapabilities READ plannedCapabilities NOTIFY statusUpdated)

    // Polkit, DNF Daemon & Audit
    Q_PROPERTY(bool polkitAvailable READ polkitAvailable NOTIFY statusUpdated)
    Q_PROPERTY(QString polkitSummary READ polkitSummary NOTIFY statusUpdated)
    Q_PROPERTY(bool dnfDaemonAvailable READ dnfDaemonAvailable NOTIFY statusUpdated)
    Q_PROPERTY(QString dnfDaemonDetail READ dnfDaemonDetail NOTIFY statusUpdated)
    Q_PROPERTY(QStringList auditTrail READ auditTrail NOTIFY statusUpdated)

public:
    explicit UpdaterClient(const QDBusConnection& bus = QDBusConnection::sessionBus(),
                           bool autoSpawnDaemon = true,
                           QObject* parent = nullptr);
    ~UpdaterClient() override;

    bool isServiceAvailable() const noexcept { return m_serviceAvailable; }
    bool isBusy() const noexcept { return m_inFlight; }
    QString lastError() const noexcept { return m_lastError; }
    QString actionStatus() const noexcept { return m_actionStatus; }
    QString rpmVerifyStatus() const noexcept { return m_rpmVerifyStatus; }
    QString assessedAt() const noexcept { return m_assessedAt; }

    bool dnfAvailable() const noexcept { return m_dnfAvailable; }
    QString dnf5Version() const noexcept { return m_dnf5Version; }
    QString libdnf5Version() const noexcept { return m_libdnf5Version; }
    QString dnfState() const noexcept { return m_dnfState; }
    QString dnfMessage() const noexcept { return m_dnfMessage; }
    QString metadataError() const noexcept { return m_metadataError; }
    int totalUpdates() const noexcept { return m_totalUpdates; }
    int securityUpdates() const noexcept { return m_securityUpdates; }
    int trustedRepos() const noexcept { return m_trustedRepos; }
    int untrustedRepos() const noexcept { return m_untrustedRepos; }
    int interruptedTransactions() const noexcept { return m_interruptedTransactions; }
    bool pendingOfflineStaged() const noexcept { return m_pendingOfflineStaged; }
    QVariantList repos() const noexcept { return m_repos; }
    QVariantList updates() const noexcept { return m_updates; }
    QVariantList history() const noexcept { return m_history; }
    QVariantList gpgKeys() const noexcept { return m_gpgKeys; }

    QString rootFstype() const noexcept { return m_rootFstype; }
    bool isBtrfsRoot() const noexcept { return m_isBtrfsRoot; }
    QString btrfsProgsVersion() const noexcept { return m_btrfsProgsVersion; }
    bool snapperAvailable() const noexcept { return m_snapperAvailable; }
    QString activeBootedSubvol() const noexcept { return m_activeBootedSubvol; }
    QString layoutKind() const noexcept { return m_layoutKind; }
    bool supportsSafeSnapshot() const noexcept { return m_supportsSafeSnapshot; }
    QString snapshotReadinessState() const noexcept { return m_snapshotReadinessState; }
    QString snapshotReadinessDetail() const noexcept { return m_snapshotReadinessDetail; }
    QString rootSpaceSummary() const noexcept { return m_rootSpaceSummary; }
    bool hasUpdateSpace() const noexcept { return m_hasUpdateSpace; }
    QVariantList subvolumes() const noexcept { return m_subvolumes; }
    QVariantList snapshots() const noexcept { return m_snapshots; }
    QVariantList prunableIds() const noexcept { return m_prunableIds; }

    QString recoveryEnvState() const noexcept { return m_recoveryEnvState; }
    QString recoveryEnvDetail() const noexcept { return m_recoveryEnvDetail; }
    QString bootMode() const noexcept { return m_bootMode; }
    QString bootEntriesState() const noexcept { return m_bootEntriesState; }
    QString bootEntriesDetail() const noexcept { return m_bootEntriesDetail; }
    QString activeBootedSystem() const noexcept { return m_activeBootedSystem; }
    QString rollbackStatus() const noexcept { return m_rollbackStatus; }
    bool rollbackEligible() const noexcept { return m_rollbackEligible; }
    qulonglong rollbackCandidateId() const noexcept { return m_rollbackCandidateId; }
    QString rollbackExplanation() const noexcept { return m_rollbackExplanation; }
    QStringList recoveryInstructions() const noexcept { return m_recoveryInstructions; }
    QStringList implementedCapabilities() const noexcept { return m_implementedCapabilities; }
    QStringList plannedCapabilities() const noexcept { return m_plannedCapabilities; }

    bool polkitAvailable() const noexcept { return m_polkitAvailable; }
    QString polkitSummary() const noexcept { return m_polkitSummary; }
    bool dnfDaemonAvailable() const noexcept { return m_dnfDaemonAvailable; }
    QString dnfDaemonDetail() const noexcept { return m_dnfDaemonDetail; }
    QStringList auditTrail() const noexcept { return m_auditTrail; }

    Q_INVOKABLE void refreshNow();
    Q_INVOKABLE void refreshMetadataPolkit();
    Q_INVOKABLE void planSnapshotAction(const QString& action, const QString& snapshotId);
    Q_INVOKABLE void verifyRpmPackage(const QString& rpmPath);

signals:
    void statusUpdated();
    void busyChanged();
    void errorChanged();
    void actionStatusChanged();
    void rpmVerifyStatusChanged();

private:
    void ensureDaemonStarted();
    void applyStatusJson(const QString& json);

    QDBusConnection m_bus;
    bool m_autoSpawnDaemon = true;
    QProcess m_daemonProc;
    QDBusServiceWatcher m_watcher;

    bool m_serviceAvailable = false;
    bool m_inFlight = false;
    QString m_lastError;
    QString m_actionStatus;
    QString m_rpmVerifyStatus;
    QString m_assessedAt;

    bool m_dnfAvailable = false;
    QString m_dnf5Version;
    QString m_libdnf5Version;
    QString m_dnfState = QStringLiteral("Unavailable");
    QString m_dnfMessage = QStringLiteral("Waiting for update assessment");
    QString m_metadataError;
    int m_totalUpdates = 0;
    int m_securityUpdates = 0;
    int m_trustedRepos = 0;
    int m_untrustedRepos = 0;
    int m_interruptedTransactions = 0;
    bool m_pendingOfflineStaged = false;
    QVariantList m_repos;
    QVariantList m_updates;
    QVariantList m_history;
    QVariantList m_gpgKeys;

    QString m_rootFstype;
    bool m_isBtrfsRoot = false;
    QString m_btrfsProgsVersion;
    bool m_snapperAvailable = false;
    QString m_activeBootedSubvol;
    QString m_layoutKind;
    bool m_supportsSafeSnapshot = false;
    QString m_snapshotReadinessState = QStringLiteral("Unavailable");
    QString m_snapshotReadinessDetail;
    QString m_rootSpaceSummary;
    bool m_hasUpdateSpace = false;
    QVariantList m_subvolumes;
    QVariantList m_snapshots;
    QVariantList m_prunableIds;

    QString m_recoveryEnvState = QStringLiteral("Unavailable");
    QString m_recoveryEnvDetail;
    QString m_bootMode;
    QString m_bootEntriesState;
    QString m_bootEntriesDetail;
    QString m_activeBootedSystem;
    QString m_rollbackStatus = QStringLiteral("Unavailable");
    bool m_rollbackEligible = false;
    qulonglong m_rollbackCandidateId = 0;
    QString m_rollbackExplanation;
    QStringList m_recoveryInstructions;
    QStringList m_implementedCapabilities;
    QStringList m_plannedCapabilities;

    bool m_polkitAvailable = false;
    QString m_polkitSummary;
    bool m_dnfDaemonAvailable = false;
    QString m_dnfDaemonDetail;
    QStringList m_auditTrail;
};

}  // namespace nova::updater
