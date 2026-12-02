#pragma once

#include <QDBusConnection>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QVariantList>

namespace nova::performance {

/**
 * @brief Unprivileged Qt6/QML D-Bus client for `org.novaos.Performance1`.
 *        Never duplicates `/proc` or `/sys` hardware collectors in the GUI.
 */
class PerformanceClient : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool serviceAvailable READ isServiceAvailable NOTIFY snapshotUpdated)
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
    Q_PROPERTY(bool autoRefresh READ autoRefresh WRITE setAutoRefresh NOTIFY pollingChanged)
    Q_PROPERTY(int pollIntervalMs READ pollIntervalMs WRITE setPollIntervalMs NOTIFY pollingChanged)
    Q_PROPERTY(int maxHistoryPoints READ maxHistoryPoints CONSTANT)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(QString actionStatus READ actionStatus NOTIFY actionStatusChanged)

    // CPU & Thermals
    Q_PROPERTY(QString cpuModel READ cpuModel NOTIFY snapshotUpdated)
    Q_PROPERTY(int logicalCores READ logicalCores NOTIFY snapshotUpdated)
    Q_PROPERTY(double cpuUsagePct READ cpuUsagePct NOTIFY snapshotUpdated)
    Q_PROPERTY(QVariantList cpuHistory READ cpuHistory NOTIFY snapshotUpdated)
    Q_PROPERTY(QVariantList cores READ cores NOTIFY snapshotUpdated)
    Q_PROPERTY(QVariantList thermals READ thermals NOTIFY snapshotUpdated)
    Q_PROPERTY(QString powerKind READ powerKind NOTIFY snapshotUpdated)
    Q_PROPERTY(QString powerText READ powerText NOTIFY snapshotUpdated)
    Q_PROPERTY(QString loadAvg READ loadAvg NOTIFY snapshotUpdated)
    Q_PROPERTY(QString uptimeText READ uptimeText NOTIFY snapshotUpdated)

    // Memory & ZRAM & PSI
    Q_PROPERTY(QString memorySummary READ memorySummary NOTIFY snapshotUpdated)
    Q_PROPERTY(double memUsedRatio READ memUsedRatio NOTIFY snapshotUpdated)
    Q_PROPERTY(QVariantList memHistory READ memHistory NOTIFY snapshotUpdated)
    Q_PROPERTY(QString swapSummary READ swapSummary NOTIFY snapshotUpdated)
    Q_PROPERTY(double swapRatio READ swapRatio NOTIFY snapshotUpdated)
    Q_PROPERTY(bool zramPresent READ zramPresent NOTIFY snapshotUpdated)
    Q_PROPERTY(QString zramSummary READ zramSummary NOTIFY snapshotUpdated)
    Q_PROPERTY(bool psiAvailable READ psiAvailable NOTIFY snapshotUpdated)
    Q_PROPERTY(QString psiLevel READ psiLevel NOTIFY snapshotUpdated)
    Q_PROPERTY(QString psiStats READ psiStats NOTIFY snapshotUpdated)
    Q_PROPERTY(QString psiExplanation READ psiExplanation NOTIFY snapshotUpdated)
    Q_PROPERTY(QString psiRecommendation READ psiRecommendation NOTIFY snapshotUpdated)

    // Disk & GPU
    Q_PROPERTY(QString diskReadText READ diskReadText NOTIFY snapshotUpdated)
    Q_PROPERTY(QString diskWriteText READ diskWriteText NOTIFY snapshotUpdated)
    Q_PROPERTY(QString diskDevicesText READ diskDevicesText NOTIFY snapshotUpdated)
    Q_PROPERTY(QString diskCapacityText READ diskCapacityText NOTIFY snapshotUpdated)
    Q_PROPERTY(double diskUsedRatio READ diskUsedRatio NOTIFY snapshotUpdated)

    Q_PROPERTY(QVariantList gpuDevices READ gpuDevices NOTIFY snapshotUpdated)
    Q_PROPERTY(bool hybridGraphics READ hybridGraphics NOTIFY snapshotUpdated)
    Q_PROPERTY(bool offloadSupported READ offloadSupported NOTIFY snapshotUpdated)
    Q_PROPERTY(QString offloadSummary READ offloadSummary NOTIFY snapshotUpdated)
    Q_PROPERTY(bool nvidiaDriverPresent READ nvidiaDriverPresent NOTIFY snapshotUpdated)
    Q_PROPERTY(bool nvmlPresent READ nvmlPresent NOTIFY snapshotUpdated)

    // Performance Profiles
    Q_PROPERTY(QString profileService READ profileService NOTIFY snapshotUpdated)
    Q_PROPERTY(bool profileDaemonRunning READ profileDaemonRunning NOTIFY snapshotUpdated)
    Q_PROPERTY(QString profileConflictWarning READ profileConflictWarning NOTIFY snapshotUpdated)
    Q_PROPERTY(QString currentProfile READ currentProfile NOTIFY snapshotUpdated)
    Q_PROPERTY(QString customProfileNote READ customProfileNote NOTIFY snapshotUpdated)

public:
    explicit PerformanceClient(const QDBusConnection& bus = QDBusConnection::sessionBus(),
                               bool autoSpawnDaemon = true,
                               QObject* parent = nullptr);
    ~PerformanceClient() override;

    bool isServiceAvailable() const noexcept { return m_serviceAvailable; }
    bool isBusy() const noexcept { return m_refreshInFlight; }
    bool autoRefresh() const noexcept { return m_autoRefresh; }
    int pollIntervalMs() const noexcept { return m_pollIntervalMs; }
    int maxHistoryPoints() const noexcept;
    QString lastError() const noexcept { return m_lastError; }
    QString actionStatus() const noexcept { return m_actionStatus; }

    QString cpuModel() const noexcept { return m_cpuModel; }
    int logicalCores() const noexcept { return m_logicalCores; }
    double cpuUsagePct() const noexcept { return m_cpuUsagePct; }
    QVariantList cpuHistory() const noexcept { return m_cpuHistory; }
    QVariantList cores() const noexcept { return m_cores; }
    QVariantList thermals() const noexcept { return m_thermals; }
    QString powerKind() const noexcept { return m_powerKind; }
    QString powerText() const noexcept { return m_powerText; }
    QString loadAvg() const noexcept { return m_loadAvg; }
    QString uptimeText() const noexcept { return m_uptimeText; }

    QString memorySummary() const noexcept { return m_memorySummary; }
    double memUsedRatio() const noexcept { return m_memUsedRatio; }
    QVariantList memHistory() const noexcept { return m_memHistory; }
    QString swapSummary() const noexcept { return m_swapSummary; }
    double swapRatio() const noexcept { return m_swapRatio; }
    bool zramPresent() const noexcept { return m_zramPresent; }
    QString zramSummary() const noexcept { return m_zramSummary; }
    bool psiAvailable() const noexcept { return m_psiAvailable; }
    QString psiLevel() const noexcept { return m_psiLevel; }
    QString psiStats() const noexcept { return m_psiStats; }
    QString psiExplanation() const noexcept { return m_psiExplanation; }
    QString psiRecommendation() const noexcept { return m_psiRecommendation; }

    QString diskReadText() const noexcept { return m_diskReadText; }
    QString diskWriteText() const noexcept { return m_diskWriteText; }
    QString diskDevicesText() const noexcept { return m_diskDevicesText; }
    QString diskCapacityText() const noexcept { return m_diskCapacityText; }
    double diskUsedRatio() const noexcept { return m_diskUsedRatio; }

    QVariantList gpuDevices() const noexcept { return m_gpuDevices; }
    bool hybridGraphics() const noexcept { return m_hybridGraphics; }
    bool offloadSupported() const noexcept { return m_offloadSupported; }
    QString offloadSummary() const noexcept { return m_offloadSummary; }
    bool nvidiaDriverPresent() const noexcept { return m_nvidiaDriverPresent; }
    bool nvmlPresent() const noexcept { return m_nvmlPresent; }

    QString profileService() const noexcept { return m_profileService; }
    bool profileDaemonRunning() const noexcept { return m_profileDaemonRunning; }
    QString profileConflictWarning() const noexcept { return m_profileConflictWarning; }
    QString currentProfile() const noexcept { return m_currentProfile; }
    QString customProfileNote() const noexcept { return m_customProfileNote; }

    Q_INVOKABLE void refreshNow();
    Q_INVOKABLE bool setProfile(const QString& profileName);
    Q_INVOKABLE void setAutoRefresh(bool enabled);
    Q_INVOKABLE void setPollIntervalMs(int ms);

signals:
    void snapshotUpdated();
    void busyChanged();
    void pollingChanged();
    void errorChanged();
    void actionStatusChanged();

private slots:
    void onServiceRegistered(const QString& svc);
    void onServiceUnregistered(const QString& svc);

private:
    void ensureDaemonRunning();
    void applySnapshotJson(const QString& json);
    void appendHistory(QVariantList& list, double value);
    void setError(const QString& err);
    void setActionStatus(const QString& status);

    QDBusConnection m_bus;
    QDBusServiceWatcher m_watcher;
    QTimer m_pollTimer;
    QProcess m_daemonProc;
    bool m_autoSpawn = true;
    bool m_serviceAvailable = false;
    bool m_refreshInFlight = false;
    bool m_autoRefresh = true;
    int m_pollIntervalMs = 1500;

    QString m_lastError;
    QString m_actionStatus;

    QString m_cpuModel{QStringLiteral("Detecting...")};
    int m_logicalCores = 0;
    double m_cpuUsagePct = 0.0;
    QVariantList m_cpuHistory;
    QVariantList m_cores;
    QVariantList m_thermals;
    QString m_powerKind{QStringLiteral("unavailable")};
    QString m_powerText{QStringLiteral("Waiting for telemetry...")};
    QString m_loadAvg;
    QString m_uptimeText;

    QString m_memorySummary;
    double m_memUsedRatio = 0.0;
    QVariantList m_memHistory;
    QString m_swapSummary;
    double m_swapRatio = 0.0;
    bool m_zramPresent = false;
    QString m_zramSummary;
    bool m_psiAvailable = false;
    QString m_psiLevel;
    QString m_psiStats;
    QString m_psiExplanation;
    QString m_psiRecommendation;

    QString m_diskReadText;
    QString m_diskWriteText;
    QString m_diskDevicesText;
    QString m_diskCapacityText;
    double m_diskUsedRatio = 0.0;

    QVariantList m_gpuDevices;
    bool m_hybridGraphics = false;
    bool m_offloadSupported = false;
    QString m_offloadSummary;
    bool m_nvidiaDriverPresent = false;
    bool m_nvmlPresent = false;

    QString m_profileService;
    bool m_profileDaemonRunning = false;
    QString m_profileConflictWarning;
    QString m_currentProfile{QStringLiteral("Balanced")};
    QString m_customProfileNote;
};

}  // namespace nova::performance
