#include "SecurityService.h"

#include <nova/appkit/NovaRuntimePaths.h>

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QStringList>

namespace nova::security {

namespace {

const QString kObjPath = QStringLiteral("/org/novaos/Security");
const QString kFirewallDService = QStringLiteral("org.fedoraproject.FirewallD1");
const QString kFirewallDPath = QStringLiteral("/org/fedoraproject/FirewallD1");
const QString kFirewallDZoneIface = QStringLiteral("org.fedoraproject.FirewallD1.zone");
const QString kPortalService = QStringLiteral("org.freedesktop.portal.Desktop");

bool isSupportedPreparedAction(const QString& actionId) {
    return actionId == QLatin1String("org.novaos.security.firewall-configure") ||
           actionId == QLatin1String("org.novaos.security.selinux-mode");
}

bool parseActiveZonesArg(const QDBusArgument& arg,
                         QStringList& activeZonesOut,
                         QStringList& interfacesOut) {
    if (arg.currentType() != QDBusArgument::MapType) {
        return false;
    }
    arg.beginMap();
    while (!arg.atEnd()) {
        arg.beginMapEntry();
        QString zoneName;
        arg >> zoneName;

        QStringList zoneIfaces;
        arg.beginMap();
        while (!arg.atEnd()) {
            arg.beginMapEntry();
            QString key;
            QStringList vals;
            arg >> key >> vals;
            arg.endMapEntry();
            if (key == QLatin1String("interfaces")) {
                zoneIfaces = vals;
            }
        }
        arg.endMap();
        arg.endMapEntry();

        if (!zoneName.isEmpty() && !activeZonesOut.contains(zoneName)) {
            activeZonesOut.append(zoneName);
        }
        for (const QString& iface : zoneIfaces) {
            const QString label = QStringLiteral("%1 (%2)").arg(iface, zoneName);
            if (!interfacesOut.contains(label)) {
                interfacesOut.append(label);
            }
        }
    }
    arg.endMap();
    return true;
}

bool parseZonePortsArg(const QDBusArgument& arg, QStringList& portsOut) {
    if (arg.currentType() != QDBusArgument::ArrayType) {
        return false;
    }
    arg.beginArray();
    while (!arg.atEnd()) {
        QStringList entry;
        arg >> entry;
        if (entry.size() >= 2 && !entry.at(0).trimmed().isEmpty() && !entry.at(1).trimmed().isEmpty()) {
            const QString formatted = QStringLiteral("%1/%2").arg(entry.at(0), entry.at(1));
            if (!portsOut.contains(formatted)) {
                portsOut.append(formatted);
            }
        }
    }
    arg.endArray();
    return true;
}

void addFinding(QJsonArray& findings,
                const QString& name,
                const QString& state,
                const QString& summary,
                const QString& source) {
    if (state == QLatin1String("Enabled")) {
        return;
    }
    QJsonObject item;
    item.insert(QStringLiteral("name"), name);
    item.insert(QStringLiteral("state"), state);
    item.insert(QStringLiteral("summary"), summary);
    item.insert(QStringLiteral("source"), source);
    findings.append(item);
}

void tallyState(const QString& state,
                int& enabledCount,
                int& warningCount,
                int& disabledCount,
                int& unavailableCount,
                int& unsupportedCount,
                int& permissionDeniedCount) {
    if (state == QLatin1String("Enabled")) {
        ++enabledCount;
    } else if (state == QLatin1String("Warning")) {
        ++warningCount;
    } else if (state == QLatin1String("Disabled")) {
        ++disabledCount;
    } else if (state == QLatin1String("Unsupported")) {
        ++unsupportedCount;
    } else if (state == QLatin1String("Permission denied")) {
        ++permissionDeniedCount;
    } else {
        ++unavailableCount;
    }
}

}  // namespace

SecurityDbusAdaptor::SecurityDbusAdaptor(SecurityService* parent)
    : QDBusAbstractAdaptor(parent), m_service(parent) {}

QString SecurityDbusAdaptor::GetAssessmentJson() {
    if (m_service == nullptr) {
        return QStringLiteral("{}");
    }
    const QString json = m_service->collectAssessmentJson();
    emit AssessmentUpdated(json);
    return json;
}

QString SecurityDbusAdaptor::PrepareSecurityAction(const QString& actionId, const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString result = m_service->prepareSecurityAction(actionId, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    m_service->serviceBus().send(message.createReply(result));
    return result;
}

SecurityService::SecurityService(const QDBusConnection& serviceBus,
                                 const QDBusConnection& systemBus,
                                 QString securitydExecutable,
                                 QObject* parent)
    : QObject(parent),
      m_serviceBus(serviceBus),
      m_systemBus(systemBus),
      m_securitydExecutable(std::move(securitydExecutable)),
      m_polkit(systemBus) {
    m_adaptor = new SecurityDbusAdaptor(this);
}

SecurityService::~SecurityService() {
    stopService();
}

bool SecurityService::startService(const QString& serviceName) {
    if (!m_serviceBus.isConnected()) {
        return false;
    }
    m_serviceName = serviceName;

    if (!m_serviceBus.registerObject(kObjPath, this, QDBusConnection::ExportAdaptors)) {
        return false;
    }
    if (!m_serviceBus.registerService(m_serviceName)) {
        m_serviceBus.unregisterObject(kObjPath);
        return false;
    }
    m_registered = true;
    ensureInteractiveWorker();
    return true;
}

void SecurityService::stopService() {
    if (m_workerProc.state() != QProcess::NotRunning) {
        m_workerProc.write("QUIT\n");
        m_workerProc.waitForBytesWritten(300);
        m_workerProc.closeWriteChannel();
        if (!m_workerProc.waitForFinished(600)) {
            m_workerProc.terminate();
            if (!m_workerProc.waitForFinished(400)) {
                m_workerProc.kill();
                m_workerProc.waitForFinished(300);
            }
        }
    }
    if (m_registered && m_serviceBus.isConnected()) {
        m_serviceBus.unregisterObject(kObjPath);
        m_serviceBus.unregisterService(m_serviceName);
        m_registered = false;
    }
}

QString SecurityService::resolveSecuritydBinary() const {
    QString devFallback;
#ifdef NOVA_SECURITYD_EXECUTABLE
    devFallback = QString::fromUtf8(NOVA_SECURITYD_EXECUTABLE);
#endif
    return nova::appkit::resolveNovaExecutable(
        QStringLiteral("nova-securityd"), m_securitydExecutable, devFallback);
}

bool SecurityService::ensureInteractiveWorker() {
    if (m_workerProc.state() == QProcess::Running) {
        return true;
    }
    const QString bin = resolveSecuritydBinary();
    if (bin.isEmpty()) {
        return false;
    }
    m_workerProc.setProcessChannelMode(QProcess::SeparateChannels);
    m_workerProc.start(bin, {QStringLiteral("--interactive")});
    return m_workerProc.waitForStarted(2000);
}

void SecurityService::restartInteractiveWorker() {
    if (m_workerProc.state() != QProcess::NotRunning) {
        m_workerProc.kill();
        m_workerProc.waitForFinished(400);
    }
    ensureInteractiveWorker();
}

void SecurityService::setWorkerTimeoutMs(int timeoutMs) {
    m_workerTimeoutMs = qBound(200, timeoutMs, 15000);
}

QString SecurityService::collectAssessmentJson() {
    QString json = QStringLiteral("{}");
    if (ensureInteractiveWorker()) {
        if (m_workerProc.bytesAvailable() > 0) {
            m_workerProc.readAllStandardOutput();
        }
        (void)m_workerProc.readAllStandardError();
        if (m_workerProc.bytesToWrite() == 0) {
            m_workerProc.write("ASSESS\n");
            m_workerProc.waitForBytesWritten(500);
        }

        // Assessment runs local non-blocking probes plus cached dnf5/firewalld checks.
        QElapsedTimer timer;
        timer.start();
        while (!m_workerProc.canReadLine() && timer.elapsed() < m_workerTimeoutMs) {
            const int remaining = static_cast<int>(m_workerTimeoutMs - timer.elapsed());
            if (!m_workerProc.waitForReadyRead(qMax(50, remaining))) {
                if (m_workerProc.state() != QProcess::Running) {
                    break;
                }
            }
            if (m_workerProc.bytesAvailable() > 1048576) {
                restartInteractiveWorker();
                return QStringLiteral("{}");
            }
        }
        (void)m_workerProc.readAllStandardError();

        if (m_workerProc.canReadLine()) {
            const QByteArray line = m_workerProc.readLine().trimmed();
            const QJsonDocument parsed = QJsonDocument::fromJson(line);
            if (parsed.isObject() && parsed.object().contains(QStringLiteral("selinux"))) {
                json = QString::fromUtf8(line);
            } else {
                restartInteractiveWorker();
            }
        } else {
            restartInteractiveWorker();
        }
    }

    if (json != QLatin1String("{}")) {
        enrichAssessmentJson(json);
    }
    return json;
}

void SecurityService::enrichAssessmentJson(QString& json) {
    QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject()) {
        return;
    }
    QJsonObject root = doc.object();

    // 1. Live system D-Bus overlay for org.fedoraproject.FirewallD1 when available.
    if (m_systemBus.isConnected() && m_systemBus.interface() != nullptr &&
        m_systemBus.interface()->isServiceRegistered(kFirewallDService).value()) {
        QDBusInterface fwRoot(kFirewallDService, kFirewallDPath, kFirewallDService, m_systemBus);
        QDBusInterface fwZone(kFirewallDService, kFirewallDPath, kFirewallDZoneIface, m_systemBus);
        const QDBusReply<QString> defReply = fwRoot.call(QStringLiteral("getDefaultZone"));
        const QString defZone = defReply.isValid() ? defReply.value().trimmed() : QString();
        bool malformed = !defReply.isValid() || defZone.isEmpty();
        QStringList activeZones;
        QStringList interfaces;
        QStringList services;
        QStringList ports;

        if (!malformed) {
            const QDBusMessage azMsg = fwZone.call(QStringLiteral("getActiveZones"));
            if (azMsg.type() == QDBusMessage::ReplyMessage &&
                azMsg.signature() == QLatin1String("a{sa{sas}}") &&
                !azMsg.arguments().isEmpty()) {
                const QVariant first = azMsg.arguments().first();
                if (first.userType() != qMetaTypeId<QDBusArgument>() ||
                    !parseActiveZonesArg(first.value<QDBusArgument>(), activeZones, interfaces)) {
                    malformed = true;
                }
            } else {
                malformed = true;
            }

            const QString queryZone = !activeZones.isEmpty() ? activeZones.first() : defZone;
            if (!malformed && !queryZone.isEmpty()) {
                const QDBusReply<QStringList> svcReply =
                    fwZone.call(QStringLiteral("getServices"), queryZone);
                if (svcReply.isValid()) {
                    services = svcReply.value();
                } else {
                    malformed = true;
                }
                const QDBusMessage portsMsg = fwZone.call(QStringLiteral("getPorts"), queryZone);
                if (portsMsg.type() == QDBusMessage::ReplyMessage &&
                    portsMsg.signature() == QLatin1String("aas") &&
                    !portsMsg.arguments().isEmpty()) {
                    const QVariant first = portsMsg.arguments().first();
                    if (first.userType() != qMetaTypeId<QDBusArgument>() ||
                        !parseZonePortsArg(first.value<QDBusArgument>(), ports)) {
                        malformed = true;
                    }
                } else {
                    malformed = true;
                }
            }
        }

        QJsonObject fw = root.value(QStringLiteral("firewall")).toObject();
        if (malformed) {
            fw.insert(QStringLiteral("state"), QStringLiteral("Warning"));
            fw.insert(QStringLiteral("running"), false);
            fw.insert(QStringLiteral("defaultZone"), defZone);
            fw.insert(QStringLiteral("detail"),
                      QStringLiteral("org.fedoraproject.FirewallD1 returned a malformed or failed D-Bus response"));
            fw.insert(QStringLiteral("source"), QStringLiteral("org.fedoraproject.FirewallD1 (D-Bus)"));
            fw.insert(QStringLiteral("activeZones"), QJsonArray());
            fw.insert(QStringLiteral("interfaces"), QJsonArray());
            fw.insert(QStringLiteral("services"), QJsonArray());
            fw.insert(QStringLiteral("ports"), QJsonArray());
        } else {
            fw.insert(QStringLiteral("state"), QStringLiteral("Enabled"));
            fw.insert(QStringLiteral("running"), true);
            fw.insert(QStringLiteral("defaultZone"), defZone);
            fw.insert(QStringLiteral("detail"),
                      QStringLiteral("Firewalld running via org.fedoraproject.FirewallD1 (zone: %1)")
                          .arg(defZone));
            fw.insert(QStringLiteral("source"), QStringLiteral("org.fedoraproject.FirewallD1 (D-Bus)"));
            fw.insert(QStringLiteral("activeZones"), QJsonArray::fromStringList(activeZones));
            fw.insert(QStringLiteral("interfaces"), QJsonArray::fromStringList(interfaces));
            fw.insert(QStringLiteral("services"), QJsonArray::fromStringList(services));
            fw.insert(QStringLiteral("ports"), QJsonArray::fromStringList(ports));
        }
        root.insert(QStringLiteral("firewall"), fw);
    } else if (m_systemBus.isConnected() && m_systemBus.interface() != nullptr) {
        QJsonObject fw = root.value(QStringLiteral("firewall")).toObject();
        if (fw.value(QStringLiteral("running")).toBool() ||
            fw.value(QStringLiteral("state")).toString() == QLatin1String("Enabled")) {
            fw.insert(QStringLiteral("state"), QStringLiteral("Unavailable"));
            fw.insert(QStringLiteral("running"), false);
            fw.insert(QStringLiteral("detail"),
                      QStringLiteral("org.fedoraproject.FirewallD1 is not registered on system D-Bus"));
            fw.insert(QStringLiteral("source"), QStringLiteral("org.fedoraproject.FirewallD1 (D-Bus)"));
            fw.insert(QStringLiteral("activeZones"), QJsonArray());
            fw.insert(QStringLiteral("interfaces"), QJsonArray());
            fw.insert(QStringLiteral("services"), QJsonArray());
            fw.insert(QStringLiteral("ports"), QJsonArray());
            root.insert(QStringLiteral("firewall"), fw);
        }
    }

    // 2. XDG Desktop Portal session D-Bus availability check.
    QString portalState = QStringLiteral("Unavailable");
    QString portalSummary = QStringLiteral("XDG Desktop Portal unavailable on session D-Bus");
    if (m_serviceBus.isConnected() && m_serviceBus.interface() != nullptr &&
        m_serviceBus.interface()->isServiceRegistered(kPortalService).value()) {
        portalState = QStringLiteral("Enabled");
        portalSummary = QStringLiteral("org.freedesktop.portal.Desktop active for Flatpak/sandbox permissions");
    }
    QJsonObject sandbox = root.value(QStringLiteral("sandbox")).toObject();
    sandbox.insert(QStringLiteral("portalState"), portalState);
    sandbox.insert(QStringLiteral("portalSummary"), portalSummary);
    sandbox.insert(QStringLiteral("portalSource"), QStringLiteral("org.freedesktop.portal.Desktop (session D-Bus)"));
    root.insert(QStringLiteral("sandbox"), sandbox);

    // 3. Polkit authorization authority check via shared NovaAppKit helper.
    m_polkit.refreshStatus();
    QJsonObject polkitObj;
    polkitObj.insert(QStringLiteral("available"), m_polkit.isPolkitAvailable());
    polkitObj.insert(QStringLiteral("summary"), m_polkit.statusSummary());
    polkitObj.insert(QStringLiteral("source"), QStringLiteral("org.freedesktop.PolicyKit1"));
    root.insert(QStringLiteral("polkit"), polkitObj);

    // 4. Transparent check rollup and findings without invented opaque scores.
    const QJsonObject selinux = root.value(QStringLiteral("selinux")).toObject();
    const QJsonObject firewall = root.value(QStringLiteral("firewall")).toObject();
    const QJsonObject storage = root.value(QStringLiteral("storage")).toObject();
    const QJsonObject boot = root.value(QStringLiteral("boot")).toObject();
    const QJsonObject updates = root.value(QStringLiteral("updates")).toObject();

    const QString selState = selinux.value(QStringLiteral("state")).toString();
    const QString avcState = selinux.value(QStringLiteral("avcState")).toString();
    const QString fwState = firewall.value(QStringLiteral("state")).toString();
    const QString storState = storage.value(QStringLiteral("state")).toString();
    const QString sbState = boot.value(QStringLiteral("secureBootState")).toString();
    const QString tpmState = boot.value(QStringLiteral("tpmState")).toString();
    const QString updState = updates.value(QStringLiteral("state")).toString();

    int enabledCount = 0;
    int warningCount = 0;
    int disabledCount = 0;
    int unavailableCount = 0;
    int unsupportedCount = 0;
    int permissionDeniedCount = 0;

    const QStringList coreStates = {
        selState, avcState, fwState, storState, sbState, tpmState, updState, portalState,
    };
    for (const QString& st : coreStates) {
        tallyState(st,
                   enabledCount,
                   warningCount,
                   disabledCount,
                   unavailableCount,
                   unsupportedCount,
                   permissionDeniedCount);
    }

    QJsonArray findings;
    addFinding(findings,
               QStringLiteral("SELinux"),
               selState,
               selinux.value(QStringLiteral("explanation")).toString(),
               selinux.value(QStringLiteral("source")).toString());
    addFinding(findings,
               QStringLiteral("SELinux AVC Audit"),
               avcState,
               selinux.value(QStringLiteral("avcSummary")).toString(),
               QStringLiteral("/var/log/audit/audit.log / ausearch"));
    addFinding(findings,
               QStringLiteral("Firewall"),
               fwState,
               firewall.value(QStringLiteral("detail")).toString(),
               firewall.value(QStringLiteral("source")).toString());
    addFinding(findings,
               QStringLiteral("Disk Encryption"),
               storState,
               storage.value(QStringLiteral("summary")).toString(),
               storage.value(QStringLiteral("source")).toString());
    addFinding(findings,
               QStringLiteral("Secure Boot"),
               sbState,
               boot.value(QStringLiteral("secureBootSummary")).toString(),
               boot.value(QStringLiteral("secureBootSource")).toString());
    addFinding(findings,
               QStringLiteral("TPM"),
               tpmState,
               boot.value(QStringLiteral("tpmSummary")).toString(),
               boot.value(QStringLiteral("tpmSource")).toString());
    addFinding(findings,
               QStringLiteral("Security Updates"),
               updState,
               updates.value(QStringLiteral("summary")).toString(),
               updates.value(QStringLiteral("source")).toString());
    addFinding(findings,
               QStringLiteral("XDG Desktop Portal"),
               portalState,
               portalSummary,
               QStringLiteral("org.freedesktop.portal.Desktop (session D-Bus)"));

    QString overallState = QStringLiteral("Enabled");
    if (warningCount > 0 || selState != QLatin1String("Enabled") || fwState != QLatin1String("Enabled")) {
        overallState = (unavailableCount >= coreStates.size() / 2 && disabledCount == 0 && warningCount == 0)
                           ? QStringLiteral("Unavailable")
                           : QStringLiteral("Warning");
    }

    const QString overallSummary = QStringLiteral(
                                       "%1 enabled · %2 warning · %3 disabled · %4 unavailable · %5 unsupported · %6 permission denied (%7 checks)")
                                       .arg(enabledCount)
                                       .arg(warningCount)
                                       .arg(disabledCount)
                                       .arg(unavailableCount)
                                       .arg(unsupportedCount)
                                       .arg(permissionDeniedCount)
                                       .arg(coreStates.size());

    QJsonObject summary;
    summary.insert(QStringLiteral("overallState"), overallState);
    summary.insert(QStringLiteral("overallSummary"), overallSummary);
    summary.insert(QStringLiteral("enabledCount"), enabledCount);
    summary.insert(QStringLiteral("warningCount"), warningCount);
    summary.insert(QStringLiteral("disabledCount"), disabledCount);
    summary.insert(QStringLiteral("unavailableCount"), unavailableCount);
    summary.insert(QStringLiteral("unsupportedCount"), unsupportedCount);
    summary.insert(QStringLiteral("permissionDeniedCount"), permissionDeniedCount);
    summary.insert(QStringLiteral("totalChecks"), coreStates.size());
    summary.insert(QStringLiteral("assessedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    root.insert(QStringLiteral("summary"), summary);
    root.insert(QStringLiteral("findings"), findings);

    json = QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QString SecurityService::prepareSecurityAction(const QString& actionId,
                                               QString& errorNameOut,
                                               QString& errorMsgOut,
                                               const QString& callerBusName) {
    const QString trimmed = actionId.trimmed();
    if (!isSupportedPreparedAction(trimmed)) {
        errorNameOut = QStringLiteral("org.novaos.Security1.Error.InvalidAction");
        errorMsgOut = QStringLiteral("Unsupported security action '%1'.").arg(actionId);
        return {};
    }

    m_polkit.refreshStatus();
    const auto auth = m_polkit.checkCallerAction(trimmed, m_serviceBus, callerBusName, false);
    if (auth != nova::appkit::PolkitHelper::AuthResult::Authorized) {
        switch (auth) {
        case nova::appkit::PolkitHelper::AuthResult::ServiceUnavailable:
            errorNameOut = QStringLiteral("org.novaos.Security1.Error.PolkitUnavailable");
            errorMsgOut = QStringLiteral("Polkit authority unavailable: %1").arg(m_polkit.statusSummary());
            break;
        case nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid:
            errorNameOut = QStringLiteral("org.novaos.Security1.Error.InvalidCaller");
            errorMsgOut = m_polkit.lastAuthError().isEmpty()
                              ? QStringLiteral("Caller D-Bus identity could not be verified.")
                              : m_polkit.lastAuthError();
            break;
        case nova::appkit::PolkitHelper::AuthResult::NeedsAuthOrAuthorized:
            errorNameOut = QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
            errorMsgOut = QStringLiteral("Polkit authentication challenge required for '%1'.").arg(trimmed);
            break;
        case nova::appkit::PolkitHelper::AuthResult::Denied:
        default:
            errorNameOut = QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
            errorMsgOut = QStringLiteral("Polkit authorization denied for '%1'.").arg(trimmed);
            break;
        }
        return {};
    }

    return QStringLiteral(
               "Polkit check succeeded for %1; live security posture mutation remains read-only in Nova Security Center Foundation.")
        .arg(trimmed);
}

}  // namespace nova::security
