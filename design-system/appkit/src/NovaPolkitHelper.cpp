#include "nova/appkit/NovaPolkitHelper.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QFile>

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
quint64 readSelfStartTimeJiffies() {
    QFile statFile(QStringLiteral("/proc/self/stat"));
    if (!statFile.open(QIODevice::ReadOnly)) {
        return 0;
    }
    const QByteArray raw = statFile.readAll();
    const int rparen = raw.lastIndexOf(')');
    if (rparen < 0) {
        return 0;
    }
    const QList<QByteArray> tail = raw.mid(rparen + 2).split(' ');
    // Field 22 in /proc/self/stat is index 19 after comm (field 2) + space.
    if (tail.size() > 19) {
        bool ok = false;
        const quint64 val = tail.at(19).toULongLong(&ok);
        if (ok) {
            return val;
        }
    }
    return 0;
}

}  // namespace

PolkitHelper::PolkitHelper(const QDBusConnection& bus, QObject* parent)
    : QObject(parent), m_bus(bus) {
    ensurePolkitMetaTypes();
    refreshStatus();
}

void PolkitHelper::refreshStatus() {
    const bool prev = m_available;
    const QString prevSummary = m_statusSummary;

    m_available = m_bus.isConnected() && m_bus.interface() != nullptr &&
                  m_bus.interface()->isServiceRegistered(QStringLiteral("org.freedesktop.PolicyKit1")).value();

    m_statusSummary = m_available
                          ? QStringLiteral("Polkit authority active (unprivileged GUI + D-Bus auth)")
                          : QStringLiteral("Polkit authority unavailable on current D-Bus (system daemon enforces access)");

    if (m_available != prev || m_statusSummary != prevSummary) {
        emit statusChanged();
    }
}

PolkitHelper::AuthResult PolkitHelper::checkAction(const QString& actionId,
                                                   bool allowUserInteraction,
                                                   const QString& callerBusName) {
    refreshStatus();
    if (!m_available) {
        return AuthResult::ServiceUnavailable;
    }

    detail::PolkitSubject subject;
    const QString trimmedCaller = callerBusName.trimmed();
    if (!trimmedCaller.isEmpty()) {
        subject.kind = QStringLiteral("system-bus-name");
        subject.details.insert(QStringLiteral("name"), trimmedCaller);
    } else {
        subject.kind = QStringLiteral("unix-process");
        subject.details.insert(QStringLiteral("pid"), static_cast<uint>(QCoreApplication::applicationPid()));
        subject.details.insert(QStringLiteral("start-time"), readSelfStartTimeJiffies());
    }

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
        return AuthResult::ServiceUnavailable;
    }

    const QVariant first = reply.arguments().constFirst();
    detail::PolkitAuthResult authRes;
    if (first.canConvert<QDBusArgument>()) {
        first.value<QDBusArgument>() >> authRes;
    }

    if (authRes.isAuthorized) {
        return AuthResult::Authorized;
    }
    if (authRes.isChallenge) {
        return AuthResult::NeedsAuthOrAuthorized;
    }
    return AuthResult::Denied;
}

}  // namespace nova::appkit
