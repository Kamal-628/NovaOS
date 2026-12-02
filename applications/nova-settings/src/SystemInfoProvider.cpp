#include "SystemInfoProvider.h"

#include <QFile>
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

}  // namespace nova::settings
