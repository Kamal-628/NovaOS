#include "BackupClient.h"

#include <nova/appkit/NovaRuntimePaths.h>

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QVariantMap>

namespace nova::backup {

namespace {

const QString kService = QStringLiteral("org.novaos.Backup1");
const QString kPath = QStringLiteral("/org/novaos/Backup");
const QString kIface = QStringLiteral("org.novaos.Backup1");
constexpr int kMaxUiItems = 256;

QStringList toBoundedStringList(const QJsonArray& arr) {
    QStringList out;
    const qsizetype n = qMin<qsizetype>(arr.size(), kMaxUiItems);
    out.reserve(n);
    for (qsizetype i = 0; i < n; ++i) {
        out.append(arr.at(i).toString());
    }
    return out;
}

QString formatBytesHuman(qulonglong bytes) {
    const double gib = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
    if (gib >= 1.0) {
        return QString::number(gib, 'f', 1) + QStringLiteral(" GiB");
    }
    const double mib = static_cast<double>(bytes) / (1024.0 * 1024.0);
    return QString::number(mib, 'f', 1) + QStringLiteral(" MiB");
}

}  // namespace

BackupClient::BackupClient(const QDBusConnection& bus,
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
        emit dashboardUpdated();
        refreshNow();
    });
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString&) {
        m_serviceAvailable = false;
        m_inFlight = false;
        m_lastError = QStringLiteral("org.novaos.Backup1 daemon disconnected or unavailable.");
        emit busyChanged();
        emit errorChanged();
        emit dashboardUpdated();
    });

    ensureDaemonStarted();
    refreshNow();
}

BackupClient::~BackupClient() {
    if (m_daemonProc.state() != QProcess::NotRunning) {
        m_daemonProc.terminate();
        if (!m_daemonProc.waitForFinished(700)) {
            m_daemonProc.kill();
            m_daemonProc.waitForFinished(300);
        }
    }
}

void BackupClient::ensureDaemonStarted() {
    if (!m_autoSpawnDaemon || !m_bus.isConnected() || m_bus.interface() == nullptr) {
        return;
    }
    if (m_bus.interface()->isServiceRegistered(kService).value()) {
        m_serviceAvailable = true;
        return;
    }

    QString devFallback;
#ifdef NOVA_BACKUP_DAEMON_EXECUTABLE
    devFallback = QString::fromUtf8(NOVA_BACKUP_DAEMON_EXECUTABLE);
#endif
    const QString daemonBin = nova::appkit::resolveNovaExecutable(
        QStringLiteral("nova-backup-daemon"), QString(), devFallback);

    if (!daemonBin.isEmpty() && m_daemonProc.state() == QProcess::NotRunning) {
        m_daemonProc.setProcessChannelMode(QProcess::ForwardedChannels);
        m_daemonProc.start(daemonBin, {});
        m_daemonProc.waitForStarted(1500);
    }
}

void BackupClient::setDestPath(const QString& path) {
    const QString trimmed = path.trimmed();
    if (m_destPath != trimmed) {
        m_destPath = trimmed;
        emit destPathChanged();
        refreshNow();
    }
}

void BackupClient::refreshNow() {
    if (!m_bus.isConnected()) {
        return;
    }
    if (m_inFlight) {
        m_pendingRefresh = true;
        return;
    }
    if (m_bus.interface() == nullptr || !m_bus.interface()->isServiceRegistered(kService).value()) {
        ensureDaemonStarted();
    }

    m_inFlight = true;
    emit busyChanged();

    QDBusMessage msg = QDBusMessage::createMethodCall(
        kService, kPath, kIface, QStringLiteral("GetDashboardJson"));
    msg << m_destPath;
    QDBusPendingCall pending = m_bus.asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        m_inFlight = false;
        emit busyChanged();

        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();

        if (reply.isError()) {
            const auto errType = reply.error().type();
            if (errType == QDBusError::ServiceUnknown || errType == QDBusError::NoServer ||
                errType == QDBusError::NoReply || errType == QDBusError::Disconnected) {
                m_serviceAvailable = false;
            } else {
                m_serviceAvailable = true;
            }
            m_lastError = reply.error().message();
            emit errorChanged();
            emit dashboardUpdated();
        } else {
            const QString payload = reply.value();
            if (payload.isEmpty() || payload == QLatin1String("{}")) {
                m_serviceAvailable = true;
                m_lastError = QStringLiteral("Backup worker timed out or returned empty JSON.");
                emit errorChanged();
                emit dashboardUpdated();
            } else {
                m_serviceAvailable = true;
                m_lastError.clear();
                emit errorChanged();
                applyDashboardJson(payload);
            }
        }
        if (m_pendingRefresh) {
            m_pendingRefresh = false;
            refreshNow();
        }
    });
}

void BackupClient::startBackup(const QStringList& sources,
                               const QString& mode,
                               const QString& passphrase) {
    if (!m_bus.isConnected() || m_inFlight) {
        return;
    }
    m_inFlight = true;
    emit busyChanged();

    QDBusMessage msg =
        QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("StartBackup"));
    msg << m_destPath << sources << mode << passphrase;
    QDBusPendingCall pending = m_bus.asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        m_inFlight = false;
        emit busyChanged();

        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            m_lastError = reply.error().message();
            emit errorChanged();
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(reply.value().toUtf8()).object();
        const QJsonObject meta = obj.value(QStringLiteral("meta")).toObject();
        m_lastError.clear();
        m_actionStatus = QStringLiteral("Backup %1 completed (%2 file(s), reused=%3, copied=%4)")
                             .arg(meta.value(QStringLiteral("id")).toString())
                             .arg(meta.value(QStringLiteral("fileCount")).toInteger())
                             .arg(obj.value(QStringLiteral("reusedFiles")).toInteger())
                             .arg(obj.value(QStringLiteral("copiedFiles")).toInteger());
        emit errorChanged();
        emit actionStatusChanged();
        refreshNow();
    });
}

void BackupClient::verifyBackup(const QString& backupId, const QString& passphrase) {
    if (!m_bus.isConnected() || m_inFlight) {
        return;
    }
    m_inFlight = true;
    emit busyChanged();

    QDBusMessage msg =
        QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("VerifyBackup"));
    msg << m_destPath << backupId << passphrase;
    QDBusPendingCall pending = m_bus.asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        m_inFlight = false;
        emit busyChanged();

        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            m_actionStatus = reply.error().message();
        } else {
            const QJsonObject obj = QJsonDocument::fromJson(reply.value().toUtf8()).object();
            m_actionStatus = QStringLiteral("[%1] %2")
                                 .arg(obj.value(QStringLiteral("state")).toString(),
                                      obj.value(QStringLiteral("detail")).toString());
        }
        emit actionStatusChanged();
    });
}

void BackupClient::loadBackupFiles(const QString& backupId, const QString& passphrase) {
    if (!m_bus.isConnected()) {
        return;
    }
    QDBusMessage msg =
        QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("ListFilesJson"));
    msg << m_destPath << backupId << passphrase;
    QDBusPendingCall pending = m_bus.asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, backupId]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            m_actionStatus = reply.error().message();
            emit actionStatusChanged();
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(reply.value().toUtf8()).object();
        if (!obj.value(QStringLiteral("ok")).toBool()) {
            m_actionStatus = obj.value(QStringLiteral("error")).toString();
            emit actionStatusChanged();
            return;
        }
        m_selectedBackupId = backupId;
        m_backupFiles.clear();
        for (const QJsonValue& v : obj.value(QStringLiteral("files")).toArray()) {
            m_backupFiles.append(v.toObject().toVariantMap());
        }
        emit filesUpdated();
    });
}

void BackupClient::previewRestore(const QString& backupId,
                                  const QString& filterRel,
                                  const QString& targetDir,
                                  const QString& passphrase) {
    if (!m_bus.isConnected()) {
        return;
    }
    QDBusMessage msg =
        QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("PreviewRestore"));
    msg << m_destPath << backupId << filterRel << targetDir << passphrase;
    QDBusPendingCall pending = m_bus.asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            m_previewSummary = reply.error().message();
            m_hasPendingConflict = false;
            m_conflictList.clear();
            emit restorePreviewChanged();
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(reply.value().toUtf8()).object();
        if (!obj.value(QStringLiteral("ok")).toBool()) {
            m_previewSummary = obj.value(QStringLiteral("error")).toString();
            m_hasPendingConflict = false;
            m_conflictList.clear();
        } else {
            const int items = obj.value(QStringLiteral("itemCount")).toInt();
            const int conflicts = obj.value(QStringLiteral("conflictCount")).toInt();
            m_hasPendingConflict = conflicts > 0;
            m_conflictList = toBoundedStringList(obj.value(QStringLiteral("conflicts")).toArray());
            m_previewSummary =
                conflicts > 0
                    ? QStringLiteral("Integrity Verified · %1 item(s), %2 conflict(s) require overwrite confirmation")
                          .arg(items)
                          .arg(conflicts)
                    : QStringLiteral("Integrity Verified · %1 item(s) ready with zero file conflicts")
                          .arg(items);
        }
        emit restorePreviewChanged();
    });
}

void BackupClient::executeRestore(const QString& backupId,
                                  const QString& filterRel,
                                  const QString& targetDir,
                                  const QString& passphrase,
                                  bool confirmOverwrite) {
    if (!m_bus.isConnected() || m_inFlight) {
        return;
    }
    m_inFlight = true;
    emit busyChanged();

    QDBusMessage msg =
        QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("ExecuteRestore"));
    msg << m_destPath << backupId << filterRel << targetDir << passphrase << confirmOverwrite;
    QDBusPendingCall pending = m_bus.asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        m_inFlight = false;
        emit busyChanged();

        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            m_actionStatus = reply.error().message();
            if (reply.error().name() == QLatin1String("org.novaos.Backup1.Error.Conflict")) {
                m_hasPendingConflict = false;
                m_conflictList.clear();
                m_previewSummary = QStringLiteral(
                    "Conflict: destination changed since preview or overwrite unconfirmed — run Preview Restore again.");
                emit restorePreviewChanged();
            }
        } else {
            const QJsonObject obj = QJsonDocument::fromJson(reply.value().toUtf8()).object();
            m_actionStatus = obj.value(QStringLiteral("detail")).toString();
            m_hasPendingConflict = false;
            m_conflictList.clear();
            emit restorePreviewChanged();
        }
        emit actionStatusChanged();
    });
}

void BackupClient::pruneBackups(int keepCount, const QString& passphrase) {
    if (!m_bus.isConnected()) {
        return;
    }
    QDBusMessage msg =
        QDBusMessage::createMethodCall(kService, kPath, kIface, QStringLiteral("PruneBackups"));
    msg << m_destPath << keepCount << passphrase;
    QDBusPendingCall pending = m_bus.asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            m_actionStatus = reply.error().message();
        } else {
            const QJsonObject obj = QJsonDocument::fromJson(reply.value().toUtf8()).object();
            const qsizetype count = obj.value(QStringLiteral("removed")).toArray().size();
            m_actionStatus = QStringLiteral("Retention pruned %1 older backup(s).").arg(count);
        }
        emit actionStatusChanged();
        refreshNow();
    });
}

void BackupClient::saveSchedule(const QString& frequency,
                                int customHours,
                                int keepCount,
                                bool autoDetect,
                                const QStringList& sources,
                                bool paused) {
    if (!m_bus.isConnected()) {
        return;
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(
        kService, kPath, kIface, QStringLiteral("SaveScheduleConfig"));
    msg << frequency << customHours << keepCount << autoDetect << m_destPath << sources << paused;
    QDBusPendingCall pending = m_bus.asyncCall(msg);
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            m_actionStatus = reply.error().message();
            emit actionStatusChanged();
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(reply.value().toUtf8()).object();
        m_systemdPreview = obj.value(QStringLiteral("timerUnit")).toString();
        m_actionStatus = QStringLiteral("Schedule & retention settings saved (host timers unmodified).");
        emit systemdPreviewChanged();
        emit actionStatusChanged();
        refreshNow();
    });
}

void BackupClient::applyDashboardJson(const QString& json) {
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject()) {
        m_lastError = QStringLiteral("Failed to parse dashboard payload.");
        emit errorChanged();
        emit dashboardUpdated();
        return;
    }

    const QJsonObject root = doc.object();
    m_cryptoSummary = root.value(QStringLiteral("cryptoSummary")).toString();
    m_keyringAvailable = root.value(QStringLiteral("keyringAvailable")).toBool();
    m_systemdTimerState = root.value(QStringLiteral("systemdTimerState")).toString();
    m_lastNotification = root.value(QStringLiteral("lastNotification")).toString();

    const QJsonObject act = root.value(QStringLiteral("activeDestination")).toObject();
    m_destConnected = act.value(QStringLiteral("connected")).toBool();
    m_destWritable = act.value(QStringLiteral("writable")).toBool();
    m_destDetail = act.value(QStringLiteral("detail")).toString();
    const qulonglong freeB = static_cast<qulonglong>(act.value(QStringLiteral("freeBytes")).toInteger());
    const qulonglong totalB = static_cast<qulonglong>(act.value(QStringLiteral("totalBytes")).toInteger());
    m_destSpaceSummary = (totalB > 0)
                             ? QStringLiteral("%1 free / %2 total")
                                   .arg(formatBytesHuman(freeB), formatBytesHuman(totalB))
                             : QStringLiteral("Unavailable");

    m_destinations.clear();
    for (const QJsonValue& v : root.value(QStringLiteral("destinations")).toArray()) {
        m_destinations.append(v.toObject().toVariantMap());
    }
    m_backups.clear();
    for (const QJsonValue& v : root.value(QStringLiteral("backups")).toArray()) {
        m_backups.append(v.toObject().toVariantMap());
    }

    const QJsonObject sched = root.value(QStringLiteral("schedule")).toObject();
    m_scheduleFrequency = sched.value(QStringLiteral("frequency")).toString(QStringLiteral("Manual"));
    m_scheduleKeepCount = sched.value(QStringLiteral("keepCount")).toInt(5);
    m_scheduleAutoDetect = sched.value(QStringLiteral("autoDetectDestination")).toBool(true);
    m_schedulePaused = sched.value(QStringLiteral("pauseRequested")).toBool(false);
    m_scheduleSources = toBoundedStringList(sched.value(QStringLiteral("sources")).toArray());

    const QJsonObject pk = root.value(QStringLiteral("polkit")).toObject();
    m_polkitAvailable = pk.value(QStringLiteral("available")).toBool();
    m_polkitSummary = pk.value(QStringLiteral("summary")).toString();
    m_auditTrail = toBoundedStringList(root.value(QStringLiteral("auditTrail")).toArray());

    emit dashboardUpdated();
}

}  // namespace nova::backup
