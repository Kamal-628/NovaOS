#include <QQmlContext>

#include "BackupClient.h"
#include "nova/appkit/NovaApplication.h"

int main(int argc, char* argv[]) {
    nova::appkit::NovaApplication app(argc, argv,
                                      QStringLiteral("nova-backup"),
                                      QStringLiteral("Nova Backup"));

    nova::backup::BackupClient backupClient;
    app.engine().rootContext()->setContextProperty(QStringLiteral("backup"), &backupClient);

    return app.runModule(QStringLiteral("Nova.Backup"), QStringLiteral("Main"));
}
