#include <QCoreApplication>
#include <QDir>
#include <QLockFile>
#include <QStandardPaths>

#include "SecurityService.h"

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("nova-security-daemon"));

    QString runtimeDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtimeDir.isEmpty()) {
        runtimeDir = QDir::tempPath();
    }
    QDir().mkpath(runtimeDir);

    QLockFile instanceLock(QDir(runtimeDir).filePath(QStringLiteral("nova-security-daemon.lock")));
    instanceLock.setStaleLockTime(0);
    if (!instanceLock.tryLock(0)) {
        return 0;
    }

    nova::security::SecurityService service;
    if (!service.startService()) {
        return 1;
    }
    return app.exec();
}
