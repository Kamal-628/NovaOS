#include "SecurityClient.h"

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

namespace nova::security {

namespace {

const QString kService = QStringLiteral("org.novaos.Security1");
const QString kPath = QStringLiteral("/org/novaos/Security");
const QString kIface = QStringLiteral("org.novaos.Security1");
constexpr int kMaxUiItems = 64;

QStringList toBoundedStringList(const QJsonArray& arr) {
    QStringList out;
    const qsizetype count = qMin<qsizetype>(arr.size(), kMaxUiItems);
    out.reserve(count);
    for (qsizetype i = 0; i < count; ++i) {
        out.append(arr.at(i).toString());
    }
    return out;
}

}  // namespace

SecurityClient::SecurityClient(const QDBusConnection& bus,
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
        emit assessmentUpdated();
        refreshNow();
    });
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString&) {
        m_serviceAvailable = false;
        m_refreshInFlight = false;
        m_lastError = QStringLiteral("org.novaos.Security1 daemon disconnected or unavailable.");
        emit busyChanged();
        emit errorChanged();
        emit assessmentUpdated();
    });

    ensureDaemonStarted();
    refreshNow();
}

SecurityClient::~SecurityClient() {
    if (m_daemonProc.state() != QProcess::NotRunning) {
        m_daemonProc.terminate();
        if (!m_daemonProc.waitForFinished(700)) {
            m_daemonProc.kill();
            m_daemonProc.waitForFinished(300);
        }
    }
}

void SecurityClient::ensureDaemonStarted() {
    if (!m_autoSpawnDaemon || !m_bus.isConnected() || m_bus.interface() == nullptr) {
        return;
    }
    if (m_bus.interface()->isServiceRegistered(kService).value()) {
        m_serviceAvailable = true;
        return;
    }

    QString daemonBin;
#ifdef NOVA_SECURITY_DAEMON_EXECUTABLE
    const QString compiled = QString::fromUtf8(NOVA_SECURITY_DAEMON_EXECUTABLE);
    if (!compiled.isEmpty() && QFileInfo::exists(compiled)) {
        daemonBin = compiled;
    }
#endif
    if (daemonBin.isEmpty()) {
        const QString adjacent =
            QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("nova-security-daemon"));
        if (QFileInfo::exists(adjacent)) {
            daemonBin = adjacent;
        } else {
            daemonBin = QStandardPaths::findExecutable(QStringLiteral("nova-security-daemon"));
        }
    }

    if (!daemonBin.isEmpty() && m_daemonProc.state() == QProcess::NotRunning) {
        m_daemonProc.setProcessChannelMode(QProcess::ForwardedChannels);
        m_daemonProc.start(daemonBin, {});
        m_daemonProc.waitForStarted(1500);
    }
}

void SecurityClient::refreshNow() {
    if (m_refreshInFlight || !m_bus.isConnected()) {
        return;
    }

    if (m_bus.interface() == nullptr || !m_bus.interface()->isServiceRegistered(kService).value()) {
        ensureDaemonStarted();
    }

    m_refreshInFlight = true;
    emit busyChanged();

    QDBusInterface iface(kService, kPath, kIface, m_bus);
    QDBusPendingCall pending = iface.asyncCall(QStringLiteral("GetAssessmentJson"));
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        m_refreshInFlight = false;
        emit busyChanged();

        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();

        if (reply.isError()) {
            m_serviceAvailable = false;
            m_lastError = reply.error().message();
            emit errorChanged();
            emit assessmentUpdated();
            return;
        }

        const QString payload = reply.value();
        if (payload.isEmpty() || payload == QLatin1String("{}")) {
            m_serviceAvailable = true;
            m_lastError = QStringLiteral(
                "Security worker returned invalid or empty assessment JSON.");
            emit errorChanged();
            emit assessmentUpdated();
            return;
        }

        m_serviceAvailable = true;
        m_lastError.clear();
        emit errorChanged();
        applyAssessmentJson(payload);
    });
}

void SecurityClient::checkPolicyAction(const QString& actionId) {
    if (!m_bus.isConnected()) {
        m_actionStatus = QStringLiteral("Session D-Bus unavailable.");
        emit actionStatusChanged();
        return;
    }
    QDBusInterface iface(kService, kPath, kIface, m_bus);
    QDBusPendingCall pending = iface.asyncCall(QStringLiteral("PrepareSecurityAction"), actionId);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            m_actionStatus = reply.error().message();
        } else {
            m_actionStatus = reply.value();
        }
        emit actionStatusChanged();
    });
}

void SecurityClient::applyAssessmentJson(const QString& json) {
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject()) {
        m_lastError = QStringLiteral("Failed to parse security assessment payload.");
        emit errorChanged();
        emit assessmentUpdated();
        return;
    }

    const QJsonObject root = doc.object();

    // Overall summary
    const QJsonObject summary = root.value(QStringLiteral("summary")).toObject();
    m_overallState = summary.value(QStringLiteral("overallState")).toString(QStringLiteral("Unavailable"));
    m_overallSummary = summary.value(QStringLiteral("overallSummary")).toString();
    m_assessedAt = summary.value(QStringLiteral("assessedAt")).toString();
    m_enabledCount = summary.value(QStringLiteral("enabledCount")).toInt();
    m_warningCount = summary.value(QStringLiteral("warningCount")).toInt();
    m_disabledCount = summary.value(QStringLiteral("disabledCount")).toInt();
    m_unavailableCount = summary.value(QStringLiteral("unavailableCount")).toInt();
    m_unsupportedCount = summary.value(QStringLiteral("unsupportedCount")).toInt();
    m_permissionDeniedCount = summary.value(QStringLiteral("permissionDeniedCount")).toInt();
    m_totalChecks = summary.value(QStringLiteral("totalChecks")).toInt();

    m_findings.clear();
    const QJsonArray findingsArr = root.value(QStringLiteral("findings")).toArray();
    const qsizetype fCount = qMin<qsizetype>(findingsArr.size(), kMaxUiItems);
    for (qsizetype i = 0; i < fCount; ++i) {
        const QJsonObject item = findingsArr.at(i).toObject();
        QVariantMap map;
        map.insert(QStringLiteral("name"), item.value(QStringLiteral("name")).toString());
        map.insert(QStringLiteral("state"), item.value(QStringLiteral("state")).toString());
        map.insert(QStringLiteral("summary"), item.value(QStringLiteral("summary")).toString());
        map.insert(QStringLiteral("source"), item.value(QStringLiteral("source")).toString());
        m_findings.append(map);
    }

    // SELinux
    const QJsonObject sel = root.value(QStringLiteral("selinux")).toObject();
    m_selinuxState = sel.value(QStringLiteral("state")).toString(QStringLiteral("Unavailable"));
    m_selinuxMode = sel.value(QStringLiteral("mode")).toString();
    m_selinuxPolicy = sel.value(QStringLiteral("policy")).toString();
    m_selinuxSource = sel.value(QStringLiteral("source")).toString();
    m_selinuxExplanation = sel.value(QStringLiteral("explanation")).toString();
    m_avcState = sel.value(QStringLiteral("avcState")).toString(QStringLiteral("Unavailable"));
    m_avcSummary = sel.value(QStringLiteral("avcSummary")).toString();
    m_avcDenials = toBoundedStringList(sel.value(QStringLiteral("avcDenials")).toArray());

    // Firewall
    const QJsonObject fw = root.value(QStringLiteral("firewall")).toObject();
    m_firewallState = fw.value(QStringLiteral("state")).toString(QStringLiteral("Unavailable"));
    m_firewallRunning = fw.value(QStringLiteral("running")).toBool();
    m_firewallDefaultZone = fw.value(QStringLiteral("defaultZone")).toString();
    m_firewallDetail = fw.value(QStringLiteral("detail")).toString();
    m_firewallSource = fw.value(QStringLiteral("source")).toString();
    m_firewallActiveZones = toBoundedStringList(fw.value(QStringLiteral("activeZones")).toArray());
    m_firewallInterfaces = toBoundedStringList(fw.value(QStringLiteral("interfaces")).toArray());
    m_firewallServices = toBoundedStringList(fw.value(QStringLiteral("services")).toArray());
    m_firewallPorts = toBoundedStringList(fw.value(QStringLiteral("ports")).toArray());

    // Storage
    const QJsonObject stor = root.value(QStringLiteral("storage")).toObject();
    m_storageState = stor.value(QStringLiteral("state")).toString(QStringLiteral("Unavailable"));
    m_storageSummary = stor.value(QStringLiteral("summary")).toString();
    m_storageSource = stor.value(QStringLiteral("source")).toString();
    m_storageDevices.clear();
    const QJsonArray devArr = stor.value(QStringLiteral("devices")).toArray();
    const qsizetype dCount = qMin<qsizetype>(devArr.size(), kMaxUiItems);
    for (qsizetype i = 0; i < dCount; ++i) {
        const QJsonObject dev = devArr.at(i).toObject();
        QVariantMap map;
        map.insert(QStringLiteral("name"), dev.value(QStringLiteral("name")).toString());
        map.insert(QStringLiteral("type"), dev.value(QStringLiteral("type")).toString());
        map.insert(QStringLiteral("fstype"), dev.value(QStringLiteral("fstype")).toString());
        map.insert(QStringLiteral("mountpoint"), dev.value(QStringLiteral("mountpoint")).toString());
        map.insert(QStringLiteral("encrypted"), dev.value(QStringLiteral("encrypted")).toBool());
        m_storageDevices.append(map);
    }

    // Boot & TPM
    const QJsonObject boot = root.value(QStringLiteral("boot")).toObject();
    m_secureBootState = boot.value(QStringLiteral("secureBootState")).toString(QStringLiteral("Unavailable"));
    m_secureBootSummary = boot.value(QStringLiteral("secureBootSummary")).toString();
    m_secureBootSource = boot.value(QStringLiteral("secureBootSource")).toString();
    m_tpmState = boot.value(QStringLiteral("tpmState")).toString(QStringLiteral("Unavailable"));
    m_tpmSummary = boot.value(QStringLiteral("tpmSummary")).toString();
    m_tpmSource = boot.value(QStringLiteral("tpmSource")).toString();
    m_bootIndicators = toBoundedStringList(boot.value(QStringLiteral("indicators")).toArray());

    // Updates
    const QJsonObject upd = root.value(QStringLiteral("updates")).toObject();
    m_updatesState = upd.value(QStringLiteral("state")).toString(QStringLiteral("Unavailable"));
    m_updatesSummary = upd.value(QStringLiteral("summary")).toString();
    m_updatesSource = upd.value(QStringLiteral("source")).toString();

    // Sandboxing & Polkit
    const QJsonObject sb = root.value(QStringLiteral("sandbox")).toObject();
    m_flatpakState = sb.value(QStringLiteral("flatpakState")).toString(QStringLiteral("Unavailable"));
    m_flatpakSummary = sb.value(QStringLiteral("flatpakSummary")).toString();
    m_flatpakAppCount = sb.value(QStringLiteral("flatpakAppCount")).toInt();
    m_bwrapState = sb.value(QStringLiteral("bwrapState")).toString(QStringLiteral("Unavailable"));
    m_bwrapSummary = sb.value(QStringLiteral("bwrapSummary")).toString();
    m_firejailState = sb.value(QStringLiteral("firejailState")).toString(QStringLiteral("Unavailable"));
    m_firejailSummary = sb.value(QStringLiteral("firejailSummary")).toString();
    m_portalState = sb.value(QStringLiteral("portalState")).toString(QStringLiteral("Unavailable"));
    m_portalSummary = sb.value(QStringLiteral("portalSummary")).toString();
    m_portalSource = sb.value(QStringLiteral("portalSource")).toString();
    m_selinuxConfinementNote = sb.value(QStringLiteral("selinuxConfinementNote")).toString();

    const QJsonObject pk = root.value(QStringLiteral("polkit")).toObject();
    m_polkitAvailable = pk.value(QStringLiteral("available")).toBool();
    m_polkitSummary = pk.value(QStringLiteral("summary")).toString();

    emit assessmentUpdated();
}

}  // namespace nova::security
