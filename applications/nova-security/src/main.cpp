#include <QQmlContext>

#include "SecurityClient.h"
#include "nova/appkit/NovaApplication.h"

int main(int argc, char* argv[]) {
    nova::appkit::NovaApplication app(argc, argv,
                                      QStringLiteral("nova-security"),
                                      QStringLiteral("Nova Security Center"));

    nova::security::SecurityClient securityClient;
    app.engine().rootContext()->setContextProperty(QStringLiteral("sec"), &securityClient);

    return app.runModule(QStringLiteral("Nova.Security"), QStringLiteral("Main"));
}
