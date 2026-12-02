#include "nova/compositor/KWinDBusClient.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>

namespace nova::compositor {

namespace {
constexpr auto kKWinService = "org.kde.KWin";
constexpr auto kKWinPath = "/KWin";
constexpr auto kKWinInterface = "org.kde.KWin";
constexpr auto kEffectsPath = "/Effects";
constexpr auto kEffectsInterface = "org.kde.kwin.Effects";
}  // namespace

KWinDBusClient::KWinDBusClient(QObject* parent) : QObject(parent) {
    refresh();
}

bool KWinDBusClient::isKWinAvailable() const noexcept {
    return m_kwinAvailable;
}

QString KWinDBusClient::backendName() const {
    return m_kwinAvailable ? QStringLiteral("KWin Wayland (org.kde.KWin D-Bus)")
                           : QStringLiteral("Nova Embedded QtWaylandCompositor");
}

void KWinDBusClient::refresh() {
    bool available = false;
    const QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected() && bus.interface() != nullptr) {
        const QDBusReply<bool> registered = bus.interface()->isServiceRegistered(QString::fromLatin1(kKWinService));
        available = registered.isValid() && registered.value();
    }
    if (m_kwinAvailable != available) {
        m_kwinAvailable = available;
        emit availabilityChanged();
    }
}

int KWinDBusClient::currentKWinDesktop() const {
    if (!m_kwinAvailable) {
        return 1;
    }
    QDBusInterface iface(QString::fromLatin1(kKWinService),
                         QString::fromLatin1(kKWinPath),
                         QString::fromLatin1(kKWinInterface),
                         QDBusConnection::sessionBus());
    if (!iface.isValid()) {
        return 1;
    }
    const QDBusReply<int> reply = iface.call(QStringLiteral("currentDesktop"));
    return reply.isValid() ? reply.value() : 1;
}

bool KWinDBusClient::setCurrentDesktop(int desktopNumber) {
    if (!m_kwinAvailable || desktopNumber < 1) {
        return false;
    }
    QDBusInterface iface(QString::fromLatin1(kKWinService),
                         QString::fromLatin1(kKWinPath),
                         QString::fromLatin1(kKWinInterface),
                         QDBusConnection::sessionBus());
    if (!iface.isValid()) {
        return false;
    }
    const QDBusReply<bool> reply = iface.call(QStringLiteral("setCurrentDesktop"), desktopNumber);
    return reply.isValid() && reply.value();
}

bool KWinDBusClient::nextDesktop() {
    if (!m_kwinAvailable) {
        return false;
    }
    QDBusInterface iface(QString::fromLatin1(kKWinService),
                         QString::fromLatin1(kKWinPath),
                         QString::fromLatin1(kKWinInterface),
                         QDBusConnection::sessionBus());
    if (!iface.isValid()) {
        return false;
    }
    const QDBusMessage reply = iface.call(QStringLiteral("nextDesktop"));
    return reply.type() != QDBusMessage::ErrorMessage;
}

bool KWinDBusClient::previousDesktop() {
    if (!m_kwinAvailable) {
        return false;
    }
    QDBusInterface iface(QString::fromLatin1(kKWinService),
                         QString::fromLatin1(kKWinPath),
                         QString::fromLatin1(kKWinInterface),
                         QDBusConnection::sessionBus());
    if (!iface.isValid()) {
        return false;
    }
    const QDBusMessage reply = iface.call(QStringLiteral("previousDesktop"));
    return reply.type() != QDBusMessage::ErrorMessage;
}

bool KWinDBusClient::toggleOverviewEffect() {
    if (!m_kwinAvailable) {
        return false;
    }
    QDBusInterface iface(QString::fromLatin1(kKWinService),
                         QString::fromLatin1(kEffectsPath),
                         QString::fromLatin1(kEffectsInterface),
                         QDBusConnection::sessionBus());
    if (!iface.isValid()) {
        return false;
    }
    const QDBusMessage reply = iface.call(QStringLiteral("toggleEffect"), QStringLiteral("overview"));
    return reply.type() != QDBusMessage::ErrorMessage;
}

QString KWinDBusClient::querySupportInformation() const {
    if (!m_kwinAvailable) {
        return QStringLiteral("KWin D-Bus service org.kde.KWin is not active on this session.");
    }
    QDBusInterface iface(QString::fromLatin1(kKWinService),
                         QString::fromLatin1(kKWinPath),
                         QString::fromLatin1(kKWinInterface),
                         QDBusConnection::sessionBus());
    if (!iface.isValid()) {
        return {};
    }
    const QDBusReply<QString> reply = iface.call(QStringLiteral("supportInformation"));
    return reply.isValid() ? reply.value() : QString();
}

}  // namespace nova::compositor
