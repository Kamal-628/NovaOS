#include <QCoreApplication>

#include <cstdio>
#include <memory>

#include <nova/appkit/NovaRuntimePaths.h>

#include "BackupService.h"

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("nova-backup-daemon"));

    std::unique_ptr<nova::appkit::PrivateRuntimeLock> instanceLock;
    bool alreadyRunning = false;
    QString lockErr;
    if (!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-backup-daemon"), instanceLock, alreadyRunning, lockErr)) {
        if (alreadyRunning) {
            return 0;
        }
        std::fprintf(stderr, "nova-backup-daemon: %s\n", qPrintable(lockErr));
        return 1;
    }

    nova::backup::BackupService service;
    if (!service.startService()) {
        return 1;
    }
    return app.exec();
}
