#include "BackupService.h"

#include <nova/appkit/NovaRuntimePaths.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <strings.h>
#include <unistd.h>

namespace nova::backup {

namespace {

const QString kObjPath = QStringLiteral("/org/novaos/Backup");
const QString kPolkitPrivilegedTarget = QStringLiteral("org.novaos.backup.privileged-target");
const QString kPolkitRestoreSystem = QStringLiteral("org.novaos.backup.restore-system");
const QString kPolkitSchedule = QStringLiteral("org.novaos.backup.manage-schedule");

QString makeRestorePreviewKey(const QString& callerBusName,
                              const QString& destDir,
                              const QString& backupId,
                              const QString& filterRel,
                              const QString& targetDir) {
    const QString cleanDest = QDir::cleanPath(destDir);
    const QString cleanTarget = targetDir.trimmed().isEmpty() ? QString() : QDir::cleanPath(targetDir);
    return QStringLiteral("%1\n%2\n%3\n%4\n%5")
        .arg(callerBusName, cleanDest, backupId, filterRel.trimmed(), cleanTarget);
}

bool hasControlOrTraversal(const QString& s) {
    if (s.contains(QLatin1String(".."))) {
        return true;
    }
    for (const QChar ch : s) {
        if (ch.unicode() < 32) {
            return true;
        }
    }
    return false;
}

bool isProtectedSystemTarget(const QString& cleaned) {
    static const QStringList kExactForbidden = {
        QStringLiteral("/"),      QStringLiteral("/boot"), QStringLiteral("/usr"),
        QStringLiteral("/etc"),   QStringLiteral("/proc"), QStringLiteral("/sys"),
        QStringLiteral("/dev"),   QStringLiteral("/run"),  QStringLiteral("/var/lib"),
        QStringLiteral("/bin"),   QStringLiteral("/sbin"), QStringLiteral("/lib"),
        QStringLiteral("/lib64"),
    };
    if (kExactForbidden.contains(cleaned)) {
        return true;
    }
    static const QStringList kPrefixForbidden = {
        QStringLiteral("/boot/"),    QStringLiteral("/usr/"),  QStringLiteral("/etc/"),
        QStringLiteral("/proc/"),    QStringLiteral("/sys/"),  QStringLiteral("/dev/"),
        QStringLiteral("/var/lib/"), QStringLiteral("/bin/"),  QStringLiteral("/sbin/"),
        QStringLiteral("/lib/"),     QStringLiteral("/lib64/"),
    };
    for (const QString& prefix : kPrefixForbidden) {
        if (cleaned.startsWith(prefix)) {
            return true;
        }
    }
    return false;
}

QString resolveCanonicalOrAncestor(const QString& path) {
    QString probe = QDir::cleanPath(path);
    for (int hop = 0; hop < 16; ++hop) {
        QFileInfo fi(probe);
        if (fi.isSymLink()) {
            QString target = fi.symLinkTarget();
            if (target.isEmpty()) {
                break;
            }
            if (!target.startsWith(QLatin1Char('/'))) {
                target = QDir::cleanPath(fi.dir().absoluteFilePath(target));
            } else {
                target = QDir::cleanPath(target);
            }
            probe = target;
            continue;
        }
        if (fi.exists()) {
            const QString canon = fi.canonicalFilePath();
            if (!canon.isEmpty()) {
                return canon;
            }
        }
        break;
    }

    QFileInfo finalInfo(probe);
    if (finalInfo.exists()) {
        const QString canon = finalInfo.canonicalFilePath();
        if (!canon.isEmpty()) {
            return canon;
        }
    }

    // Target doesn't exist yet: walk nearest existing ancestor to canonicalize, then re-append tail.
    QStringList tailParts;
    QString cur = probe;
    for (int i = 0; i < 64 && !cur.isEmpty() && cur != QLatin1String("/"); ++i) {
        QFileInfo cfi(cur);
        if (cfi.exists()) {
            const QString cpath = cfi.canonicalFilePath();
            if (!cpath.isEmpty()) {
                QString rebuilt = cpath;
                for (qsizetype t = tailParts.size() - 1; t >= 0; --t) {
                    if (!rebuilt.endsWith(QLatin1Char('/'))) {
                        rebuilt.append(QLatin1Char('/'));
                    }
                    rebuilt.append(tailParts.at(t));
                }
                return QDir::cleanPath(rebuilt);
            }
            break;
        }
        const int slash = cur.lastIndexOf(QLatin1Char('/'));
        if (slash <= 0) {
            break;
        }
        tailParts.append(cur.mid(slash + 1));
        cur = cur.left(slash);
    }
    return probe;
}

bool isValidAbsSafePath(const QString& p) {
    if (p.isEmpty() || p.size() > 2048 || !p.startsWith(QLatin1Char('/')) || hasControlOrTraversal(p)) {
        return false;
    }
    const QString cleaned = QDir::cleanPath(p);
    if (isProtectedSystemTarget(cleaned)) {
        return false;
    }
    const QString resolved = resolveCanonicalOrAncestor(cleaned);
    return !isProtectedSystemTarget(resolved);
}

bool isValidBackupId(const QString& id) {
    if (id.isEmpty() || id.size() > 64 || id.startsWith(QLatin1Char('.'))) {
        return false;
    }
    for (const QChar ch : id) {
        if (!ch.isLetterOrNumber() && ch != QLatin1Char('-') && ch != QLatin1Char('_')) {
            return false;
        }
    }
    return true;
}

bool isUserOwnedTmpSubpath(const QString& p, const QString& tmpRoot) {
    if (tmpRoot.isEmpty() || p == tmpRoot || !p.startsWith(tmpRoot + QLatin1Char('/'))) {
        return false;
    }
    const quint32 myUid = static_cast<quint32>(::geteuid());
    QString cur = p;
    while (!cur.isEmpty() && cur != tmpRoot && cur != QLatin1String("/")) {
        const QFileInfo fi(cur);
        if (fi.exists()) {
            return !fi.isSymLink() && fi.ownerId() == myUid;
        }
        const int slash = cur.lastIndexOf(QLatin1Char('/'));
        if (slash <= 0) {
            break;
        }
        cur = cur.left(slash);
    }
    return false;
}

bool requiresPolkitForPath(const QString& path) {
    const QString cleaned = QDir::cleanPath(path);
    const QString canon = resolveCanonicalOrAncestor(cleaned);
    const QString homeCanon = QFileInfo(QDir::homePath()).canonicalFilePath();
    const QString home = homeCanon.isEmpty() ? QDir::cleanPath(QDir::homePath()) : homeCanon;
    const QString tmpCanon = QFileInfo(QDir::tempPath()).canonicalFilePath();
    const QString tmp = tmpCanon.isEmpty() ? QDir::cleanPath(QDir::tempPath()) : tmpCanon;
    auto isUserLocal = [&](const QString& p) {
        const bool underHome = !home.isEmpty() && (p == home || p.startsWith(home + QLatin1Char('/')));
        const bool underUserTmp = isUserOwnedTmpSubpath(p, tmp);
        return underHome || underUserTmp;
    };
    return !(isUserLocal(cleaned) && isUserLocal(canon));
}

void scrubBytes(QByteArray& bytes) {
    if (!bytes.isEmpty()) {
        explicit_bzero(bytes.data(), static_cast<size_t>(bytes.size()));
        bytes.clear();
    }
}

bool isValidPreviewTokenFormat(const QString& token) {
    if (token.size() != 64) {
        return false;
    }
    for (const QChar ch : token) {
        const ushort u = ch.unicode();
        const bool isHexDigit = (u >= '0' && u <= '9') || (u >= 'a' && u <= 'f');
        if (!isHexDigit) {
            return false;
        }
    }
    return true;
}

QByteArray serializeCompact(QJsonObject& obj) {
    QByteArray raw = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    raw.append('\n');
    if (obj.contains(QStringLiteral("passphrase"))) {
        obj.insert(QStringLiteral("passphrase"), QString());
        obj.remove(QStringLiteral("passphrase"));
    }
    return raw;
}

}  // namespace

BackupDbusAdaptor::BackupDbusAdaptor(BackupService* parent)
    : QDBusAbstractAdaptor(parent), m_service(parent) {}

QString BackupDbusAdaptor::GetDashboardJson(const QString& destDir, const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return QStringLiteral("{}");
    }
    QString errName;
    QString errMsg;
    const QString json = m_service->getDashboardJson(destDir, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    m_service->serviceBus().send(message.createReply(json));
    return json;
}

QString BackupDbusAdaptor::StartBackup(const QString& destDir,
                                       const QStringList& sources,
                                       const QString& mode,
                                       const QString& passphrase,
                                       const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString res = m_service->runBackupOp(destDir, sources, mode, passphrase, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    emit BackupUpdated(res);
    m_service->serviceBus().send(message.createReply(res));
    return res;
}

QString BackupDbusAdaptor::VerifyBackup(const QString& destDir,
                                        const QString& backupId,
                                        const QString& passphrase,
                                        const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString res = m_service->verifyBackupOp(destDir, backupId, passphrase, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    m_service->serviceBus().send(message.createReply(res));
    return res;
}

QString BackupDbusAdaptor::ListFilesJson(const QString& destDir,
                                         const QString& backupId,
                                         const QString& passphrase,
                                         const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString res = m_service->listFilesOp(destDir, backupId, passphrase, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    m_service->serviceBus().send(message.createReply(res));
    return res;
}

QString BackupDbusAdaptor::PreviewRestore(const QString& destDir,
                                          const QString& backupId,
                                          const QString& filterRel,
                                          const QString& targetDir,
                                          const QString& passphrase,
                                          const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString res = m_service->previewRestoreOp(
        destDir, backupId, filterRel, targetDir, passphrase, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    m_service->serviceBus().send(message.createReply(res));
    return res;
}

QString BackupDbusAdaptor::ExecuteRestore(const QString& destDir,
                                          const QString& backupId,
                                          const QString& filterRel,
                                          const QString& targetDir,
                                          const QString& passphrase,
                                          bool confirmOverwrite,
                                          const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString res = m_service->executeRestoreOp(
        destDir, backupId, filterRel, targetDir, passphrase, confirmOverwrite, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    m_service->serviceBus().send(message.createReply(res));
    return res;
}

QString BackupDbusAdaptor::PruneBackups(const QString& destDir,
                                        int keepCount,
                                        const QString& passphrase,
                                        const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString res = m_service->pruneBackupsOp(destDir, keepCount, passphrase, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    emit BackupUpdated(res);
    m_service->serviceBus().send(message.createReply(res));
    return res;
}

QString BackupDbusAdaptor::SaveScheduleConfig(const QString& frequency,
                                              int customHours,
                                              int keepCount,
                                              bool autoDetect,
                                              const QString& destDir,
                                              const QStringList& sources,
                                              bool paused,
                                              const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString res = m_service->saveScheduleOp(
        frequency, customHours, keepCount, autoDetect, destDir, sources, paused, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    m_service->serviceBus().send(message.createReply(res));
    return res;
}

QString BackupDbusAdaptor::KeyringAction(const QString& action,
                                         const QString& profileId,
                                         const QString& passphrase,
                                         const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString res =
        m_service->keyringActionOp(action, profileId, passphrase, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    m_service->serviceBus().send(message.createReply(res));
    return res;
}

BackupService::BackupService(const QDBusConnection& serviceBus,
                             const QDBusConnection& systemBus,
                             QString backupdExecutable,
                             QObject* parent)
    : QObject(parent),
      m_serviceBus(serviceBus),
      m_systemBus(systemBus),
      m_backupdExecutable(std::move(backupdExecutable)),
      m_polkit(systemBus),
      m_notifier(QStringLiteral("Nova Backup")),
      m_prefs(QStringLiteral("nova-backup")) {
    m_previewClock.start();
    m_adaptor = new BackupDbusAdaptor(this);
}

BackupService::~BackupService() {
    stopService();
}

bool BackupService::startService(const QString& serviceName) {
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
    recordAuditEvent(QStringLiteral("Nova Backup service started on D-Bus"));
    return true;
}

void BackupService::stopService() {
    if (m_workerProc.state() != QProcess::NotRunning) {
        m_workerProc.write("{\"op\":\"quit\"}\n");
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
    m_restorePreviewTokens.clear();
    m_restorePreviewOrder.clear();
    m_requiresFreshPreviewKeys.clear();
}

void BackupService::setWorkerTimeoutMs(int timeoutMs) {
    m_workerTimeoutMs = qBound(200, timeoutMs, 30000);
}

void BackupService::setRestorePreviewTtlMs(qint64 ttlMs) {
    m_restorePreviewTtlMs = qBound(qint64{1}, ttlMs, qint64{3600000});
}

void BackupService::setRestorePreviewMaxEntries(int maxEntries) {
    m_restorePreviewMaxEntries = qBound(1, maxEntries, 1024);
    while (m_restorePreviewTokens.size() > m_restorePreviewMaxEntries &&
           !m_restorePreviewOrder.isEmpty()) {
        const QString evicted = m_restorePreviewOrder.takeFirst();
        m_restorePreviewTokens.remove(evicted);
    }
}

QString BackupService::resolveBackupdBinary() const {
    QString devFallback;
#ifdef NOVA_BACKUPD_EXECUTABLE
    devFallback = QString::fromUtf8(NOVA_BACKUPD_EXECUTABLE);
#endif
    return nova::appkit::resolveNovaExecutable(
        QStringLiteral("nova-backupd"), m_backupdExecutable, devFallback);
}

bool BackupService::ensureInteractiveWorker() {
    if (m_workerProc.state() == QProcess::Running) {
        return true;
    }
    const QString bin = resolveBackupdBinary();
    if (bin.isEmpty()) {
        return false;
    }
    m_workerProc.setProcessChannelMode(QProcess::SeparateChannels);
    m_workerProc.start(bin, {QStringLiteral("--interactive")});
    return m_workerProc.waitForStarted(2000);
}

void BackupService::restartInteractiveWorker() {
    if (m_workerProc.state() != QProcess::NotRunning) {
        m_workerProc.kill();
        m_workerProc.waitForFinished(400);
    }
    ensureInteractiveWorker();
}

void BackupService::recordAuditEvent(const QString& event) {
    const QString ts = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    m_auditTrail.prepend(QStringLiteral("[%1] %2").arg(ts, event));
    while (m_auditTrail.size() > 50) {
        m_auditTrail.removeLast();
    }
}

QByteArray BackupService::queryWorkerJson(const QByteArray& jsonLine, bool& timedOutOrFailed) {
    timedOutOrFailed = false;
    if (jsonLine.size() > 65536) {
        timedOutOrFailed = true;
        return {};
    }
    if (!ensureInteractiveWorker()) {
        timedOutOrFailed = true;
        return {};
    }
    if (m_workerProc.bytesAvailable() > 0) {
        m_workerProc.readAllStandardOutput();
    }
    (void)m_workerProc.readAllStandardError();

    if (m_workerProc.bytesToWrite() == 0) {
        m_workerProc.write(jsonLine);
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
        if (m_workerProc.bytesAvailable() > 2097152) {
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

bool BackupService::verifyUnprivilegedCaller(const QString& callerBusName,
                                             QString& errName,
                                             QString& errMsg) {
    QString identityErr;
    if (!m_polkit.verifyCallerIdentity(
            m_serviceBus, callerBusName, nullptr, nullptr, nullptr, &identityErr)) {
        recordAuditEvent(QStringLiteral("Rejected unverified D-Bus backup caller"));
        errName = QStringLiteral("org.novaos.Backup1.Error.InvalidCaller");
        errMsg = identityErr.isEmpty()
                     ? QStringLiteral("Caller D-Bus identity could not be verified.")
                     : identityErr;
        return false;
    }
    return true;
}

bool BackupService::checkPrivilegedPathPolkit(const QString& path,
                                              const QString& actionId,
                                              QString& errName,
                                              QString& errMsg,
                                              const QString& callerBusName) {
    if (!requiresPolkitForPath(path)) {
        return verifyUnprivilegedCaller(callerBusName, errName, errMsg);
    }
    m_polkit.refreshStatus();
    const auto auth = m_polkit.checkCallerAction(actionId, m_serviceBus, callerBusName, true);
    if (auth != nova::appkit::PolkitHelper::AuthResult::Authorized) {
        switch (auth) {
        case nova::appkit::PolkitHelper::AuthResult::ServiceUnavailable:
            errName = QStringLiteral("org.novaos.Backup1.Error.PolkitUnavailable");
            errMsg = QStringLiteral("Polkit authority unavailable for privileged target '%1'.").arg(path);
            break;
        case nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid:
            recordAuditEvent(QStringLiteral("Rejected invalid caller for privileged target: %1").arg(path));
            errName = QStringLiteral("org.novaos.Backup1.Error.InvalidCaller");
            errMsg = m_polkit.lastAuthError().isEmpty()
                         ? QStringLiteral("Caller D-Bus identity could not be verified.")
                         : m_polkit.lastAuthError();
            break;
        case nova::appkit::PolkitHelper::AuthResult::NeedsAuthOrAuthorized:
            recordAuditEvent(QStringLiteral("Polkit authentication required for path: %1").arg(path));
            errName = QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
            errMsg = QStringLiteral("Polkit authentication did not complete for '%1'.").arg(actionId);
            break;
        case nova::appkit::PolkitHelper::AuthResult::Denied:
        default:
            recordAuditEvent(QStringLiteral("Polkit denied privileged backup path: %1").arg(path));
            errName = QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
            errMsg = QStringLiteral("Polkit authorization denied for '%1'.").arg(actionId);
            break;
        }
        return false;
    }
    return true;
}

void BackupService::enrichDashboard(QString& json) {
    QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject()) {
        return;
    }
    QJsonObject root = doc.object();

    // Inject non-secret persisted schedule preferences (no passwords stored!)
    QJsonObject sched = root.value(QStringLiteral("schedule")).toObject();
    sched.insert(QStringLiteral("frequency"),
                 m_prefs.value(QStringLiteral("schedule/frequency"), QStringLiteral("Manual")).toString());
    sched.insert(QStringLiteral("customHours"),
                 m_prefs.value(QStringLiteral("schedule/customHours"), 24).toInt());
    sched.insert(QStringLiteral("keepCount"),
                 m_prefs.value(QStringLiteral("schedule/keepCount"), 5).toInt());
    sched.insert(QStringLiteral("autoDetectDestination"),
                 m_prefs.value(QStringLiteral("schedule/autoDetect"), true).toBool());
    sched.insert(QStringLiteral("destinationPath"),
                 m_prefs.value(QStringLiteral("schedule/destPath"), QString()).toString());
    sched.insert(QStringLiteral("pauseRequested"),
                 m_prefs.value(QStringLiteral("schedule/paused"), false).toBool());
    sched.insert(QStringLiteral("sources"),
                 QJsonArray::fromStringList(
                     m_prefs.value(QStringLiteral("schedule/sources"), QStringList{}).toStringList()));
    root.insert(QStringLiteral("schedule"), sched);

    m_polkit.refreshStatus();
    QJsonObject pk;
    pk.insert(QStringLiteral("available"), m_polkit.isPolkitAvailable());
    pk.insert(QStringLiteral("summary"), m_polkit.statusSummary());
    root.insert(QStringLiteral("polkit"), pk);
    root.insert(QStringLiteral("auditTrail"), QJsonArray::fromStringList(m_auditTrail));
    root.insert(QStringLiteral("lastNotification"), m_notifier.lastNotificationSummary());

    json = QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QString BackupService::getDashboardJson(const QString& destDir,
                                        QString& errorNameOut,
                                        QString& errorMsgOut,
                                        const QString& callerBusName) {
    const QString cleanedDest =
        destDir.isEmpty() ? QString() : QDir::cleanPath(destDir.trimmed());
    if (!cleanedDest.isEmpty()) {
        if (!isValidAbsSafePath(cleanedDest)) {
            errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
            errorMsgOut = QStringLiteral("Invalid or protected backup destination path.");
            return {};
        }
        if (!checkPrivilegedPathPolkit(
                cleanedDest, kPolkitPrivilegedTarget, errorNameOut, errorMsgOut, callerBusName)) {
            return {};
        }
    } else if (!verifyUnprivilegedCaller(callerBusName, errorNameOut, errorMsgOut)) {
        return {};
    }

    QJsonObject req;
    req.insert(QStringLiteral("op"), QStringLiteral("dashboard"));
    req.insert(QStringLiteral("destDir"), cleanedDest);
    req.insert(QStringLiteral("frequency"),
               m_prefs.value(QStringLiteral("schedule/frequency"), QStringLiteral("Manual")).toString());
    req.insert(QStringLiteral("keepCount"),
               m_prefs.value(QStringLiteral("schedule/keepCount"), 5).toInt());

    bool failed = false;
    QByteArray payload = serializeCompact(req);
    const QByteArray line = queryWorkerJson(payload, failed);
    scrubBytes(payload);
    if (failed || line.isEmpty()) {
        return QStringLiteral("{}");
    }
    const QJsonDocument parsed = QJsonDocument::fromJson(line);
    if (!parsed.isObject() || !parsed.object().value(QStringLiteral("ok")).toBool()) {
        return QStringLiteral("{}");
    }
    QString json = QString::fromUtf8(line);
    enrichDashboard(json);
    return json;
}

QString BackupService::runBackupOp(const QString& destDir,
                                   const QStringList& sources,
                                   const QString& mode,
                                   const QString& passphrase,
                                   QString& errorNameOut,
                                   QString& errorMsgOut,
                                   const QString& callerBusName) {
    if (!isValidAbsSafePath(destDir) || passphrase.size() > 4096) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid or forbidden backup destination path or passphrase.");
        return {};
    }
    if (sources.isEmpty() || sources.size() > 256) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid backup source list size.");
        return {};
    }
    for (const QString& s : sources) {
        if (!isValidAbsSafePath(s)) {
            errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
            errorMsgOut = QStringLiteral("Invalid or forbidden source path '%1'.").arg(s);
            return {};
        }
        if (!checkPrivilegedPathPolkit(s, kPolkitPrivilegedTarget, errorNameOut, errorMsgOut, callerBusName)) {
            return {};
        }
    }
    if (!checkPrivilegedPathPolkit(destDir, kPolkitPrivilegedTarget, errorNameOut, errorMsgOut, callerBusName)) {
        return {};
    }

    const QString canonicalMode =
        (mode == QLatin1String("Full")) ? QStringLiteral("Full") : QStringLiteral("Incremental");
    QJsonObject req;
    req.insert(QStringLiteral("op"), QStringLiteral("run_backup"));
    req.insert(QStringLiteral("destDir"), QDir::cleanPath(destDir));
    req.insert(QStringLiteral("mode"), canonicalMode);
    req.insert(QStringLiteral("sources"), QJsonArray::fromStringList(sources));
    if (!passphrase.isEmpty()) {
        req.insert(QStringLiteral("passphrase"), passphrase);
    }

    bool failed = false;
    QByteArray payload = serializeCompact(req);
    const QByteArray line = queryWorkerJson(payload, failed);
    scrubBytes(payload);
    if (failed || line.isEmpty()) {
        m_notifier.sendNotification(QStringLiteral("Nova Backup Failed"),
                                    QStringLiteral("Backup worker timed out or crashed."));
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.WorkerFailed");
        errorMsgOut = QStringLiteral("Backup worker timed out or crashed.");
        return {};
    }

    const QJsonObject obj = QJsonDocument::fromJson(line).object();
    if (!obj.value(QStringLiteral("ok")).toBool()) {
        const QString err = obj.value(QStringLiteral("error")).toString(QStringLiteral("Backup failed"));
        recordAuditEvent(QStringLiteral("Backup failed (%1): %2").arg(QDir::cleanPath(destDir), err));
        m_notifier.sendNotification(QStringLiteral("Nova Backup Failed"), err);
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.OperationFailed");
        errorMsgOut = err;
        return {};
    }

    const QJsonObject meta = obj.value(QStringLiteral("meta")).toObject();
    const QString bId = meta.value(QStringLiteral("id")).toString();
    const qint64 fCount = meta.value(QStringLiteral("fileCount")).toInteger();
    // Never log passphrase!
    recordAuditEvent(QStringLiteral("%1 backup %2 completed (%3 files, encrypted=%4)")
                         .arg(canonicalMode,
                              bId,
                              QString::number(fCount),
                              !passphrase.isEmpty() ? QStringLiteral("yes") : QStringLiteral("no")));
    m_notifier.sendNotification(
        QStringLiteral("Nova Backup Completed"),
        QStringLiteral("Snapshot %1 finished (%2 files verified).").arg(bId).arg(fCount));
    return QString::fromUtf8(line);
}

QString BackupService::verifyBackupOp(const QString& destDir,
                                      const QString& backupId,
                                      const QString& passphrase,
                                      QString& errorNameOut,
                                      QString& errorMsgOut,
                                      const QString& callerBusName) {
    if (!isValidAbsSafePath(destDir) || !isValidBackupId(backupId) || passphrase.size() > 4096) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid destination path or backup ID.");
        return {};
    }
    if (!checkPrivilegedPathPolkit(destDir, kPolkitPrivilegedTarget, errorNameOut, errorMsgOut, callerBusName)) {
        return {};
    }
    QJsonObject req;
    req.insert(QStringLiteral("op"), QStringLiteral("verify_backup"));
    req.insert(QStringLiteral("destDir"), QDir::cleanPath(destDir));
    req.insert(QStringLiteral("backupId"), backupId);
    if (!passphrase.isEmpty()) {
        req.insert(QStringLiteral("passphrase"), passphrase);
    }

    bool failed = false;
    QByteArray payload = serializeCompact(req);
    const QByteArray line = queryWorkerJson(payload, failed);
    scrubBytes(payload);
    if (failed || line.isEmpty()) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.WorkerFailed");
        errorMsgOut = QStringLiteral("Backup verification timed out or crashed.");
        return {};
    }
    const QJsonObject obj = QJsonDocument::fromJson(line).object();
    recordAuditEvent(QStringLiteral("Verify backup %1: %2")
                         .arg(backupId, obj.value(QStringLiteral("state")).toString()));
    return QString::fromUtf8(line);
}

QString BackupService::listFilesOp(const QString& destDir,
                                   const QString& backupId,
                                   const QString& passphrase,
                                   QString& errorNameOut,
                                   QString& errorMsgOut,
                                   const QString& callerBusName) {
    if (!isValidAbsSafePath(destDir) || !isValidBackupId(backupId) || passphrase.size() > 4096) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid destination path or backup ID.");
        return {};
    }
    if (!checkPrivilegedPathPolkit(destDir, kPolkitPrivilegedTarget, errorNameOut, errorMsgOut, callerBusName)) {
        return {};
    }
    QJsonObject req;
    req.insert(QStringLiteral("op"), QStringLiteral("list_files"));
    req.insert(QStringLiteral("destDir"), QDir::cleanPath(destDir));
    req.insert(QStringLiteral("backupId"), backupId);
    if (!passphrase.isEmpty()) {
        req.insert(QStringLiteral("passphrase"), passphrase);
    }

    bool failed = false;
    QByteArray payload = serializeCompact(req);
    const QByteArray line = queryWorkerJson(payload, failed);
    scrubBytes(payload);
    if (failed || line.isEmpty()) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.WorkerFailed");
        errorMsgOut = QStringLiteral("Backup file listing failed or timed out.");
        return {};
    }
    return QString::fromUtf8(line);
}

QString BackupService::previewRestoreOp(const QString& destDir,
                                        const QString& backupId,
                                        const QString& filterRel,
                                        const QString& targetDir,
                                        const QString& passphrase,
                                        QString& errorNameOut,
                                        QString& errorMsgOut,
                                        const QString& callerBusName) {
    if (!isValidAbsSafePath(destDir) || !isValidBackupId(backupId) ||
        filterRel.size() > 2048 || hasControlOrTraversal(filterRel) || passphrase.size() > 4096) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid restore preview arguments.");
        return {};
    }
    if (!targetDir.isEmpty() && !isValidAbsSafePath(targetDir)) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Unsafe target restore directory.");
        return {};
    }
    if (!checkPrivilegedPathPolkit(destDir, kPolkitPrivilegedTarget, errorNameOut, errorMsgOut, callerBusName)) {
        return {};
    }

    QJsonObject req;
    req.insert(QStringLiteral("op"), QStringLiteral("preview_restore"));
    req.insert(QStringLiteral("destDir"), QDir::cleanPath(destDir));
    req.insert(QStringLiteral("backupId"), backupId);
    req.insert(QStringLiteral("filter"), filterRel);
    req.insert(QStringLiteral("targetDir"), targetDir);
    if (!passphrase.isEmpty()) {
        req.insert(QStringLiteral("passphrase"), passphrase);
    }

    bool failed = false;
    QByteArray payload = serializeCompact(req);
    const QByteArray line = queryWorkerJson(payload, failed);
    scrubBytes(payload);
    if (failed || line.isEmpty()) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.WorkerFailed");
        errorMsgOut = QStringLiteral("Restore preview timed out or crashed.");
        return {};
    }
    const QJsonObject obj = QJsonDocument::fromJson(line).object();
    const QString key = makeRestorePreviewKey(callerBusName, destDir, backupId, filterRel, targetDir);
    const QString token = obj.value(QStringLiteral("previewToken")).toString();
    if (obj.value(QStringLiteral("ok")).toBool()) {
        if (!isValidPreviewTokenFormat(token)) {
            m_restorePreviewTokens.remove(key);
            m_restorePreviewOrder.removeAll(key);
            errorNameOut = QStringLiteral("org.novaos.Backup1.Error.WorkerFailed");
            errorMsgOut = QStringLiteral("Restore preview returned an invalid preview token.");
            return {};
        }
        m_restorePreviewOrder.removeAll(key);
        m_restorePreviewOrder.append(key);
        m_restorePreviewTokens.insert(key, RestorePreviewEntry{token, m_previewClock.elapsed()});
        while (m_restorePreviewTokens.size() > m_restorePreviewMaxEntries &&
               !m_restorePreviewOrder.isEmpty()) {
            const QString evicted = m_restorePreviewOrder.takeFirst();
            m_restorePreviewTokens.remove(evicted);
        }
        m_requiresFreshPreviewKeys.remove(key);
    } else {
        m_restorePreviewTokens.remove(key);
        m_restorePreviewOrder.removeAll(key);
    }
    return QString::fromUtf8(line);
}

QString BackupService::executeRestoreOp(const QString& destDir,
                                        const QString& backupId,
                                        const QString& filterRel,
                                        const QString& targetDir,
                                        const QString& passphrase,
                                        bool confirmOverwrite,
                                        QString& errorNameOut,
                                        QString& errorMsgOut,
                                        const QString& callerBusName) {
    if (!isValidAbsSafePath(destDir) || !isValidBackupId(backupId) ||
        filterRel.size() > 2048 || hasControlOrTraversal(filterRel) || passphrase.size() > 4096) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid restore execution arguments.");
        return {};
    }
    if (!targetDir.isEmpty() && !isValidAbsSafePath(targetDir)) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Unsafe restore target directory.");
        return {};
    }
    if (!checkPrivilegedPathPolkit(destDir, kPolkitPrivilegedTarget, errorNameOut, errorMsgOut, callerBusName)) {
        return {};
    }
    if (!targetDir.isEmpty() &&
        !checkPrivilegedPathPolkit(targetDir, kPolkitRestoreSystem, errorNameOut, errorMsgOut, callerBusName)) {
        return {};
    }

    const QString previewKey =
        makeRestorePreviewKey(callerBusName, destDir, backupId, filterRel, targetDir);
    if (m_requiresFreshPreviewKeys.contains(previewKey)) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.Conflict");
        errorMsgOut = QStringLiteral(
            "ConflictConfirmationRequired: Destination state changed since preview; run Preview Restore again before executing restore");
        return {};
    }

    QString previewToken;
    const auto it = m_restorePreviewTokens.constFind(previewKey);
    if (it != m_restorePreviewTokens.constEnd()) {
        const qint64 ageMs = m_previewClock.elapsed() - it.value().issuedMs;
        if (ageMs < 0 || ageMs > m_restorePreviewTtlMs || !isValidPreviewTokenFormat(it.value().token)) {
            m_restorePreviewTokens.remove(previewKey);
            m_restorePreviewOrder.removeAll(previewKey);
            if (m_requiresFreshPreviewKeys.size() >= 128) {
                m_requiresFreshPreviewKeys.clear();
            }
            m_requiresFreshPreviewKeys.insert(previewKey);
            errorNameOut = QStringLiteral("org.novaos.Backup1.Error.Conflict");
            errorMsgOut = QStringLiteral(
                "ConflictConfirmationRequired: PreviewRestore token expired or invalid; run Preview Restore again before executing restore");
            return {};
        }
        previewToken = it.value().token;
    }

    if (confirmOverwrite && previewToken.isEmpty()) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.Conflict");
        errorMsgOut = QStringLiteral(
            "ConflictConfirmationRequired: Valid PreviewRestore token required; run Preview Restore before confirming overwrite");
        return {};
    }

    QJsonObject req;
    req.insert(QStringLiteral("op"), QStringLiteral("execute_restore"));
    req.insert(QStringLiteral("destDir"), QDir::cleanPath(destDir));
    req.insert(QStringLiteral("backupId"), backupId);
    req.insert(QStringLiteral("filter"), filterRel);
    req.insert(QStringLiteral("targetDir"), targetDir);
    req.insert(QStringLiteral("confirmOverwrite"), confirmOverwrite);
    if (!previewToken.isEmpty()) {
        req.insert(QStringLiteral("previewToken"), previewToken);
    }
    if (!passphrase.isEmpty()) {
        req.insert(QStringLiteral("passphrase"), passphrase);
    }

    bool failed = false;
    QByteArray payload = serializeCompact(req);
    const QByteArray line = queryWorkerJson(payload, failed);
    scrubBytes(payload);
    if (failed || line.isEmpty()) {
        m_restorePreviewTokens.remove(previewKey);
        m_restorePreviewOrder.removeAll(previewKey);
        if (confirmOverwrite) {
            if (m_requiresFreshPreviewKeys.size() >= 128) {
                m_requiresFreshPreviewKeys.clear();
            }
            m_requiresFreshPreviewKeys.insert(previewKey);
        }
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.WorkerFailed");
        errorMsgOut = QStringLiteral("Restore execution timed out or crashed.");
        return {};
    }
    const QJsonObject obj = QJsonDocument::fromJson(line).object();
    if (!obj.value(QStringLiteral("ok")).toBool()) {
        const QString err = obj.value(QStringLiteral("error")).toString(QStringLiteral("Restore failed"));
        const bool isConflict = err.contains(QLatin1String("ConflictConfirmationRequired"));
        const bool isSimpleConfirmPrompt =
            err.contains(QLatin1String("would be overwritten")) ||
            err.contains(QLatin1String("requires overwrite confirmation"));
        if (confirmOverwrite || !isConflict || !isSimpleConfirmPrompt) {
            m_restorePreviewTokens.remove(previewKey);
            m_restorePreviewOrder.removeAll(previewKey);
        }
        if (isConflict && (confirmOverwrite || !isSimpleConfirmPrompt)) {
            if (m_requiresFreshPreviewKeys.size() >= 128) {
                m_requiresFreshPreviewKeys.clear();
            }
            m_requiresFreshPreviewKeys.insert(previewKey);
        }
        errorNameOut = isConflict
                           ? QStringLiteral("org.novaos.Backup1.Error.Conflict")
                           : QStringLiteral("org.novaos.Backup1.Error.OperationFailed");
        errorMsgOut = err;
        return {};
    }
    m_restorePreviewTokens.remove(previewKey);
    m_restorePreviewOrder.removeAll(previewKey);
    m_requiresFreshPreviewKeys.remove(previewKey);
    recordAuditEvent(QStringLiteral("Restored files from %1 (overwrite=%2)")
                         .arg(backupId, confirmOverwrite ? QStringLiteral("yes") : QStringLiteral("no")));
    return QString::fromUtf8(line);
}

QString BackupService::pruneBackupsOp(const QString& destDir,
                                      int keepCount,
                                      const QString& passphrase,
                                      QString& errorNameOut,
                                      QString& errorMsgOut,
                                      const QString& callerBusName) {
    if (!isValidAbsSafePath(destDir) || keepCount < 0 || keepCount > 100 || passphrase.size() > 4096) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid destination path or retention count.");
        return {};
    }
    if (!checkPrivilegedPathPolkit(destDir, kPolkitPrivilegedTarget, errorNameOut, errorMsgOut, callerBusName)) {
        return {};
    }
    QJsonObject req;
    req.insert(QStringLiteral("op"), QStringLiteral("prune_backups"));
    req.insert(QStringLiteral("destDir"), QDir::cleanPath(destDir));
    req.insert(QStringLiteral("keepCount"), qMax(1, keepCount));
    if (!passphrase.isEmpty()) {
        req.insert(QStringLiteral("passphrase"), passphrase);
    }

    bool failed = false;
    QByteArray payload = serializeCompact(req);
    const QByteArray line = queryWorkerJson(payload, failed);
    scrubBytes(payload);
    if (failed || line.isEmpty()) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.WorkerFailed");
        errorMsgOut = QStringLiteral("Retention pruning timed out or failed.");
        return {};
    }
    recordAuditEvent(QStringLiteral("Ran safe retention prune (keepCount=%1)").arg(qMax(1, keepCount)));
    return QString::fromUtf8(line);
}

QString BackupService::saveScheduleOp(const QString& frequency,
                                      int customHours,
                                      int keepCount,
                                      bool autoDetect,
                                      const QString& destDir,
                                      const QStringList& sources,
                                      bool paused,
                                      QString& errorNameOut,
                                      QString& errorMsgOut,
                                      const QString& callerBusName) {
    const QString freq = frequency.trimmed();
    if (freq != QLatin1String("Manual") && freq != QLatin1String("Daily") &&
        freq != QLatin1String("Weekly") && freq != QLatin1String("Custom")) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Unsupported backup schedule frequency.");
        return {};
    }
    if (!destDir.isEmpty() && !isValidAbsSafePath(destDir)) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid scheduled destination path.");
        return {};
    }
    if (sources.size() > 256) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Too many scheduled backup source paths.");
        return {};
    }
    for (const QString& s : sources) {
        if (!isValidAbsSafePath(s)) {
            errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
            errorMsgOut = QStringLiteral("Invalid scheduled backup source path '%1'.").arg(s);
            return {};
        }
        if (!checkPrivilegedPathPolkit(s, kPolkitPrivilegedTarget, errorNameOut, errorMsgOut, callerBusName)) {
            return {};
        }
    }
    if (!destDir.isEmpty() &&
        !checkPrivilegedPathPolkit(destDir, kPolkitPrivilegedTarget, errorNameOut, errorMsgOut, callerBusName)) {
        return {};
    }

    // Require Polkit authorization (fail-closed) for automated non-Manual schedule policy changes.
    if (freq != QLatin1String("Manual")) {
        m_polkit.refreshStatus();
        const auto auth =
            m_polkit.checkCallerAction(kPolkitSchedule, m_serviceBus, callerBusName, true);
        if (auth != nova::appkit::PolkitHelper::AuthResult::Authorized) {
            switch (auth) {
            case nova::appkit::PolkitHelper::AuthResult::ServiceUnavailable:
                errorNameOut = QStringLiteral("org.novaos.Backup1.Error.PolkitUnavailable");
                errorMsgOut = QStringLiteral("Polkit authority unavailable for schedule policy '%1'.").arg(kPolkitSchedule);
                break;
            case nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid:
                recordAuditEvent(QStringLiteral("Rejected invalid caller for schedule update (%1)").arg(freq));
                errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidCaller");
                errorMsgOut = m_polkit.lastAuthError().isEmpty()
                                 ? QStringLiteral("Caller D-Bus identity could not be verified.")
                                 : m_polkit.lastAuthError();
                break;
            case nova::appkit::PolkitHelper::AuthResult::NeedsAuthOrAuthorized:
                recordAuditEvent(QStringLiteral("Polkit authentication required for schedule (%1)").arg(freq));
                errorNameOut = QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
                errorMsgOut = QStringLiteral("Polkit authentication did not complete for '%1'.").arg(kPolkitSchedule);
                break;
            case nova::appkit::PolkitHelper::AuthResult::Denied:
            default:
                recordAuditEvent(QStringLiteral("Polkit denied schedule policy update (%1)").arg(freq));
                errorNameOut = QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed");
                errorMsgOut = QStringLiteral("Polkit authorization denied for '%1'.").arg(kPolkitSchedule);
                break;
            }
            return {};
        }
    } else if (!verifyUnprivilegedCaller(callerBusName, errorNameOut, errorMsgOut)) {
        return {};
    }

    m_prefs.setValue(QStringLiteral("schedule/frequency"), freq);
    m_prefs.setValue(QStringLiteral("schedule/customHours"), qBound(1, customHours, 720));
    m_prefs.setValue(QStringLiteral("schedule/keepCount"), qBound(1, keepCount, 100));
    m_prefs.setValue(QStringLiteral("schedule/autoDetect"), autoDetect);
    m_prefs.setValue(QStringLiteral("schedule/destPath"), destDir);
    m_prefs.setValue(QStringLiteral("schedule/sources"), sources);
    m_prefs.setValue(QStringLiteral("schedule/paused"), paused);
    m_prefs.sync();

    QJsonObject req;
    req.insert(QStringLiteral("op"), QStringLiteral("systemd_preview"));
    req.insert(QStringLiteral("frequency"), freq);
    req.insert(QStringLiteral("customHours"), qBound(1, customHours, 720));
    req.insert(QStringLiteral("keepCount"), qBound(1, keepCount, 100));

    bool failed = false;
    const QByteArray previewLine = queryWorkerJson(serializeCompact(req), failed);
    recordAuditEvent(QStringLiteral("Updated schedule policy: %1 (keep=%2, paused=%3)")
                         .arg(freq)
                         .arg(qBound(1, keepCount, 100))
                         .arg(paused ? QStringLiteral("true") : QStringLiteral("false")));
    return failed ? QStringLiteral("{\"ok\":true}") : QString::fromUtf8(previewLine);
}

QString BackupService::keyringActionOp(const QString& action,
                                       const QString& profileId,
                                       const QString& passphrase,
                                       QString& errorNameOut,
                                       QString& errorMsgOut,
                                       const QString& callerBusName) {
    if (!verifyUnprivilegedCaller(callerBusName, errorNameOut, errorMsgOut)) {
        return {};
    }
    if (action == QLatin1String("lookup")) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.AccessDenied");
        errorMsgOut = QStringLiteral("Plaintext passphrase export over D-Bus is restricted.");
        return {};
    }
    if (action != QLatin1String("store")) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid keyring operation.");
        return {};
    }
    if (hasControlOrTraversal(profileId) || profileId.isEmpty() || profileId.size() > 128) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Invalid keyring profile ID.");
        return {};
    }
    if (passphrase.isEmpty() || passphrase.size() > 4096) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.InvalidArgument");
        errorMsgOut = QStringLiteral("Keyring passphrase must be 1..4096 characters.");
        return {};
    }
    QJsonObject req;
    req.insert(QStringLiteral("op"), QStringLiteral("keyring_store"));
    req.insert(QStringLiteral("profileId"), profileId);
    req.insert(QStringLiteral("passphrase"), passphrase);
    bool failed = false;
    QByteArray payload = serializeCompact(req);
    const QByteArray line = queryWorkerJson(payload, failed);
    scrubBytes(payload);
    if (failed || line.isEmpty()) {
        errorNameOut = QStringLiteral("org.novaos.Backup1.Error.WorkerFailed");
        errorMsgOut = QStringLiteral("Keyring request timed out.");
        return {};
    }
    return QString::fromUtf8(line);
}

}  // namespace nova::backup
