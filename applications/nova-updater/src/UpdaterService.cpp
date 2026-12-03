#include "UpdaterService.h"

#include <nova/appkit/NovaRuntimePaths.h>

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace nova::updater {

namespace {

const QString kObjPath = QStringLiteral("/org/novaos/Updater");
const QString kDnfDaemonService = QStringLiteral("org.rpm.dnf.v0");
const QString kDnfDaemonPath = QStringLiteral("/org/rpm/dnf/v0");
const QString kDnfOfflineIface = QStringLiteral("org.rpm.dnf.v0.Offline");
const QString kPolkitRefreshAction = QStringLiteral("org.novaos.updater.refresh-metadata");
const QString kPolkitSnapshotAction = QStringLiteral("org.novaos.updater.manage-snapshots");
const QString kPolkitRollbackAction = QStringLiteral("org.novaos.updater.rollback");

bool isValidSnapshotIdArg(const QString& snapshotId) {
    if (snapshotId.isEmpty() || snapshotId.size() > 16) {
        return false;
    }
    for (const QChar ch : snapshotId) {
        if (!ch.isDigit()) {
            return false;
        }
    }
    return snapshotId.toULongLong() > 0;
}

bool isValidRpmPath(const QString& rpmPath) {
    if (rpmPath.isEmpty() || rpmPath.size() > 1024 || !rpmPath.endsWith(QLatin1String(".rpm"))) {
        return false;
    }
    if (rpmPath.contains(QLatin1String(".."))) {
        return false;
    }
    for (const QChar ch : rpmPath) {
        if (ch == QLatin1Char('\n') || ch == QLatin1Char('\r') || ch.unicode() < 32) {
            return false;
        }
    }
    const QFileInfo fi(rpmPath);
    if (!fi.isAbsolute() || !fi.exists() || fi.isSymLink() || !fi.isFile()) {
        return false;
    }
    return fi.canonicalFilePath() == QDir::cleanPath(rpmPath);
}

}  // namespace

UpdaterDbusAdaptor::UpdaterDbusAdaptor(UpdaterService* parent)
    : QDBusAbstractAdaptor(parent), m_service(parent) {}

QString UpdaterDbusAdaptor::GetStatusJson() {
    if (m_service == nullptr) {
        return QStringLiteral("{}");
    }
    const QString json = m_service->collectStatusJson();
    emit StatusUpdated(json);
    return json;
}

QString UpdaterDbusAdaptor::RefreshMetadata(const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString result = m_service->refreshMetadata(errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    emit StatusUpdated(result);
    m_service->serviceBus().send(message.createReply(result));
    return result;
}

QString UpdaterDbusAdaptor::PlanSnapshotAction(const QString& action,
                                                 const QString& snapshotId,
                                                 const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString result = m_service->planSnapshotAction(action, snapshotId, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    m_service->serviceBus().send(message.createReply(result));
    return result;
}

QString UpdaterDbusAdaptor::VerifyRpmPackage(const QString& rpmPath, const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString result = m_service->verifyRpmPackage(rpmPath, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    m_service->serviceBus().send(message.createReply(result));
    return result;
}

UpdaterService::UpdaterService(const QDBusConnection& serviceBus,
                               const QDBusConnection& systemBus,
                               QString updaterdExecutable,
                               QObject* parent)
    : QObject(parent),
      m_serviceBus(serviceBus),
      m_systemBus(systemBus),
      m_updaterdExecutable(std::move(updaterdExecutable)),
      m_polkit(systemBus) {
    m_adaptor = new UpdaterDbusAdaptor(this);
}

UpdaterService::~UpdaterService() {
    stopService();
}

bool UpdaterService::startService(const QString& serviceName) {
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
    recordAuditEvent(QStringLiteral("Updater service started on D-Bus"));
    return true;
}

void UpdaterService::stopService() {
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

void UpdaterService::setWorkerTimeoutMs(int timeoutMs) {
    m_workerTimeoutMs = qBound(200, timeoutMs, 30000);
}

QString UpdaterService::resolveUpdaterdBinary() const {
    QString devFallback;
#ifdef NOVA_UPDATERD_EXECUTABLE
    devFallback = QString::fromUtf8(NOVA_UPDATERD_EXECUTABLE);
#endif
    return nova::appkit::resolveNovaExecutable(
        QStringLiteral("nova-updaterd"), m_updaterdExecutable, devFallback);
}

bool UpdaterService::ensureInteractiveWorker() {
    if (m_workerProc.state() == QProcess::Running) {
        return true;
    }
    const QString bin = resolveUpdaterdBinary();
    if (bin.isEmpty()) {
        return false;
    }
    m_workerProc.setProcessChannelMode(QProcess::SeparateChannels);
    m_workerProc.start(bin, {QStringLiteral("--interactive")});
    return m_workerProc.waitForStarted(2000);
}

void UpdaterService::restartInteractiveWorker() {
    if (m_workerProc.state() != QProcess::NotRunning) {
        m_workerProc.kill();
        m_workerProc.waitForFinished(400);
    }
    ensureInteractiveWorker();
}

void UpdaterService::recordAuditEvent(const QString& event) {
    const QString ts = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    m_auditTrail.prepend(QStringLiteral("[%1] %2").arg(ts, event));
    while (m_auditTrail.size() > 50) {
        m_auditTrail.removeLast();
    }
}

QByteArray UpdaterService::queryWorkerLine(const QByteArray& command, bool& timedOutOrFailed) {
    timedOutOrFailed = false;
    if (!ensureInteractiveWorker()) {
        timedOutOrFailed = true;
        return {};
    }

    if (m_workerProc.bytesAvailable() > 0) {
        m_workerProc.readAllStandardOutput();
    }
    (void)m_workerProc.readAllStandardError();

    if (m_workerProc.bytesToWrite() == 0) {
        m_workerProc.write(command);
        m_workerProc.waitForBytesWritten(500);
    }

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
            timedOutOrFailed = true;
            return {};
        }
    }
    (void)m_workerProc.readAllStandardError();

    if (!m_workerProc.canReadLine()) {
        restartInteractiveWorker();
        timedOutOrFailed = true;
        return {};
    }
    return m_workerProc.readLine().trimmed();
}

QString UpdaterService::collectStatusJson() {
    bool failed = false;
    const QByteArray line = queryWorkerLine("ASSESS\n", failed);
    if (failed || line.isEmpty()) {
        return QStringLiteral("{}");
    }

    const QJsonDocument parsed = QJsonDocument::fromJson(line);
    if (!parsed.isObject() || !parsed.object().contains(QStringLiteral("dnf"))) {
        restartInteractiveWorker();
        return QStringLiteral("{}");
    }

    QString json = QString::fromUtf8(line);
    enrichStatusJson(json);
    return json;
}

void UpdaterService::enrichStatusJson(QString& json) {
    QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject()) {
        return;
    }
    QJsonObject root = doc.object();

    // Overlay live system D-Bus org.rpm.dnf.v0 (dnf5daemon-server) availability cleanly.
    bool dnfDaemonAvailable = false;
    bool offlinePendingDbus = false;
    QString dnfDaemonDetail = QStringLiteral("org.rpm.dnf.v0 system service inactive (using read-only DNF5 JSON/RPM inspection)");
    if (m_systemBus.isConnected() && m_systemBus.interface() != nullptr &&
        m_systemBus.interface()->isServiceRegistered(kDnfDaemonService).value()) {
        dnfDaemonAvailable = true;
        dnfDaemonDetail = QStringLiteral("org.rpm.dnf.v0 (dnf5daemon-server) registered on system D-Bus");
        QDBusInterface offlineIface(kDnfDaemonService, kDnfDaemonPath, kDnfOfflineIface, m_systemBus);
        const QDBusMessage msg = offlineIface.call(QStringLiteral("get_status"));
        if (msg.type() == QDBusMessage::ReplyMessage && !msg.arguments().isEmpty()) {
            offlinePendingDbus = msg.arguments().first().toBool();
            if (offlinePendingDbus) {
                QJsonObject dnfObj = root.value(QStringLiteral("dnf")).toObject();
                dnfObj.insert(QStringLiteral("pendingOfflineStaged"), true);
                root.insert(QStringLiteral("dnf"), dnfObj);
            }
        }
    }

    m_polkit.refreshStatus();
    QJsonObject polkitObj;
    polkitObj.insert(QStringLiteral("available"), m_polkit.isPolkitAvailable());
    polkitObj.insert(QStringLiteral("summary"), m_polkit.statusSummary());
    polkitObj.insert(QStringLiteral("source"), QStringLiteral("org.freedesktop.PolicyKit1"));

    QJsonObject serviceObj;
    serviceObj.insert(QStringLiteral("assessedAt"),
                      QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    serviceObj.insert(QStringLiteral("dnfDaemonAvailable"), dnfDaemonAvailable);
    serviceObj.insert(QStringLiteral("dnfDaemonDetail"), dnfDaemonDetail);
    serviceObj.insert(QStringLiteral("offlinePendingDbus"), offlinePendingDbus);
    serviceObj.insert(QStringLiteral("auditTrail"), QJsonArray::fromStringList(m_auditTrail));

    root.insert(QStringLiteral("polkit"), polkitObj);
    root.insert(QStringLiteral("service"), serviceObj);

    json = QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QString UpdaterService::refreshMetadata(QString& errorNameOut,
                                        QString& errorMsgOut,
                                        const QString& callerBusName) {
    m_polkit.refreshStatus();
    const auto auth =
        m_polkit.checkCallerAction(kPolkitRefreshAction, m_serviceBus, callerBusName, true);
    if (auth != nova::appkit::PolkitHelper::AuthResult::Authorized) {
        switch (auth) {
        case nova::appkit::PolkitHelper::AuthResult::ServiceUnavailable:
            recordAuditEvent(QStringLiteral("Polkit unavailable during refresh-metadata"));
            errorNameOut = QStringLiteral("org.novaos.Updater1.Error.PolkitUnavailable");
            errorMsgOut = QStringLiteral("Polkit authority unavailable: %1").arg(m_polkit.statusSummary());
            break;
        case nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid:
            recordAuditEvent(QStringLiteral("Invalid caller identity during refresh-metadata"));
            errorNameOut = QStringLiteral("org.novaos.Updater1.Error.InvalidCaller");
            errorMsgOut = m_polkit.lastAuthError().isEmpty()
                              ? QStringLiteral("Caller D-Bus identity could not be verified.")
                              : m_polkit.lastAuthError();
            break;
        case nova::appkit::PolkitHelper::AuthResult::NeedsAuthOrAuthorized:
            recordAuditEvent(QStringLiteral("Polkit authentication required during refresh-metadata"));
            errorNameOut = QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
            errorMsgOut = QStringLiteral("Polkit authentication did not complete for '%1'.").arg(kPolkitRefreshAction);
            break;
        case nova::appkit::PolkitHelper::AuthResult::Denied:
        default:
            recordAuditEvent(QStringLiteral("Polkit denied refresh-metadata"));
            errorNameOut = QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
            errorMsgOut = QStringLiteral("Polkit authorization denied for '%1'.").arg(kPolkitRefreshAction);
            break;
        }
        return {};
    }

    recordAuditEvent(QStringLiteral("Polkit authorized read-only metadata re-inspection"));
    return collectStatusJson();
}

QString UpdaterService::planSnapshotAction(const QString& action,
                                           const QString& snapshotId,
                                           QString& errorNameOut,
                                           QString& errorMsgOut,
                                           const QString& callerBusName) {
    const QString act = action.trimmed();
    const bool validAction = act == QLatin1String("preview-pre-update") ||
                             act == QLatin1String("preview-retention") ||
                             act == QLatin1String("plan-rollback");
    if (!validAction) {
        errorNameOut = QStringLiteral("org.novaos.Updater1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Unsupported snapshot action '%1'.").arg(action);
        return {};
    }

    if (act == QLatin1String("plan-rollback") && !isValidSnapshotIdArg(snapshotId)) {
        errorNameOut = QStringLiteral("org.novaos.Updater1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid target snapshot ID '%1'.").arg(snapshotId);
        return {};
    }

    m_polkit.refreshStatus();
    const QString requiredPerm =
        (act == QLatin1String("plan-rollback")) ? kPolkitRollbackAction : kPolkitSnapshotAction;
    const auto auth =
        m_polkit.checkCallerAction(requiredPerm, m_serviceBus, callerBusName, true);
    if (auth != nova::appkit::PolkitHelper::AuthResult::Authorized) {
        switch (auth) {
        case nova::appkit::PolkitHelper::AuthResult::ServiceUnavailable:
            errorNameOut = QStringLiteral("org.novaos.Updater1.Error.PolkitUnavailable");
            errorMsgOut = QStringLiteral("Polkit authority unavailable: %1").arg(m_polkit.statusSummary());
            break;
        case nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid:
            recordAuditEvent(QStringLiteral("Invalid caller identity during action: %1").arg(act));
            errorNameOut = QStringLiteral("org.novaos.Updater1.Error.InvalidCaller");
            errorMsgOut = m_polkit.lastAuthError().isEmpty()
                              ? QStringLiteral("Caller D-Bus identity could not be verified.")
                              : m_polkit.lastAuthError();
            break;
        case nova::appkit::PolkitHelper::AuthResult::NeedsAuthOrAuthorized:
            recordAuditEvent(QStringLiteral("Polkit authentication required for action: %1").arg(act));
            errorNameOut = QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
            errorMsgOut = QStringLiteral("Polkit authentication did not complete for '%1'.").arg(requiredPerm);
            break;
        case nova::appkit::PolkitHelper::AuthResult::Denied:
        default:
            recordAuditEvent(QStringLiteral("Polkit denied action: %1").arg(act));
            errorNameOut = QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
            errorMsgOut = QStringLiteral("Polkit authorization denied for '%1'.").arg(requiredPerm);
            break;
        }
        return {};
    }

    const QString rawStatus = collectStatusJson();
    const QJsonDocument statusDoc = QJsonDocument::fromJson(rawStatus.toUtf8());
    const QJsonObject btrfsObj = statusDoc.object().value(QStringLiteral("btrfs")).toObject();
    const bool btrfsSupported = btrfsObj.value(QStringLiteral("isBtrfsRoot")).toBool() &&
                                btrfsObj.value(QStringLiteral("supportsSafeSnapshot")).toBool();

    if (!btrfsSupported) {
        recordAuditEvent(QStringLiteral("Action '%1' rejected: unsupported filesystem layout").arg(act));
        errorNameOut = QStringLiteral("org.novaos.Updater1.Error.Unsupported");
        errorMsgOut = btrfsObj.value(QStringLiteral("readinessDetail")).toString();
        return {};
    }

    if (act == QLatin1String("plan-rollback")) {
        const qint64 targetId = snapshotId.toLongLong();
        const QJsonArray snaps = btrfsObj.value(QStringLiteral("snapshots")).toArray();
        bool found = false;
        bool healthy = false;
        bool isProtectedOrActive = false;
        for (const QJsonValue& v : snaps) {
            const QJsonObject s = v.toObject();
            if (s.value(QStringLiteral("id")).toInteger() == targetId) {
                found = true;
                healthy = s.value(QStringLiteral("healthy")).toBool(false);
                isProtectedOrActive = s.value(QStringLiteral("isActive")).toBool() ||
                                      s.value(QStringLiteral("protectsUserData")).toBool();
                break;
            }
        }
        if (!found || !healthy || isProtectedOrActive) {
            errorNameOut = QStringLiteral("org.novaos.Updater1.Error.InvalidSnapshot");
            if (!found) {
                errorMsgOut = QStringLiteral("Target snapshot #%1 not found.").arg(targetId);
            } else if (!healthy) {
                errorMsgOut = QStringLiteral("Refusing rollback targeting unhealthy snapshot #%1.").arg(targetId);
            } else {
                errorMsgOut = QStringLiteral("Refusing rollback targeting active root or user data subvolume.");
            }
            return {};
        }
        recordAuditEvent(QStringLiteral("Validated dry-run rollback plan for snapshot #%1").arg(targetId));
        return QStringLiteral(
                   "Rollback plan validated via Polkit for snapshot #%1 (@home user data preserved); automated BLS switching remains read-only until Phase 5/7.")
            .arg(targetId);
    }

    recordAuditEvent(QStringLiteral("Evaluated read-only snapshot policy: %1").arg(act));
    return QStringLiteral(
               "Polkit check confirmed for %1 (%2); host snapshots remain untouched in this read-only foundation milestone.")
        .arg(act, btrfsObj.value(QStringLiteral("readinessState")).toString());
}

QString UpdaterService::verifyRpmPackage(const QString& rpmPath,
                                         QString& errorNameOut,
                                         QString& errorMsgOut,
                                         const QString& callerBusName) {
    if (!m_polkit.verifyCallerIdentity(m_serviceBus, callerBusName, nullptr, nullptr, nullptr, &errorMsgOut)) {
        errorNameOut = QStringLiteral("org.novaos.Updater1.Error.InvalidCaller");
        return {};
    }

    const QString cleaned = rpmPath.trimmed();
    if (!isValidRpmPath(cleaned) || QFileInfo(cleaned).fileName().startsWith(QLatin1Char('-'))) {
        errorNameOut = QStringLiteral("org.novaos.Updater1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid or missing local .rpm file path.");
        return {};
    }

    bool failed = false;
    const QByteArray cmd = QStringLiteral("VERIFY_RPM %1\n").arg(cleaned).toUtf8();
    const QByteArray line = queryWorkerLine(cmd, failed);
    if (failed || line.isEmpty()) {
        errorNameOut = QStringLiteral("org.novaos.Updater1.Error.WorkerFailed");
        errorMsgOut = QStringLiteral("Updater worker timed out or failed verifying RPM signature.");
        return {};
    }

    const QJsonDocument parsed = QJsonDocument::fromJson(line);
    if (!parsed.isObject() || !parsed.object().contains(QStringLiteral("state"))) {
        restartInteractiveWorker();
        errorNameOut = QStringLiteral("org.novaos.Updater1.Error.WorkerFailed");
        errorMsgOut = QStringLiteral("Malformed RPM verification payload from worker.");
        return {};
    }

    recordAuditEvent(QStringLiteral("Verified RPM signature: %1 -> %2")
                         .arg(QFileInfo(cleaned).fileName(),
                              parsed.object().value(QStringLiteral("state")).toString()));
    return QString::fromUtf8(line);
}

}  // namespace nova::updater
