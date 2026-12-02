#include "SystemInfoProvider.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QFile>
#include <QProcessEnvironment>
#include <QSysInfo>
#include <QTextStream>

namespace nova::settings {

SystemInfoProvider::SystemInfoProvider(QObject* parent) : QObject(parent) {}

QString SystemInfoProvider::parseOsPrettyName(const QString& osReleaseContent) {
    const QStringList lines = osReleaseContent.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        if (line.startsWith(QStringLiteral("PRETTY_NAME="))) {
            QString value = line.mid(12).trimmed();
            if (value.size() >= 2 && value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"'))) {
                value = value.mid(1, value.size() - 2);
            }
            if (!value.isEmpty()) {
                return value;
            }
        }
    }
    return QStringLiteral("Linux");
}

QString SystemInfoProvider::osPrettyName() const {
    QFile file(QStringLiteral("/etc/os-release"));
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&file);
        return parseOsPrettyName(in.readAll());
    }
    return QSysInfo::prettyProductName();
}

QString SystemInfoProvider::kernelVersion() const {
    return QStringLiteral("%1 %2").arg(QSysInfo::kernelType(), QSysInfo::kernelVersion());
}

QString SystemInfoProvider::architecture() const {
    return QSysInfo::currentCpuArchitecture();
}

QString SystemInfoProvider::hostName() const {
    return QSysInfo::machineHostName();
}

QString SystemInfoProvider::qtVersion() const {
    return QString::fromLatin1(qVersion());
}

QString SystemInfoProvider::waylandDisplay() const {
    const QString val = QProcessEnvironment::systemEnvironment().value(QStringLiteral("WAYLAND_DISPLAY"));
    return val.isEmpty() ? QStringLiteral("Not set (offscreen/X11)") : val;
}

nova::compositor::DisplayModel* SystemInfoProvider::displayModel() noexcept {
    return &m_displayModel;
}

void SystemInfoProvider::syncDarkModeToShell(bool dark) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QDBusInterface shellIface(QStringLiteral("org.novaos.Shell1"),
                              QStringLiteral("/Shell"),
                              QStringLiteral("org.novaos.Shell1"),
                              bus);
    if (shellIface.isValid()) {
        shellIface.asyncCall(QStringLiteral("setDarkMode"), dark);
    }
}

void SystemInfoProvider::syncGlassOpacityToShell(qreal opacity) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QDBusInterface shellIface(QStringLiteral("org.novaos.Shell1"),
                              QStringLiteral("/Shell"),
                              QStringLiteral("org.novaos.Shell1"),
                              bus);
    if (shellIface.isValid()) {
        shellIface.asyncCall(QStringLiteral("setGlassOpacity"), opacity);
    }
}

void SystemInfoProvider::syncAccentColorToShell(const QString& hexColor) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QDBusInterface shellIface(QStringLiteral("org.novaos.Shell1"),
                              QStringLiteral("/Shell"),
                              QStringLiteral("org.novaos.Shell1"),
                              bus);
    if (shellIface.isValid()) {
        shellIface.asyncCall(QStringLiteral("setAccentColor"), hexColor);
    }
}

void SystemInfoProvider::syncReducedMotionToShell(bool reduced) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QDBusInterface shellIface(QStringLiteral("org.novaos.Shell1"),
                              QStringLiteral("/Shell"),
                              QStringLiteral("org.novaos.Shell1"),
                              bus);
    if (shellIface.isValid()) {
        shellIface.asyncCall(QStringLiteral("setReducedMotion"), reduced);
    }
}

void SystemInfoProvider::syncDockMagnificationToShell(bool enabled) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QDBusInterface shellIface(QStringLiteral("org.novaos.Shell1"),
                              QStringLiteral("/Shell"),
                              QStringLiteral("org.novaos.Shell1"),
                              bus);
    if (shellIface.isValid()) {
        shellIface.asyncCall(QStringLiteral("setDockMagnification"), enabled);
    }
}

void SystemInfoProvider::syncUiScaleToShell(qreal scale) {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QDBusInterface shellIface(QStringLiteral("org.novaos.Shell1"),
                              QStringLiteral("/Shell"),
                              QStringLiteral("org.novaos.Shell1"),
                              bus);
    if (shellIface.isValid()) {
        shellIface.asyncCall(QStringLiteral("setUiScale"), scale);
    }
}

}  // namespace nova::settings
