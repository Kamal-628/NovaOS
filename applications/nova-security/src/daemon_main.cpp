#include <QCoreApplication>

#include <cstdio>
#include <memory>

#include <nova/appkit/NovaRuntimePaths.h>

#include "SecurityService.h"

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("nova-security-daemon"));

    std::unique_ptr<nova::appkit::PrivateRuntimeLock> instanceLock;
    bool alreadyRunning = false;
    QString lockErr;
    if (!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-security-daemon"), instanceLock, alreadyRunning, lockErr)) {
        if (alreadyRunning) {
            return 0;
        }
        std::fprintf(stderr, "nova-security-daemon: %s\n", qPrintable(lockErr));
        return 1;
    }

    nova::security::SecurityService service;
    if (!service.startService()) {
        return 1;
    }
    return app.exec();
}
