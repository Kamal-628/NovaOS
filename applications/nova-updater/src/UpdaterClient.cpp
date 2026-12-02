#include "UpdaterClient.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QVariantMap>

namespace nova::updater {

namespace {

const QString kService = QStringLiteral("org.novaos.Updater1");
const QString kPath = QStringLiteral("/org/novaos/Updater");
const QString kIface = QStringLiteral("org.novaos.Updater1");
constexpr int kMaxListItems = 128;

QStringList toBoundedStringList(const QJsonArray& arr) {
    QStringList out;
    const qsizetype count = qMin<qsizetype>(arr.size(), kMaxListItems);
    out.reserve(count);
    for (qsizetype i = 0; i < count; ++i) {
        out.append(arr.at(i).toString());
    }
    return out;
}

QString formatGiB(qulonglong bytes) {
    return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 'f', 1) +
           QStringLiteral(" GiB");
}

}  // namespace

UpdaterClient::UpdaterClient(const QDBusConnection& bus,
                             bool autoSpawnDaemon,
                             QObject* parent)
    : QObject(parent),
      m_bus(bus),
      m_autoSpawnDaemon(autoSpawnDaemon),
      m_watcher(kService, bus, QDBusServiceWatcher::WatchForOwnerChange, this) {
    connect(&m_watcher, &QDBusServiceWatcher::serviceRegistered, this, [this](const QString&) {
        m_serviceAvailable = true;
        m_lastError.clear();
        emit errorChanged();
        emit statusUpdated();
        refreshNow();
    });
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString&) {
        m_serviceAvailable = false;
        m_inFlight = false;
        m_lastError = QStringLiteral("org.novaos.Updater1 daemon disconnected or unavailable.");
        emit busyChanged();
        emit errorChanged();
        emit statusUpdated();
    });

    ensureDaemonStarted();
    refreshNow();
}

UpdaterClient::~UpdaterClient() {
    if (m_daemonProc.state() != QProcess::NotRunning) {
        m_daemonProc.terminate();
        if (!m_daemonProc.waitForFinished(700)) {
            m_daemonProc.kill();
            m_daemonProc.waitForFinished(300);
        }
    }
}

void UpdaterClient::ensureDaemonStarted() {
    if (!m_autoSpawnDaemon || !m_bus.isConnected() || m_bus.interface() == nullptr) {
        return;
    }
    if (m_bus.interface()->isServiceRegistered(kService).value()) {
        m_serviceAvailable = true;
        return;
    }

    QString daemonBin;
#ifdef NOVA_UPDATER_DAEMON_EXECUTABLE
    const QString compiled = QString::fromUtf8(NOVA_UPDATER_DAEMON_EXECUTABLE);
    if (!compiled.isEmpty() && QFileInfo::exists(compiled)) {
        daemonBin = compiled;
    }
#endif
    if (daemonBin.isEmpty()) {
        const QString adjacent =
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("nova-updater-daemon"));
        if (QFileInfo::exists(adjacent)) {
            daemonBin = adjacent;
        } else {
            daemonBin = QStandardPaths::findExecutable(QStringLiteral("nova-updater-daemon"));
        }
    }

    if (!daemonBin.isEmpty() && m_daemonProc.state() == QProcess::NotRunning) {
        m_daemonProc.setProcessChannelMode(QProcess::ForwardedChannels);
        m_daemonProc.start(daemonBin, {});
        m_daemonProc.waitForStarted(1500);
    }
}

void UpdaterClient::refreshNow() {
    if (m_inFlight || !m_bus.isConnected()) {
        return;
    }
    if (m_bus.interface() == nullptr || !m_bus.interface()->isServiceRegistered(kService).value()) {
        ensureDaemonStarted();
    }

    m_inFlight = true;
    emit busyChanged();

    QDBusInterface iface(kService, kPath, kIface, m_bus);
    QDBusPendingCall pending = iface.asyncCall(QStringLiteral("GetStatusJson"));
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        m_inFlight = false;
        emit busyChanged();

        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();

        if (reply.isError()) {
            m_serviceAvailable = false;
            m_lastError = reply.error().message();
            emit errorChanged();
            emit statusUpdated();
            return;
        }

        const QString payload = reply.value();
        if (payload.isEmpty() || payload == QLatin1String("{}")) {
            m_serviceAvailable = true;
            m_lastError = QStringLiteral(
                "Updater worker timed out or returned empty assessment payload.");
            emit errorChanged();
            emit statusUpdated();
            return;
        }

        m_serviceAvailable = true;
        m_lastError.clear();
        emit errorChanged();
        applyStatusJson(payload);
    });
}

void UpdaterClient::refreshMetadataPolkit() {
    if (!m_bus.isConnected()) {
        return;
    }
    QDBusInterface iface(kService, kPath, kIface, m_bus);
    QDBusPendingCall pending = iface.asyncCall(QStringLiteral("RefreshMetadata"));
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            m_actionStatus = reply.error().message();
            emit actionStatusChanged();
            return;
        }
        m_actionStatus = QStringLiteral("Polkit authorized read-only metadata re-inspection.");
        emit actionStatusChanged();
        applyStatusJson(reply.value());
    });
}

void UpdaterClient::planSnapshotAction(const QString& action, const QString& snapshotId) {
    if (!m_bus.isConnected()) {
        return;
    }
    QDBusInterface iface(kService, kPath, kIface, m_bus);
    QDBusPendingCall pending =
        iface.asyncCall(QStringLiteral("PlanSnapshotAction"), action, snapshotId);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        m_actionStatus = reply.isError() ? reply.error().message() : reply.value();
        emit actionStatusChanged();
    });
}

void UpdaterClient::verifyRpmPackage(const QString& rpmPath) {
    if (!m_bus.isConnected()) {
        return;
    }
    QDBusInterface iface(kService, kPath, kIface, m_bus);
    QDBusPendingCall pending = iface.asyncCall(QStringLiteral("VerifyRpmPackage"), rpmPath);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            m_rpmVerifyStatus = reply.error().message();
        } else {
            const QJsonObject obj = QJsonDocument::fromJson(reply.value().toUtf8()).object();
            m_rpmVerifyStatus = QStringLiteral("[%1] %2")
                                    .arg(obj.value(QStringLiteral("state")).toString(),
                                         obj.value(QStringLiteral("detail")).toString());
        }
        emit rpmVerifyStatusChanged();
    });
}

void UpdaterClient::applyStatusJson(const QString& json) {
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject()) {
        m_lastError = QStringLiteral("Malformed status JSON received from updater daemon.");
        emit errorChanged();
        emit statusUpdated();
        return;
    }

    const QJsonObject root = doc.object();
    const QJsonObject dnf = root.value(QStringLiteral("dnf")).toObject();
    m_dnfAvailable = dnf.value(QStringLiteral("available")).toBool();
    m_dnf5Version = dnf.value(QStringLiteral("dnf5Version")).toString();
    m_libdnf5Version = dnf.value(QStringLiteral("libdnf5Version")).toString();
    m_dnfState = dnf.value(QStringLiteral("state")).toString(QStringLiteral("Unavailable"));
    m_dnfMessage = dnf.value(QStringLiteral("message")).toString();
    m_metadataError = dnf.value(QStringLiteral("metadataError")).toString();
    m_totalUpdates = dnf.value(QStringLiteral("totalUpdates")).toInt();
    m_securityUpdates = dnf.value(QStringLiteral("securityUpdates")).toInt();
    m_trustedRepos = dnf.value(QStringLiteral("trustedRepos")).toInt();
    m_untrustedRepos = dnf.value(QStringLiteral("untrustedRepos")).toInt();
    m_interruptedTransactions = dnf.value(QStringLiteral("interruptedTransactions")).toInt();
    m_pendingOfflineStaged = dnf.value(QStringLiteral("pendingOfflineStaged")).toBool();

    m_repos.clear();
    for (const QJsonValue& val : dnf.value(QStringLiteral("repos")).toArray()) {
        const QJsonObject o = val.toObject();
        QVariantMap map;
        map.insert(QStringLiteral("id"), o.value(QStringLiteral("id")).toString());
        map.insert(QStringLiteral("name"), o.value(QStringLiteral("name")).toString());
        map.insert(QStringLiteral("enabled"), o.value(QStringLiteral("enabled")).toBool());
        map.insert(QStringLiteral("pkgGpgCheck"), o.value(QStringLiteral("pkgGpgCheck")).toBool());
        map.insert(QStringLiteral("repoGpgCheck"), o.value(QStringLiteral("repoGpgCheck")).toBool());
        map.insert(QStringLiteral("trustState"), o.value(QStringLiteral("trustState")).toString());
        map.insert(QStringLiteral("trustDetail"), o.value(QStringLiteral("trustDetail")).toString());
        map.insert(QStringLiteral("availablePkgs"), o.value(QStringLiteral("availablePkgs")).toVariant());
        map.insert(QStringLiteral("repoFilePath"), o.value(QStringLiteral("repoFilePath")).toString());
        map.insert(QStringLiteral("gpgKeys"),
                   toBoundedStringList(o.value(QStringLiteral("gpgKeys")).toArray()));
        m_repos.append(map);
    }

    m_updates.clear();
    for (const QJsonValue& val : dnf.value(QStringLiteral("updates")).toArray()) {
        const QJsonObject o = val.toObject();
        QVariantMap map;
        map.insert(QStringLiteral("name"), o.value(QStringLiteral("name")).toString());
        map.insert(QStringLiteral("arch"), o.value(QStringLiteral("arch")).toString());
        map.insert(QStringLiteral("installedVersion"), o.value(QStringLiteral("installedVersion")).toString());
        map.insert(QStringLiteral("availableVersion"), o.value(QStringLiteral("availableVersion")).toString());
        map.insert(QStringLiteral("repository"), o.value(QStringLiteral("repository")).toString());
        map.insert(QStringLiteral("isSecurity"), o.value(QStringLiteral("isSecurity")).toBool());
        map.insert(QStringLiteral("advisoryId"), o.value(QStringLiteral("advisoryId")).toString());
        map.insert(QStringLiteral("severity"), o.value(QStringLiteral("severity")).toString());
        m_updates.append(map);
    }

    m_history.clear();
    for (const QJsonValue& val : dnf.value(QStringLiteral("history")).toArray()) {
        const QJsonObject o = val.toObject();
        QVariantMap map;
        map.insert(QStringLiteral("id"), o.value(QStringLiteral("id")).toVariant());
        map.insert(QStringLiteral("commandLine"), o.value(QStringLiteral("commandLine")).toString());
        map.insert(QStringLiteral("status"), o.value(QStringLiteral("status")).toString());
        map.insert(QStringLiteral("alteredCount"), o.value(QStringLiteral("alteredCount")).toVariant());
        map.insert(QStringLiteral("interrupted"), o.value(QStringLiteral("interrupted")).toBool());
        map.insert(QStringLiteral("actions"),
                   toBoundedStringList(o.value(QStringLiteral("actions")).toArray()));
        m_history.append(map);
    }

    m_gpgKeys.clear();
    for (const QJsonValue& val : dnf.value(QStringLiteral("gpgKeys")).toArray()) {
        const QJsonObject o = val.toObject();
        QVariantMap map;
        map.insert(QStringLiteral("nevra"), o.value(QStringLiteral("nevra")).toString());
        map.insert(QStringLiteral("summary"), o.value(QStringLiteral("summary")).toString());
        m_gpgKeys.append(map);
    }

    const QJsonObject btrfs = root.value(QStringLiteral("btrfs")).toObject();
    m_rootFstype = btrfs.value(QStringLiteral("rootFstype")).toString();
    m_isBtrfsRoot = btrfs.value(QStringLiteral("isBtrfsRoot")).toBool();
    m_btrfsProgsVersion = btrfs.value(QStringLiteral("btrfsProgsVersion")).toString();
    m_snapperAvailable = btrfs.value(QStringLiteral("snapperAvailable")).toBool();
    m_activeBootedSubvol = btrfs.value(QStringLiteral("activeBootedSubvol")).toString();
    m_layoutKind = btrfs.value(QStringLiteral("layoutKind")).toString();
    m_supportsSafeSnapshot = btrfs.value(QStringLiteral("supportsSafeSnapshot")).toBool();
    m_snapshotReadinessState = btrfs.value(QStringLiteral("readinessState")).toString();
    m_snapshotReadinessDetail = btrfs.value(QStringLiteral("readinessDetail")).toString();
    m_hasUpdateSpace = btrfs.value(QStringLiteral("hasUpdateSpace")).toBool();
    const qulonglong freeB = static_cast<qulonglong>(btrfs.value(QStringLiteral("rootFreeBytes")).toInteger());
    const qulonglong totalB = static_cast<qulonglong>(btrfs.value(QStringLiteral("rootTotalBytes")).toInteger());
    m_rootSpaceSummary = (totalB > 0)
                             ? QStringLiteral("%1 free / %2 total").arg(formatGiB(freeB), formatGiB(totalB))
                             : QStringLiteral("Space metrics unavailable");

    m_subvolumes.clear();
    for (const QJsonValue& val : btrfs.value(QStringLiteral("subvolumes")).toArray()) {
        m_subvolumes.append(val.toObject().toVariantMap());
    }
    m_snapshots.clear();
    for (const QJsonValue& val : btrfs.value(QStringLiteral("snapshots")).toArray()) {
        m_snapshots.append(val.toObject().toVariantMap());
    }
    m_prunableIds.clear();
    for (const QJsonValue& val : btrfs.value(QStringLiteral("prunableIds")).toArray()) {
        m_prunableIds.append(val.toVariant());
    }

    const QJsonObject rec = root.value(QStringLiteral("recovery")).toObject();
    m_recoveryEnvState = rec.value(QStringLiteral("environmentState")).toString();
    m_recoveryEnvDetail = rec.value(QStringLiteral("environmentDetail")).toString();
    m_bootMode = rec.value(QStringLiteral("bootMode")).toString();
    m_bootEntriesState = rec.value(QStringLiteral("bootEntriesState")).toString();
    m_bootEntriesDetail = rec.value(QStringLiteral("bootEntriesDetail")).toString();
    m_activeBootedSystem = rec.value(QStringLiteral("activeBootedSystem")).toString();
    m_rollbackStatus = rec.value(QStringLiteral("rollbackStatus")).toString();
    m_rollbackEligible = rec.value(QStringLiteral("rollbackEligible")).toBool();
    m_rollbackCandidateId = static_cast<qulonglong>(rec.value(QStringLiteral("rollbackCandidateId")).toInteger());
    m_rollbackExplanation = rec.value(QStringLiteral("rollbackExplanation")).toString();
    m_recoveryInstructions = toBoundedStringList(rec.value(QStringLiteral("instructions")).toArray());
    m_implementedCapabilities =
        toBoundedStringList(rec.value(QStringLiteral("implementedCapabilities")).toArray());
    m_plannedCapabilities =
        toBoundedStringList(rec.value(QStringLiteral("plannedCapabilities")).toArray());

    const QJsonObject pk = root.value(QStringLiteral("polkit")).toObject();
    m_polkitAvailable = pk.value(QStringLiteral("available")).toBool();
    m_polkitSummary = pk.value(QStringLiteral("summary")).toString();

    const QJsonObject svc = root.value(QStringLiteral("service")).toObject();
    m_assessedAt = svc.value(QStringLiteral("assessedAt")).toString();
    m_dnfDaemonAvailable = svc.value(QStringLiteral("dnfDaemonAvailable")).toBool();
    m_dnfDaemonDetail = svc.value(QStringLiteral("dnfDaemonDetail")).toString();
    m_auditTrail = toBoundedStringList(svc.value(QStringLiteral("auditTrail")).toArray());

    emit statusUpdated();
}

}  // namespace nova::updater
