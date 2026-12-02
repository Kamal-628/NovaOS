#include "PerformanceClient.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QStorageInfo>

#include <algorithm>

namespace nova::performance {

namespace {

const QString kPerfService = QStringLiteral("org.novaos.Performance1");
const QString kPerfPath = QStringLiteral("/org/novaos/Performance");
const QString kPerfIface = QStringLiteral("org.novaos.Performance1");
constexpr int kMaxHistoryPoints = 40;

QString formatGibFromKib(qulonglong kib) {
    const double gib = static_cast<double>(kib) / (1024.0 * 1024.0);
    return QStringLiteral("%1 GiB").arg(QString::number(gib, 'f', 2));
}

QString formatUptime(qulonglong secs) {
    const qulonglong days = secs / 86400;
    const qulonglong hrs = (secs % 86400) / 3600;
    const qulonglong mins = (secs % 3600) / 60;
    if (days > 0) return QStringLiteral("%1d %2h %3m").arg(days).arg(hrs).arg(mins);
    return QStringLiteral("%1h %2m").arg(hrs).arg(mins);
}

QString formatRateKib(double kibPerSec) {
    if (kibPerSec >= 1024.0) {
        return QStringLiteral("%1 MiB/s").arg(QString::number(kibPerSec / 1024.0, 'f', 1));
    }
    return QStringLiteral("%1 KiB/s").arg(QString::number(kibPerSec, 'f', 1));
}

}  // namespace

PerformanceClient::PerformanceClient(const QDBusConnection& bus,
                                     bool autoSpawnDaemon,
                                     QObject* parent)
    : QObject(parent),
      m_bus(bus),
      m_watcher(kPerfService, bus, QDBusServiceWatcher::WatchForOwnerChange),
      m_autoSpawn(autoSpawnDaemon) {
    connect(&m_watcher, &QDBusServiceWatcher::serviceRegistered,
            this, &PerformanceClient::onServiceRegistered);
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered,
            this, &PerformanceClient::onServiceUnregistered);

    connect(&m_pollTimer, &QTimer::timeout, this, &PerformanceClient::refreshNow);
    m_pollTimer.setInterval(m_pollIntervalMs);

    if (m_autoSpawn) {
        ensureDaemonRunning();
    }
    refreshNow();
    if (m_autoRefresh) {
        m_pollTimer.start();
    }
}

PerformanceClient::~PerformanceClient() {
    m_pollTimer.stop();
    if (m_daemonProc.state() != QProcess::NotRunning) {
        m_daemonProc.terminate();
        if (!m_daemonProc.waitForFinished(500)) {
            m_daemonProc.kill();
            m_daemonProc.waitForFinished(300);
        }
    }
}

void PerformanceClient::ensureDaemonRunning() {
    if (!m_bus.isConnected() || m_bus.interface() == nullptr) return;
    if (m_bus.interface()->isServiceRegistered(kPerfService).value()) return;
    if (m_daemonProc.state() == QProcess::Running) return;

    QString daemonBin;
#ifdef NOVA_PERF_DAEMON_EXECUTABLE
    const QString compiled = QString::fromUtf8(NOVA_PERF_DAEMON_EXECUTABLE);
    if (!compiled.isEmpty() && QFileInfo::exists(compiled)) daemonBin = compiled;
#endif
    if (daemonBin.isEmpty()) {
        const QString adj = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("nova-performance-daemon"));
        if (QFileInfo::exists(adj)) daemonBin = adj;
    }
    if (daemonBin.isEmpty()) {
        daemonBin = QStandardPaths::findExecutable(QStringLiteral("nova-performance-daemon"));
    }
    if (daemonBin.isEmpty()) return;

    m_daemonProc.start(daemonBin, {});
    m_daemonProc.waitForStarted(1500);
    // Allow brief window for D-Bus object registration
    for (int i = 0; i < 15; ++i) {
        if (m_bus.interface()->isServiceRegistered(kPerfService).value()) break;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 40);
    }
}

int PerformanceClient::maxHistoryPoints() const noexcept {
    return kMaxHistoryPoints;
}

void PerformanceClient::appendHistory(QVariantList& list, double value) {
    list.push_back(std::clamp(value, 0.0, 100.0));
    while (list.size() > kMaxHistoryPoints) {
        list.pop_front();
    }
}

void PerformanceClient::setError(const QString& err) {
    if (m_lastError != err) {
        m_lastError = err;
        emit errorChanged();
    }
}

void PerformanceClient::setActionStatus(const QString& status) {
    if (m_actionStatus != status) {
        m_actionStatus = status;
        emit actionStatusChanged();
    }
}

void PerformanceClient::refreshNow() {
    if (m_refreshInFlight) {
        return;
    }
    if (!m_bus.isConnected() || m_bus.interface() == nullptr ||
        !m_bus.interface()->isServiceRegistered(kPerfService).value()) {
        if (m_autoSpawn) {
            ensureDaemonRunning();
        }
        if (!m_bus.isConnected() || m_bus.interface() == nullptr ||
            !m_bus.interface()->isServiceRegistered(kPerfService).value()) {
            m_serviceAvailable = false;
            setError(QStringLiteral("Performance D-Bus service (org.novaos.Performance1) unavailable"));
            emit snapshotUpdated();
            return;
        }
    }

    QDBusInterface perf(kPerfService, kPerfPath, kPerfIface, m_bus);
    if (!perf.isValid()) {
        m_serviceAvailable = false;
        setError(QStringLiteral("Performance D-Bus interface unavailable"));
        emit snapshotUpdated();
        return;
    }

    m_refreshInFlight = true;
    emit busyChanged();

    // Non-blocking async D-Bus call keeps QML UI responsive even during slow hardware probes.
    const QDBusPendingCall pending = perf.asyncCall(QStringLiteral("GetSnapshotJson"));
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        m_refreshInFlight = false;
        emit busyChanged();

        const QDBusPendingReply<QString> reply = *watcher;
        if (reply.isError()) {
            m_serviceAvailable = false;
            setError(QStringLiteral("Failed to query Performance D-Bus service: %1").arg(reply.error().message()));
            emit snapshotUpdated();
        } else {
            m_serviceAvailable = true;
            setError(QString());
            applySnapshotJson(reply.value());
        }
        watcher->deleteLater();
    });
}

void PerformanceClient::applySnapshotJson(const QString& json) {
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject() || !doc.object().contains(QStringLiteral("cpu"))) {
        m_serviceAvailable = false;
        setError(QStringLiteral("Performance telemetry worker returned invalid or empty snapshot"));
        emit snapshotUpdated();
        return;
    }

    const QJsonObject root = doc.object();
    const QJsonObject cpu = root.value(QStringLiteral("cpu")).toObject();
    m_cpuModel = cpu.value(QStringLiteral("model")).toString(QStringLiteral("Unknown Processor"));
    m_logicalCores = cpu.value(QStringLiteral("logicalCores")).toInt();
    m_cpuUsagePct = cpu.value(QStringLiteral("overallPct")).toDouble();
    appendHistory(m_cpuHistory, m_cpuUsagePct);
    m_loadAvg = cpu.value(QStringLiteral("loadAvg")).toString();
    m_uptimeText = formatUptime(static_cast<qulonglong>(cpu.value(QStringLiteral("uptimeSecs")).toInteger()));
    m_powerKind = cpu.value(QStringLiteral("powerKind")).toString();
    m_powerText = cpu.value(QStringLiteral("powerText")).toString();

    m_cores.clear();
    for (const QJsonValue& v : cpu.value(QStringLiteral("cores")).toArray()) {
        const QJsonObject c = v.toObject();
        QVariantMap row;
        row.insert(QStringLiteral("id"), c.value(QStringLiteral("id")).toInt());
        row.insert(QStringLiteral("utilizationPct"), c.value(QStringLiteral("utilizationPct")).toDouble());
        row.insert(QStringLiteral("freqText"),
                   c.value(QStringLiteral("freqMhz")).isNull()
                       ? QStringLiteral("N/A")
                       : QStringLiteral("%1 MHz").arg(c.value(QStringLiteral("freqMhz")).toInt()));
        row.insert(QStringLiteral("governor"), c.value(QStringLiteral("governor")).toString());
        row.insert(QStringLiteral("epp"), c.value(QStringLiteral("epp")).toString());
        m_cores.push_back(row);
    }

    m_thermals.clear();
    for (const QJsonValue& v : cpu.value(QStringLiteral("thermals")).toArray()) {
        const QJsonObject t = v.toObject();
        QVariantMap row;
        row.insert(QStringLiteral("name"), t.value(QStringLiteral("name")).toString());
        row.insert(QStringLiteral("tempC"), t.value(QStringLiteral("tempC")).toDouble());
        m_thermals.push_back(row);
    }

    // Memory & ZRAM & PSI
    const QJsonObject mem = root.value(QStringLiteral("memory")).toObject();
    const qulonglong memTot = static_cast<qulonglong>(mem.value(QStringLiteral("totalKib")).toInteger());
    const qulonglong memUsed = static_cast<qulonglong>(mem.value(QStringLiteral("usedKib")).toInteger());
    const qulonglong memCached = static_cast<qulonglong>(mem.value(QStringLiteral("cachedKib")).toInteger());
    const qulonglong memAvail = static_cast<qulonglong>(mem.value(QStringLiteral("availableKib")).toInteger());
    m_memUsedRatio = (memTot > 0) ? (static_cast<double>(memUsed) / static_cast<double>(memTot)) : 0.0;
    appendHistory(m_memHistory, m_memUsedRatio * 100.0);
    m_memorySummary = QStringLiteral("%1 used of %2 · %3 available · %4 cache")
                          .arg(formatGibFromKib(memUsed),
                               formatGibFromKib(memTot),
                               formatGibFromKib(memAvail),
                               formatGibFromKib(memCached));

    const qulonglong swTot = static_cast<qulonglong>(mem.value(QStringLiteral("swapTotalKib")).toInteger());
    const qulonglong swUsed = static_cast<qulonglong>(mem.value(QStringLiteral("swapUsedKib")).toInteger());
    m_swapRatio = (swTot > 0) ? (static_cast<double>(swUsed) / static_cast<double>(swTot)) : 0.0;
    m_swapSummary = (swTot > 0)
                        ? QStringLiteral("%1 used of %2").arg(formatGibFromKib(swUsed), formatGibFromKib(swTot))
                        : QStringLiteral("No swap configured");

    const QJsonObject zram = mem.value(QStringLiteral("zram")).toObject();
    m_zramPresent = zram.value(QStringLiteral("present")).toBool();
    if (m_zramPresent) {
        const double origMiB = zram.value(QStringLiteral("origBytes")).toDouble() / (1024.0 * 1024.0);
        const double comprMiB = zram.value(QStringLiteral("comprBytes")).toDouble() / (1024.0 * 1024.0);
        m_zramSummary = QStringLiteral("%1 (%2) · %3 MiB -> %4 MiB (%5× ratio)")
                            .arg(zram.value(QStringLiteral("device")).toString(),
                                 zram.value(QStringLiteral("algorithm")).toString(),
                                 QString::number(origMiB, 'f', 0),
                                 QString::number(comprMiB, 'f', 0),
                                 QString::number(zram.value(QStringLiteral("ratio")).toDouble(), 'f', 2));
    } else {
        m_zramSummary = QStringLiteral("ZRAM not active on this system");
    }

    const QJsonObject psi = mem.value(QStringLiteral("pressure")).toObject();
    m_psiAvailable = psi.value(QStringLiteral("available")).toBool();
    m_psiLevel = psi.value(QStringLiteral("level")).toString();
    m_psiStats = m_psiAvailable
                     ? QStringLiteral("some avg10=%1%  avg60=%2%  ·  full avg10=%3%")
                           .arg(QString::number(psi.value(QStringLiteral("someAvg10")).toDouble(), 'f', 2),
                                QString::number(psi.value(QStringLiteral("someAvg60")).toDouble(), 'f', 2),
                                QString::number(psi.value(QStringLiteral("fullAvg10")).toDouble(), 'f', 2))
                     : QStringLiteral("PSI unavailable");
    m_psiExplanation = psi.value(QStringLiteral("explanation")).toString();
    m_psiRecommendation = psi.value(QStringLiteral("recommendation")).toString();

    // Disk
    const QJsonObject disk = root.value(QStringLiteral("disk")).toObject();
    m_diskReadText = formatRateKib(disk.value(QStringLiteral("readKibPerSec")).toDouble());
    m_diskWriteText = formatRateKib(disk.value(QStringLiteral("writeKibPerSec")).toDouble());
    QStringList devNames;
    for (const QJsonValue& d : disk.value(QStringLiteral("devices")).toArray()) {
        devNames.push_back(d.toString());
    }
    m_diskDevicesText = devNames.isEmpty() ? QStringLiteral("None") : devNames.join(QStringLiteral(", "));
    const QStorageInfo rootVol = QStorageInfo::root();
    if (rootVol.isValid() && rootVol.bytesTotal() > 0) {
        const double totalGb = static_cast<double>(rootVol.bytesTotal()) / (1024.0 * 1024.0 * 1024.0);
        const double usedGb = static_cast<double>(rootVol.bytesTotal() - rootVol.bytesAvailable()) / (1024.0 * 1024.0 * 1024.0);
        m_diskUsedRatio = usedGb / totalGb;
        m_diskCapacityText = QStringLiteral("/ (%1): %2 GiB used of %3 GiB")
                                 .arg(QString::fromUtf8(rootVol.fileSystemType()),
                                      QString::number(usedGb, 'f', 1),
                                      QString::number(totalGb, 'f', 1));
    }

    // GPU
    const QJsonObject gpu = root.value(QStringLiteral("gpu")).toObject();
    m_hybridGraphics = gpu.value(QStringLiteral("hybridGraphics")).toBool();
    m_offloadSupported = gpu.value(QStringLiteral("offloadSupported")).toBool();
    m_offloadSummary = gpu.value(QStringLiteral("offloadSummary")).toString();
    m_nvidiaDriverPresent = gpu.value(QStringLiteral("nvidiaDriverPresent")).toBool();
    m_nvmlPresent = gpu.value(QStringLiteral("nvmlPresent")).toBool();

    m_gpuDevices.clear();
    for (const QJsonValue& v : gpu.value(QStringLiteral("devices")).toArray()) {
        const QJsonObject g = v.toObject();
        QVariantMap row;
        row.insert(QStringLiteral("card"), g.value(QStringLiteral("card")).toString());
        row.insert(QStringLiteral("vendor"), g.value(QStringLiteral("vendor")).toString());
        row.insert(QStringLiteral("driver"), g.value(QStringLiteral("driver")).toString());
        row.insert(QStringLiteral("model"), g.value(QStringLiteral("model")).toString());
        row.insert(QStringLiteral("deviceKind"),
                   g.value(QStringLiteral("isVirtual")).toBool()
                       ? QStringLiteral("Virtual GPU")
                       : QStringLiteral("Physical GPU"));
        row.insert(QStringLiteral("utilText"),
                   g.value(QStringLiteral("utilizationPct")).isNull()
                       ? QStringLiteral("Unavailable")
                       : QStringLiteral("%1%").arg(QString::number(g.value(QStringLiteral("utilizationPct")).toDouble(), 'f', 0)));
        row.insert(QStringLiteral("tempText"),
                   g.value(QStringLiteral("tempC")).isNull()
                       ? QStringLiteral("Unavailable")
                       : QStringLiteral("%1 °C").arg(QString::number(g.value(QStringLiteral("tempC")).toDouble(), 'f', 0)));
        row.insert(QStringLiteral("vramText"),
                   g.value(QStringLiteral("vramTotalMib")).isNull()
                       ? QStringLiteral("Shared / Unavailable")
                       : QStringLiteral("%1 / %2 MiB")
                             .arg(g.value(QStringLiteral("vramUsedMib")).toInteger())
                             .arg(g.value(QStringLiteral("vramTotalMib")).toInteger()));
        row.insert(QStringLiteral("freqText"),
                   g.value(QStringLiteral("freqMhz")).isNull()
                       ? QStringLiteral("Unavailable")
                       : QStringLiteral("%1 / %2 MHz")
                             .arg(g.value(QStringLiteral("freqMhz")).toInt())
                             .arg(g.value(QStringLiteral("maxFreqMhz")).toInt()));
        row.insert(QStringLiteral("powerText"),
                   g.value(QStringLiteral("powerWatts")).isNull()
                       ? QStringLiteral("Unavailable")
                       : QStringLiteral("%1 W").arg(QString::number(g.value(QStringLiteral("powerWatts")).toDouble(), 'f', 1)));
        row.insert(QStringLiteral("status"), g.value(QStringLiteral("status")).toString());
        m_gpuDevices.push_back(row);
    }

    // Profiles
    const QJsonObject prof = root.value(QStringLiteral("profile")).toObject();
    m_profileService = prof.value(QStringLiteral("activeService")).toString();
    m_profileDaemonRunning = prof.value(QStringLiteral("daemonRunning")).toBool();
    m_profileConflictWarning = prof.value(QStringLiteral("conflictWarning")).toString();
    m_currentProfile = prof.value(QStringLiteral("currentProfile")).toString(QStringLiteral("Balanced"));
    m_customProfileNote = prof.value(QStringLiteral("customNote")).toString();

    emit snapshotUpdated();
}

bool PerformanceClient::setProfile(const QString& profileName) {
    setError(QString());
    if (!m_serviceAvailable) {
        setError(QStringLiteral("Performance D-Bus service unavailable"));
        return false;
    }
    QDBusInterface perf(kPerfService, kPerfPath, kPerfIface, m_bus);
    const QDBusPendingCall pending = perf.asyncCall(QStringLiteral("SetProfile"), profileName);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        const QDBusPendingReply<QString> reply = *watcher;
        if (reply.isError()) {
            setError(reply.error().message());
        } else {
            setActionStatus(reply.value());
            refreshNow();
        }
        watcher->deleteLater();
    });
    return true;
}

void PerformanceClient::setAutoRefresh(bool enabled) {
    if (m_autoRefresh == enabled) return;
    m_autoRefresh = enabled;
    if (m_autoRefresh) {
        m_pollTimer.start();
    } else {
        m_pollTimer.stop();
    }
    emit pollingChanged();
}

void PerformanceClient::setPollIntervalMs(int ms) {
    const int clamped = std::clamp(ms, 500, 10000);
    if (m_pollIntervalMs == clamped) return;
    m_pollIntervalMs = clamped;
    m_pollTimer.setInterval(m_pollIntervalMs);
    emit pollingChanged();
}

void PerformanceClient::onServiceRegistered(const QString&) {
    setError(QString());
    refreshNow();
}

void PerformanceClient::onServiceUnregistered(const QString&) {
    m_serviceAvailable = false;
    setError(QStringLiteral("Performance D-Bus service disconnected"));
    emit snapshotUpdated();
}

}  // namespace nova::performance
