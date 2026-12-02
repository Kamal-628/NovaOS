#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace nova::security {

/**
 * @brief Unprivileged Qt6/QML async D-Bus client for `org.novaos.Security1`.
 *        Reads strictly via D-Bus; never performs privileged checks or mocks in the GUI.
 */
class SecurityClient : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool serviceAvailable READ isServiceAvailable NOTIFY assessmentUpdated)
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(QString actionStatus READ actionStatus NOTIFY actionStatusChanged)

    // Overall Dashboard Rollup
    Q_PROPERTY(QString overallState READ overallState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString overallSummary READ overallSummary NOTIFY assessmentUpdated)
    Q_PROPERTY(QString assessedAt READ assessedAt NOTIFY assessmentUpdated)
    Q_PROPERTY(int enabledCount READ enabledCount NOTIFY assessmentUpdated)
    Q_PROPERTY(int warningCount READ warningCount NOTIFY assessmentUpdated)
    Q_PROPERTY(int disabledCount READ disabledCount NOTIFY assessmentUpdated)
    Q_PROPERTY(int unavailableCount READ unavailableCount NOTIFY assessmentUpdated)
    Q_PROPERTY(int unsupportedCount READ unsupportedCount NOTIFY assessmentUpdated)
    Q_PROPERTY(int permissionDeniedCount READ permissionDeniedCount NOTIFY assessmentUpdated)
    Q_PROPERTY(int totalChecks READ totalChecks NOTIFY assessmentUpdated)
    Q_PROPERTY(QVariantList findings READ findings NOTIFY assessmentUpdated)

    // SELinux & Audit
    Q_PROPERTY(QString selinuxState READ selinuxState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString selinuxMode READ selinuxMode NOTIFY assessmentUpdated)
    Q_PROPERTY(QString selinuxPolicy READ selinuxPolicy NOTIFY assessmentUpdated)
    Q_PROPERTY(QString selinuxSource READ selinuxSource NOTIFY assessmentUpdated)
    Q_PROPERTY(QString selinuxExplanation READ selinuxExplanation NOTIFY assessmentUpdated)
    Q_PROPERTY(QString avcState READ avcState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString avcSummary READ avcSummary NOTIFY assessmentUpdated)
    Q_PROPERTY(QStringList avcDenials READ avcDenials NOTIFY assessmentUpdated)

    // FirewallD
    Q_PROPERTY(QString firewallState READ firewallState NOTIFY assessmentUpdated)
    Q_PROPERTY(bool firewallRunning READ firewallRunning NOTIFY assessmentUpdated)
    Q_PROPERTY(QString firewallDefaultZone READ firewallDefaultZone NOTIFY assessmentUpdated)
    Q_PROPERTY(QString firewallDetail READ firewallDetail NOTIFY assessmentUpdated)
    Q_PROPERTY(QString firewallSource READ firewallSource NOTIFY assessmentUpdated)
    Q_PROPERTY(QStringList firewallActiveZones READ firewallActiveZones NOTIFY assessmentUpdated)
    Q_PROPERTY(QStringList firewallInterfaces READ firewallInterfaces NOTIFY assessmentUpdated)
    Q_PROPERTY(QStringList firewallServices READ firewallServices NOTIFY assessmentUpdated)
    Q_PROPERTY(QStringList firewallPorts READ firewallPorts NOTIFY assessmentUpdated)

    // Storage Encryption
    Q_PROPERTY(QString storageState READ storageState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString storageSummary READ storageSummary NOTIFY assessmentUpdated)
    Q_PROPERTY(QString storageSource READ storageSource NOTIFY assessmentUpdated)
    Q_PROPERTY(QVariantList storageDevices READ storageDevices NOTIFY assessmentUpdated)

    // Boot Integrity & TPM
    Q_PROPERTY(QString secureBootState READ secureBootState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString secureBootSummary READ secureBootSummary NOTIFY assessmentUpdated)
    Q_PROPERTY(QString secureBootSource READ secureBootSource NOTIFY assessmentUpdated)
    Q_PROPERTY(QString tpmState READ tpmState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString tpmSummary READ tpmSummary NOTIFY assessmentUpdated)
    Q_PROPERTY(QString tpmSource READ tpmSource NOTIFY assessmentUpdated)
    Q_PROPERTY(QStringList bootIndicators READ bootIndicators NOTIFY assessmentUpdated)

    // Updates
    Q_PROPERTY(QString updatesState READ updatesState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString updatesSummary READ updatesSummary NOTIFY assessmentUpdated)
    Q_PROPERTY(QString updatesSource READ updatesSource NOTIFY assessmentUpdated)

    // Sandboxing & Polkit
    Q_PROPERTY(QString flatpakState READ flatpakState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString flatpakSummary READ flatpakSummary NOTIFY assessmentUpdated)
    Q_PROPERTY(int flatpakAppCount READ flatpakAppCount NOTIFY assessmentUpdated)
    Q_PROPERTY(QString bwrapState READ bwrapState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString bwrapSummary READ bwrapSummary NOTIFY assessmentUpdated)
    Q_PROPERTY(QString firejailState READ firejailState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString firejailSummary READ firejailSummary NOTIFY assessmentUpdated)
    Q_PROPERTY(QString portalState READ portalState NOTIFY assessmentUpdated)
    Q_PROPERTY(QString portalSummary READ portalSummary NOTIFY assessmentUpdated)
    Q_PROPERTY(QString portalSource READ portalSource NOTIFY assessmentUpdated)
    Q_PROPERTY(QString selinuxConfinementNote READ selinuxConfinementNote NOTIFY assessmentUpdated)
    Q_PROPERTY(bool polkitAvailable READ polkitAvailable NOTIFY assessmentUpdated)
    Q_PROPERTY(QString polkitSummary READ polkitSummary NOTIFY assessmentUpdated)

public:
    explicit SecurityClient(const QDBusConnection& bus = QDBusConnection::sessionBus(),
                            bool autoSpawnDaemon = true,
                            QObject* parent = nullptr);
    ~SecurityClient() override;

    bool isServiceAvailable() const noexcept { return m_serviceAvailable; }
    bool isBusy() const noexcept { return m_refreshInFlight; }
    QString lastError() const noexcept { return m_lastError; }
    QString actionStatus() const noexcept { return m_actionStatus; }

    QString overallState() const noexcept { return m_overallState; }
    QString overallSummary() const noexcept { return m_overallSummary; }
    QString assessedAt() const noexcept { return m_assessedAt; }
    int enabledCount() const noexcept { return m_enabledCount; }
    int warningCount() const noexcept { return m_warningCount; }
    int disabledCount() const noexcept { return m_disabledCount; }
    int unavailableCount() const noexcept { return m_unavailableCount; }
    int unsupportedCount() const noexcept { return m_unsupportedCount; }
    int permissionDeniedCount() const noexcept { return m_permissionDeniedCount; }
    int totalChecks() const noexcept { return m_totalChecks; }
    QVariantList findings() const noexcept { return m_findings; }

    QString selinuxState() const noexcept { return m_selinuxState; }
    QString selinuxMode() const noexcept { return m_selinuxMode; }
    QString selinuxPolicy() const noexcept { return m_selinuxPolicy; }
    QString selinuxSource() const noexcept { return m_selinuxSource; }
    QString selinuxExplanation() const noexcept { return m_selinuxExplanation; }
    QString avcState() const noexcept { return m_avcState; }
    QString avcSummary() const noexcept { return m_avcSummary; }
    QStringList avcDenials() const noexcept { return m_avcDenials; }

    QString firewallState() const noexcept { return m_firewallState; }
    bool firewallRunning() const noexcept { return m_firewallRunning; }
    QString firewallDefaultZone() const noexcept { return m_firewallDefaultZone; }
    QString firewallDetail() const noexcept { return m_firewallDetail; }
    QString firewallSource() const noexcept { return m_firewallSource; }
    QStringList firewallActiveZones() const noexcept { return m_firewallActiveZones; }
    QStringList firewallInterfaces() const noexcept { return m_firewallInterfaces; }
    QStringList firewallServices() const noexcept { return m_firewallServices; }
    QStringList firewallPorts() const noexcept { return m_firewallPorts; }

    QString storageState() const noexcept { return m_storageState; }
    QString storageSummary() const noexcept { return m_storageSummary; }
    QString storageSource() const noexcept { return m_storageSource; }
    QVariantList storageDevices() const noexcept { return m_storageDevices; }

    QString secureBootState() const noexcept { return m_secureBootState; }
    QString secureBootSummary() const noexcept { return m_secureBootSummary; }
    QString secureBootSource() const noexcept { return m_secureBootSource; }
    QString tpmState() const noexcept { return m_tpmState; }
    QString tpmSummary() const noexcept { return m_tpmSummary; }
    QString tpmSource() const noexcept { return m_tpmSource; }
    QStringList bootIndicators() const noexcept { return m_bootIndicators; }

    QString updatesState() const noexcept { return m_updatesState; }
    QString updatesSummary() const noexcept { return m_updatesSummary; }
    QString updatesSource() const noexcept { return m_updatesSource; }

    QString flatpakState() const noexcept { return m_flatpakState; }
    QString flatpakSummary() const noexcept { return m_flatpakSummary; }
    int flatpakAppCount() const noexcept { return m_flatpakAppCount; }
    QString bwrapState() const noexcept { return m_bwrapState; }
    QString bwrapSummary() const noexcept { return m_bwrapSummary; }
    QString firejailState() const noexcept { return m_firejailState; }
    QString firejailSummary() const noexcept { return m_firejailSummary; }
    QString portalState() const noexcept { return m_portalState; }
    QString portalSummary() const noexcept { return m_portalSummary; }
    QString portalSource() const noexcept { return m_portalSource; }
    QString selinuxConfinementNote() const noexcept { return m_selinuxConfinementNote; }
    bool polkitAvailable() const noexcept { return m_polkitAvailable; }
    QString polkitSummary() const noexcept { return m_polkitSummary; }

    Q_INVOKABLE void refreshNow();
    Q_INVOKABLE void checkPolicyAction(const QString& actionId);

signals:
    void assessmentUpdated();
    void busyChanged();
    void errorChanged();
    void actionStatusChanged();

private:
    void ensureDaemonStarted();
    void applyAssessmentJson(const QString& json);

    QDBusConnection m_bus;
    bool m_autoSpawnDaemon = true;
    QProcess m_daemonProc;
    QDBusServiceWatcher m_watcher;

    bool m_serviceAvailable = false;
    bool m_refreshInFlight = false;
    QString m_lastError;
    QString m_actionStatus;

    QString m_overallState = QStringLiteral("Unavailable");
    QString m_overallSummary = QStringLiteral("Waiting for security assessment");
    QString m_assessedAt;
    int m_enabledCount = 0;
    int m_warningCount = 0;
    int m_disabledCount = 0;
    int m_unavailableCount = 0;
    int m_unsupportedCount = 0;
    int m_permissionDeniedCount = 0;
    int m_totalChecks = 0;
    QVariantList m_findings;

    QString m_selinuxState = QStringLiteral("Unavailable");
    QString m_selinuxMode;
    QString m_selinuxPolicy;
    QString m_selinuxSource;
    QString m_selinuxExplanation;
    QString m_avcState = QStringLiteral("Unavailable");
    QString m_avcSummary;
    QStringList m_avcDenials;

    QString m_firewallState = QStringLiteral("Unavailable");
    bool m_firewallRunning = false;
    QString m_firewallDefaultZone;
    QString m_firewallDetail;
    QString m_firewallSource;
    QStringList m_firewallActiveZones;
    QStringList m_firewallInterfaces;
    QStringList m_firewallServices;
    QStringList m_firewallPorts;

    QString m_storageState = QStringLiteral("Unavailable");
    QString m_storageSummary;
    QString m_storageSource;
    QVariantList m_storageDevices;

    QString m_secureBootState = QStringLiteral("Unavailable");
    QString m_secureBootSummary;
    QString m_secureBootSource;
    QString m_tpmState = QStringLiteral("Unavailable");
    QString m_tpmSummary;
    QString m_tpmSource;
    QStringList m_bootIndicators;

    QString m_updatesState = QStringLiteral("Unavailable");
    QString m_updatesSummary;
    QString m_updatesSource;

    QString m_flatpakState = QStringLiteral("Unavailable");
    QString m_flatpakSummary;
    int m_flatpakAppCount = 0;
    QString m_bwrapState = QStringLiteral("Unavailable");
    QString m_bwrapSummary;
    QString m_firejailState = QStringLiteral("Unavailable");
    QString m_firejailSummary;
    QString m_portalState = QStringLiteral("Unavailable");
    QString m_portalSummary;
    QString m_portalSource;
    QString m_selinuxConfinementNote;
    bool m_polkitAvailable = false;
    QString m_polkitSummary;
};

}  // namespace nova::security
