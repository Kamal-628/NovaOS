#include "PolkitHelper.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>

namespace nova::settings::detail {

struct PolkitSubject {
    QString kind;
    QVariantMap details;
};

struct PolkitAuthResult {
    bool isAuthorized = false;
    bool isChallenge = false;
    QMap<QString, QString> details;
};

}  // namespace nova::settings::detail

Q_DECLARE_METATYPE(nova::settings::detail::PolkitSubject)
Q_DECLARE_METATYPE(nova::settings::detail::PolkitAuthResult)

namespace nova::settings::detail {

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

}  // namespace nova::settings::detail

namespace nova::settings {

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
}  // namespace

PolkitHelper::PolkitHelper(const QDBusConnection& systemBus, QObject* parent)
    : QObject(parent), m_bus(systemBus) {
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

PolkitHelper::AuthResult PolkitHelper::checkAction(const QString& actionId, bool allowUserInteraction) {
    refreshStatus();
    if (!m_available) {
        return AuthResult::ServiceUnavailable;
    }

    detail::PolkitSubject subject;
    subject.kind = QStringLiteral("unix-process");
    subject.details.insert(QStringLiteral("pid"), static_cast<uint>(QCoreApplication::applicationPid()));
    subject.details.insert(QStringLiteral("start-time"), static_cast<quint64>(0));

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

}  // namespace nova::settings
