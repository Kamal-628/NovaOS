#include "nova/appkit/NovaPolkitHelper.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QFile>

#include <unistd.h>

namespace nova::appkit::detail {

struct PolkitSubject {
    QString kind;
    QVariantMap details;
};

struct PolkitAuthResult {
    bool isAuthorized = false;
    bool isChallenge = false;
    QMap<QString, QString> details;
};

}  // namespace nova::appkit::detail

Q_DECLARE_METATYPE(nova::appkit::detail::PolkitSubject)
Q_DECLARE_METATYPE(nova::appkit::detail::PolkitAuthResult)

namespace nova::appkit::detail {

QDBusArgument& operator<<(QDBusArgument& arg, const PolkitSubject& s) {
    arg.beginStructure();
    arg << s.kind << s.details;
    arg.endStructure();
    return arg;
}

const QDBusArgument& operator>>(const QDBusArgument& arg, PolkitSubject& s) {
    arg.beginStructure();
    arg >> s.kind >> s.details;
    arg.endStructure();
    return arg;
}

QDBusArgument& operator<<(QDBusArgument& arg, const PolkitAuthResult& r) {
    arg.beginStructure();
    arg << r.isAuthorized << r.isChallenge << r.details;
    arg.endStructure();
    return arg;
}

const QDBusArgument& operator>>(const QDBusArgument& arg, PolkitAuthResult& r) {
    arg.beginStructure();
    arg >> r.isAuthorized >> r.isChallenge >> r.details;
    arg.endStructure();
    return arg;
}

}  // namespace nova::appkit::detail

namespace nova::appkit {

namespace {

void ensurePolkitMetaTypes() {
    static const bool registered = []() {
        qDBusRegisterMetaType<detail::PolkitSubject>();
        qDBusRegisterMetaType<detail::PolkitAuthResult>();
        qDBusRegisterMetaType<QMap<QString, QString>>();
        return true;
    }();
    Q_UNUSED(registered);
}

bool isValidBusNameFormat(const QString& name) {
    if (name.isEmpty() || name.size() > 255) {
        return false;
    }
    for (const QChar ch : name) {
        if (ch.unicode() < 33 || ch.isSpace()) {
            return false;
        }
    }
    return true;
}

bool defaultResolveProcessInfo(quint32 pid,
                               quint32& realUidOut,
                               quint64& startTimeOut,
                               QString& errorOut) {
    if (pid == 0) {
        errorOut = QStringLiteral("Invalid caller PID (0).");
        return false;
    }

    QFile statFile(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!statFile.open(QIODevice::ReadOnly)) {
        errorOut = QStringLiteral("Cannot inspect caller process /proc/%1/stat.").arg(pid);
        return false;
    }
    const QByteArray rawStat = statFile.readAll();
    const int rparen = rawStat.lastIndexOf(')');
    if (rparen < 0 || rparen + 2 >= rawStat.size()) {
        errorOut = QStringLiteral("Malformed /proc/%1/stat.").arg(pid);
        return false;
    }
    const QList<QByteArray> tail = rawStat.mid(rparen + 2).split(' ');
    // Field 22 in /proc/<pid>/stat is index 19 after comm (field 2) + space.
    bool startOk = false;
    const quint64 startTime =
        (tail.size() > 19) ? tail.at(19).toULongLong(&startOk) : 0ULL;
    if (!startOk || startTime == 0) {
        errorOut = QStringLiteral("Invalid caller process start-time in /proc/%1/stat.").arg(pid);
        return false;
    }

    QFile statusFile(QStringLiteral("/proc/%1/status").arg(pid));
    if (!statusFile.open(QIODevice::ReadOnly)) {
        errorOut = QStringLiteral("Cannot inspect caller process /proc/%1/status.").arg(pid);
        return false;
    }
    const QList<QByteArray> lines = statusFile.readAll().split('\n');
    for (const QByteArray& line : lines) {
        if (line.startsWith("Uid:")) {
            const QList<QByteArray> cols = line.mid(4).trimmed().split('\t');
            const QList<QByteArray> wsCols =
                cols.size() >= 1 ? cols : line.mid(4).simplified().split(' ');
            if (!wsCols.isEmpty()) {
                bool uidOk = false;
                const quint32 ruid = wsCols.first().trimmed().toUInt(&uidOk);
                if (uidOk) {
                    realUidOut = ruid;
                    startTimeOut = startTime;
                    return true;
                }
            }
            break;
        }
    }

    errorOut = QStringLiteral("Unable to determine caller real UID from /proc/%1/status.").arg(pid);
    return false;
}

bool defaultResolveBusPeer(const QDBusConnection& bus,
                           const QString& serviceName,
                           quint32& pidOut,
                           quint32& uidOut,
                           QString& errorOut) {
    if (!bus.isConnected() || bus.interface() == nullptr) {
        errorOut = QStringLiteral("Caller D-Bus connection is disconnected.");
        return false;
    }

    QDBusMessage pidCall = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("GetConnectionUnixProcessID"));
    pidCall << serviceName;
    const QDBusReply<uint> pidReply = bus.call(pidCall, QDBus::Block, 1500);
    if (!pidReply.isValid() || pidReply.value() == 0) {
        errorOut = QStringLiteral("Failed to resolve caller PID on D-Bus.");
        return false;
    }

    QDBusMessage uidCall = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("GetConnectionUnixUser"));
    uidCall << serviceName;
    const QDBusReply<uint> uidReply = bus.call(uidCall, QDBus::Block, 1500);
    if (!uidReply.isValid()) {
        errorOut = QStringLiteral("Failed to resolve caller UID on D-Bus.");
        return false;
    }

    pidOut = pidReply.value();
    uidOut = uidReply.value();
    return true;
}

}  // namespace

PolkitHelper::PolkitHelper(const QDBusConnection& bus, QObject* parent)
    : QObject(parent), m_bus(bus) {
    ensurePolkitMetaTypes();
    refreshStatus();
}

void PolkitHelper::setProcessInfoResolver(ProcessInfoResolver resolver) {
    m_processResolver = std::move(resolver);
}

void PolkitHelper::setBusPeerResolver(BusPeerResolver resolver) {
    m_busPeerResolver = std::move(resolver);
}

void PolkitHelper::refreshStatus() {
    const bool prev = m_available;
    const QString prevSummary = m_statusSummary;

    m_available = m_bus.isConnected() && m_bus.interface() != nullptr &&
                  m_bus.interface()->isServiceRegistered(QStringLiteral("org.freedesktop.PolicyKit1")).value();

    m_statusSummary = m_available
                          ? QStringLiteral("Polkit authority active (unprivileged GUI + D-Bus auth)")
                          : QStringLiteral("Polkit authority unavailable on current D-Bus (fail-closed enforcement)");

    if (m_available != prev || m_statusSummary != prevSummary) {
        emit statusChanged();
    }
}

bool PolkitHelper::verifyCallerIdentity(const QDBusConnection& callerBus,
                                        const QString& callerBusName,
                                        quint32* pidOut,
                                        quint32* uidOut,
                                        quint64* startTimeOut,
                                        QString* errorOut) {
    m_lastAuthError.clear();
    const QString trimmed = callerBusName.trimmed();
    if (!isValidBusNameFormat(trimmed)) {
        m_lastAuthError = QStringLiteral("Missing or malformed D-Bus caller identity.");
        if (errorOut != nullptr) {
            *errorOut = m_lastAuthError;
        }
        return false;
    }

    quint32 busPid = 0;
    quint32 busUid = 0;
    QString peerErr;
    const bool peerOk = m_busPeerResolver
                            ? m_busPeerResolver(callerBus, trimmed, busPid, busUid, peerErr)
                            : defaultResolveBusPeer(callerBus, trimmed, busPid, busUid, peerErr);
    if (!peerOk || busPid == 0) {
        m_lastAuthError = peerErr.isEmpty()
                              ? QStringLiteral("Unable to verify D-Bus caller peer credentials.")
                              : peerErr;
        if (errorOut != nullptr) {
            *errorOut = m_lastAuthError;
        }
        return false;
    }

    quint32 procUid = 0;
    quint64 procStart = 0;
    QString procErr;
    const bool procOk = m_processResolver
                            ? m_processResolver(busPid, procUid, procStart, procErr)
                            : defaultResolveProcessInfo(busPid, procUid, procStart, procErr);
    if (!procOk || procStart == 0) {
        m_lastAuthError = procErr.isEmpty()
                              ? QStringLiteral("Unable to verify caller process identity.")
                              : procErr;
        if (errorOut != nullptr) {
            *errorOut = m_lastAuthError;
        }
        return false;
    }

    if (procUid != busUid) {
        m_lastAuthError =
            QStringLiteral("Caller PID/UID mismatch (D-Bus UID %1 vs process UID %2).")
                .arg(busUid)
                .arg(procUid);
        if (errorOut != nullptr) {
            *errorOut = m_lastAuthError;
        }
        return false;
    }

    const quint32 serviceEuid = static_cast<quint32>(::geteuid());
    if (serviceEuid != 0 && busUid != serviceEuid) {
        m_lastAuthError =
            QStringLiteral("Cross-user caller UID %1 rejected by unprivileged service (UID %2).")
                .arg(busUid)
                .arg(serviceEuid);
        if (errorOut != nullptr) {
            *errorOut = m_lastAuthError;
        }
        return false;
    }

    if (pidOut != nullptr) {
        *pidOut = busPid;
    }
    if (uidOut != nullptr) {
        *uidOut = busUid;
    }
    if (startTimeOut != nullptr) {
        *startTimeOut = procStart;
    }
    return true;
}

PolkitHelper::AuthResult PolkitHelper::authorizeUnixProcessSubject(const QString& actionId,
                                                                   quint32 pid,
                                                                   quint64 startTime,
                                                                   quint32 uid,
                                                                   bool allowUserInteraction) {
    refreshStatus();
    if (!m_available) {
        m_lastAuthError = QStringLiteral("Polkit authority unavailable on current D-Bus.");
        return AuthResult::ServiceUnavailable;
    }

    if (actionId.trimmed().isEmpty() || pid == 0 || startTime == 0) {
        m_lastAuthError = QStringLiteral("Invalid Polkit subject or action identifier.");
        return AuthResult::CallerIdentityInvalid;
    }

    detail::PolkitSubject subject;
    subject.kind = QStringLiteral("unix-process");
    subject.details.insert(QStringLiteral("pid"), pid);
    subject.details.insert(QStringLiteral("start-time"), startTime);
    subject.details.insert(QStringLiteral("uid"), static_cast<int>(uid));

    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.PolicyKit1"),
        QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
        QStringLiteral("org.freedesktop.PolicyKit1.Authority"),
        QStringLiteral("CheckAuthorization"));

    const QMap<QString, QString> emptyDetails;
    const uint flags = allowUserInteraction ? 1u : 0u;
    call << QVariant::fromValue(subject)
         << actionId
         << QVariant::fromValue(emptyDetails)
         << flags
         << QString();

    const QDBusMessage reply = m_bus.call(call, QDBus::Block, 3000);
    if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty()) {
        m_lastAuthError = reply.errorMessage().isEmpty()
                              ? QStringLiteral("Polkit authorization call failed.")
                              : reply.errorMessage();
        return AuthResult::ServiceUnavailable;
    }

    const QVariant first = reply.arguments().constFirst();
    if (!first.canConvert<QDBusArgument>()) {
        m_lastAuthError = QStringLiteral("Malformed Polkit authorization response.");
        return AuthResult::ServiceUnavailable;
    }

    detail::PolkitAuthResult authRes;
    first.value<QDBusArgument>() >> authRes;

    if (authRes.isAuthorized) {
        m_lastAuthError.clear();
        return AuthResult::Authorized;
    }
    if (authRes.isChallenge) {
        m_lastAuthError = QStringLiteral("Polkit authentication challenge incomplete or required.");
        return AuthResult::NeedsAuthOrAuthorized;
    }
    m_lastAuthError = QStringLiteral("Polkit authorization denied.");
    return AuthResult::Denied;
}

PolkitHelper::AuthResult PolkitHelper::checkAction(const QString& actionId,
                                                   bool allowUserInteraction) {
    m_lastAuthError.clear();
    const quint32 pid = static_cast<quint32>(QCoreApplication::applicationPid());
    quint32 uid = static_cast<quint32>(::geteuid());
    quint64 startTime = 0;
    QString err;
    const bool ok = m_processResolver
                        ? m_processResolver(pid, uid, startTime, err)
                        : defaultResolveProcessInfo(pid, uid, startTime, err);
    if (!ok || startTime == 0) {
        m_lastAuthError = err.isEmpty() ? QStringLiteral("Unable to inspect local process identity.") : err;
        return AuthResult::CallerIdentityInvalid;
    }
    return authorizeUnixProcessSubject(actionId, pid, startTime, uid, allowUserInteraction);
}

PolkitHelper::AuthResult PolkitHelper::checkCallerAction(const QString& actionId,
                                                         const QDBusConnection& callerBus,
                                                         const QString& callerBusName,
                                                         bool allowUserInteraction) {
    refreshStatus();
    if (!m_available) {
        m_lastAuthError = QStringLiteral("Polkit authority unavailable on current D-Bus.");
        return AuthResult::ServiceUnavailable;
    }

    quint32 pid = 0;
    quint32 uid = 0;
    quint64 startTime = 0;
    if (!verifyCallerIdentity(callerBus, callerBusName, &pid, &uid, &startTime, nullptr)) {
        return AuthResult::CallerIdentityInvalid;
    }

    return authorizeUnixProcessSubject(actionId, pid, startTime, uid, allowUserInteraction);
}

}  // namespace nova::appkit
