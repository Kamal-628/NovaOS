#include <QQmlContext>

#include "UpdaterClient.h"
#include "nova/appkit/NovaApplication.h"

int main(int argc, char* argv[]) {
    nova::appkit::NovaApplication app(argc, argv,
                                      QStringLiteral("nova-updater"),
                                      QStringLiteral("Nova Update & Recovery"));

    nova::updater::UpdaterClient updaterClient;
    app.engine().rootContext()->setContextProperty(QStringLiteral("updater"), &updaterClient);

    return app.runModule(QStringLiteral("Nova.Updater"), QStringLiteral("Main"));
}
