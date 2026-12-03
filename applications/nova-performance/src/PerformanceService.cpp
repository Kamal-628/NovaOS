#include "PerformanceService.h"

#include <nova/appkit/NovaRuntimePaths.h>

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

namespace nova::performance {

namespace {

const QString kObjPath = QStringLiteral("/org/novaos/Performance");
const QString kPolkitActionSetProfile = QStringLiteral("org.novaos.performance.set-profile");

QString normalizeProfile(const QString& input) {
    const QString lower = input.trimmed().toLower();
    if (lower == QLatin1String("balanced")) return QStringLiteral("Balanced");
    if (lower == QLatin1String("performance")) return QStringLiteral("Performance");
    if (lower == QLatin1String("power saver") ||
        lower == QLatin1String("power-saver") ||
        lower == QLatin1String("powersave")) {
        return QStringLiteral("Power Saver");
    }
    if (lower == QLatin1String("custom")) return QStringLiteral("Custom");
    return {};
}

QString toPpdProfile(const QString& canonical) {
    if (canonical == QLatin1String("Balanced")) return QStringLiteral("balanced");
    if (canonical == QLatin1String("Performance")) return QStringLiteral("performance");
    if (canonical == QLatin1String("Power Saver")) return QStringLiteral("power-saver");
    return {};
}

QString fromPpdProfile(const QString& ppd) {
    if (ppd == QLatin1String("performance")) return QStringLiteral("Performance");
    if (ppd == QLatin1String("power-saver")) return QStringLiteral("Power Saver");
    if (ppd == QLatin1String("balanced")) return QStringLiteral("Balanced");
    return QStringLiteral("Custom");
}

QString detectPpdServiceName(const QDBusConnection& sysBus) {
    if (!sysBus.isConnected() || sysBus.interface() == nullptr) {
        return {};
    }
    if (sysBus.interface()->isServiceRegistered(QStringLiteral("org.freedesktop.UPower.PowerProfiles")).value()) {
        return QStringLiteral("org.freedesktop.UPower.PowerProfiles");
    }
    if (sysBus.interface()->isServiceRegistered(QStringLiteral("net.hadess.PowerProfiles")).value()) {
        return QStringLiteral("net.hadess.PowerProfiles");
    }
    return {};
}

QString ppdObjectPath(const QString& service) {
    return (service == QLatin1String("org.freedesktop.UPower.PowerProfiles"))
               ? QStringLiteral("/org/freedesktop/UPower/PowerProfiles")
               : QStringLiteral("/net/hadess/PowerProfiles");
}

}  // namespace

PerformanceDbusAdaptor::PerformanceDbusAdaptor(PerformanceService* parent)
    : QDBusAbstractAdaptor(parent), m_service(parent) {}

QString PerformanceDbusAdaptor::GetSnapshotJson() {
    if (m_service == nullptr) return QStringLiteral("{}");
    const QString json = m_service->collectSnapshotJson();
    emit SnapshotUpdated(json);
    return json;
}

QStringList PerformanceDbusAdaptor::ListProfiles() const {
    return m_service != nullptr ? m_service->listProfiles() : QStringList{};
}

QString PerformanceDbusAdaptor::SetProfile(const QString& profileName, const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_service == nullptr) {
        return {};
    }
    QString errName;
    QString errMsg;
    const QString status = m_service->applyProfile(profileName, errName, errMsg, message.service());
    if (!errName.isEmpty()) {
        m_service->serviceBus().send(message.createErrorReply(errName, errMsg));
        return {};
    }
    emit ProfileChanged(normalizeProfile(profileName));
    m_service->serviceBus().send(message.createReply(status));
    return status;
}

PerformanceService::PerformanceService(const QDBusConnection& serviceBus,
                                       const QDBusConnection& systemBus,
                                       QString perfdExecutable,
                                       QObject* parent)
    : QObject(parent),
      m_serviceBus(serviceBus),
      m_systemBus(systemBus),
      m_perfdExecutable(std::move(perfdExecutable)),
      m_polkit(systemBus) {
    m_adaptor = new PerformanceDbusAdaptor(this);
}

PerformanceService::~PerformanceService() {
    stopService();
}

bool PerformanceService::startService(const QString& serviceName) {
    if (!m_serviceBus.isConnected()) return false;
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

void PerformanceService::stopService() {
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

QString PerformanceService::resolvePerfdBinary() const {
    QString devFallback;
#ifdef NOVA_PERFD_EXECUTABLE
    devFallback = QString::fromUtf8(NOVA_PERFD_EXECUTABLE);
#endif
    return nova::appkit::resolveNovaExecutable(
        QStringLiteral("nova-perfd"), m_perfdExecutable, devFallback);
}

bool PerformanceService::ensureInteractiveWorker() {
    if (m_workerProc.state() == QProcess::Running) {
        return true;
    }
    const QString bin = resolvePerfdBinary();
    if (bin.isEmpty()) {
        return false;
    }
    m_workerProc.setProcessChannelMode(QProcess::SeparateChannels);
    m_workerProc.start(bin, {QStringLiteral("--interactive")});
    return m_workerProc.waitForStarted(2000);
}

void PerformanceService::restartInteractiveWorker() {
    if (m_workerProc.state() != QProcess::NotRunning) {
        m_workerProc.kill();
        m_workerProc.waitForFinished(400);
    }
    ensureInteractiveWorker();
}

QString PerformanceService::collectSnapshotJson() {
    QString json = QStringLiteral("{}");
    if (ensureInteractiveWorker()) {
        // Flush any stale bytes from prior timed-out IPC before requesting a new frame.
        if (m_workerProc.bytesAvailable() > 0) {
            m_workerProc.readAllStandardOutput();
        }
        if (m_workerProc.bytesToWrite() == 0) {
            m_workerProc.write("SNAPSHOT\n");
            m_workerProc.waitForBytesWritten(500);
        }

        QElapsedTimer timer;
        timer.start();
        while (!m_workerProc.canReadLine() && timer.elapsed() < 2500) {
            const int remaining = static_cast<int>(2500 - timer.elapsed());
            if (!m_workerProc.waitForReadyRead(qMax(50, remaining))) {
                if (m_workerProc.state() != QProcess::Running) {
                    break;
                }
            }
            if (m_workerProc.bytesAvailable() > 1048576) {
                // Guard against unbounded stdout buffer growth on malformed producer output
                restartInteractiveWorker();
                return QStringLiteral("{}");
            }
        }

        if (m_workerProc.canReadLine()) {
            const QByteArray line = m_workerProc.readLine().trimmed();
            const QJsonDocument parsed = QJsonDocument::fromJson(line);
            if (parsed.isObject() && parsed.object().contains(QStringLiteral("cpu"))) {
                json = QString::fromUtf8(line);
            } else {
                restartInteractiveWorker();
            }
        } else {
            restartInteractiveWorker();
        }
    }
    if (json != QLatin1String("{}")) {
        enrichWithDbusPowerProfiles(json);
    }
    return json;
}

void PerformanceService::enrichWithDbusPowerProfiles(QString& json) const {
    const QString ppdService = detectPpdServiceName(m_systemBus);
    if (ppdService.isEmpty()) return;

    QDBusInterface props(ppdService,
                         ppdObjectPath(ppdService),
                         QStringLiteral("org.freedesktop.DBus.Properties"),
                         m_systemBus);
    const QDBusReply<QVariant> activeReply = props.call(QStringLiteral("Get"), ppdService, QStringLiteral("ActiveProfile"));
    if (!activeReply.isValid()) return;

    QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject()) return;
    QJsonObject root = doc.object();
    QJsonObject prof = root.value(QStringLiteral("profile")).toObject();

    const bool tunedWasRunning = prof.value(QStringLiteral("daemonRunning")).toBool();
    const QString ppdActive = activeReply.value().toString();
    prof.insert(QStringLiteral("activeService"), ppdService);
    prof.insert(QStringLiteral("daemonRunning"), true);
    prof.insert(QStringLiteral("currentProfile"), fromPpdProfile(ppdActive));
    if (tunedWasRunning && prof.value(QStringLiteral("conflictWarning")).toString().isEmpty()) {
        prof.insert(QStringLiteral("conflictWarning"),
                    QStringLiteral("Both PowerProfiles D-Bus and tuned are active; verify tuned-ppd ownership to prevent conflicts."));
    }
    root.insert(QStringLiteral("profile"), prof);
    json = QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QStringList PerformanceService::listProfiles() const {
    return {
        QStringLiteral("Balanced"),
        QStringLiteral("Performance"),
        QStringLiteral("Power Saver"),
        QStringLiteral("Custom"),
    };
}

QString PerformanceService::applyProfile(const QString& profileName,
                                         QString& errorNameOut,
                                         QString& errorMsgOut,
                                         const QString& callerBusName) {
    const QString canonical = normalizeProfile(profileName);
    if (canonical.isEmpty()) {
        errorNameOut = QStringLiteral("org.novaos.Performance.InvalidProfile");
        errorMsgOut = QStringLiteral("Invalid or unsupported performance profile: '%1'").arg(profileName);
        return {};
    }
    if (canonical == QLatin1String("Custom")) {
        errorNameOut = QStringLiteral("org.novaos.Performance.UnsupportedProfile");
        errorMsgOut = QStringLiteral("Custom CPU frequency overrides and thermal bypasses are unsupported by policy.");
        return {};
    }

    const auto auth =
        m_polkit.checkCallerAction(kPolkitActionSetProfile, m_serviceBus, callerBusName, true);
    if (auth != nova::appkit::PolkitHelper::AuthResult::Authorized) {
        switch (auth) {
        case nova::appkit::PolkitHelper::AuthResult::ServiceUnavailable:
            errorNameOut = QStringLiteral("org.novaos.Performance.PolkitUnavailable");
            errorMsgOut = QStringLiteral("Polkit authority unavailable: %1").arg(m_polkit.statusSummary());
            break;
        case nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid:
            errorNameOut = QStringLiteral("org.novaos.Performance.Unauthorized");
            errorMsgOut = m_polkit.lastAuthError().isEmpty()
                              ? QStringLiteral("Caller D-Bus identity could not be verified.")
                              : m_polkit.lastAuthError();
            break;
        case nova::appkit::PolkitHelper::AuthResult::NeedsAuthOrAuthorized:
            errorNameOut = QStringLiteral("org.novaos.Performance.Unauthorized");
            errorMsgOut = QStringLiteral("Interactive Polkit authentication did not complete for (%1).")
                              .arg(kPolkitActionSetProfile);
            break;
        case nova::appkit::PolkitHelper::AuthResult::Denied:
        default:
            errorNameOut = QStringLiteral("org.novaos.Performance.Unauthorized");
            errorMsgOut = QStringLiteral("Authorization denied by Polkit policy (%1)").arg(kPolkitActionSetProfile);
            break;
        }
        return {};
    }

    // Prefer standard D-Bus power-profiles-daemon / tuned-ppd when available on system bus.
    const QString ppdService = detectPpdServiceName(m_systemBus);
    if (!ppdService.isEmpty()) {
        const QString ppdTarget = toPpdProfile(canonical);
        QDBusInterface props(ppdService,
                             ppdObjectPath(ppdService),
                             QStringLiteral("org.freedesktop.DBus.Properties"),
                             m_systemBus);
        const QDBusMessage reply = props.call(
            QStringLiteral("Set"),
            ppdService,
            QStringLiteral("ActiveProfile"),
            QVariant::fromValue(QDBusVariant(ppdTarget)));
        if (reply.type() == QDBusMessage::ErrorMessage) {
            errorNameOut = QStringLiteral("org.novaos.Performance.DaemonError");
            errorMsgOut = reply.errorMessage();
            return {};
        }
        return QStringLiteral("Switched performance profile to %1 via %2").arg(canonical, ppdService);
    }

    const QString bin = resolvePerfdBinary();
    if (bin.isEmpty()) {
        errorNameOut = QStringLiteral("org.novaos.Performance.WorkerUnavailable");
        errorMsgOut = QStringLiteral("Rust monitoring worker nova-perfd binary not found");
        return {};
    }

    QProcess setter;
    setter.start(bin, {QStringLiteral("--set-profile"), canonical});
    if (!setter.waitForFinished(3000)) {
        setter.kill();
        setter.waitForFinished(300);
        errorNameOut = QStringLiteral("org.novaos.Performance.Timeout");
        errorMsgOut = QStringLiteral("Timed out waiting for profile change");
        return {};
    }
    if (setter.exitCode() != 0) {
        const QString err = QString::fromUtf8(setter.readAllStandardError()).trimmed();
        errorNameOut = QStringLiteral("org.novaos.Performance.DaemonError");
        errorMsgOut = err.isEmpty() ? QStringLiteral("Power profile update rejected by system service") : err;
        return {};
    }
    return QString::fromUtf8(setter.readAllStandardOutput()).trimmed();
}

}  // namespace nova::performance
