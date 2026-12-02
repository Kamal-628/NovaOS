#include <QQmlContext>

#include "PerformanceClient.h"
#include "nova/appkit/NovaApplication.h"

int main(int argc, char* argv[]) {
    nova::appkit::NovaApplication app(argc, argv,
                                      QStringLiteral("nova-performance"),
                                      QStringLiteral("Nova Performance Center"));

    nova::performance::PerformanceClient perfClient;
    app.engine().rootContext()->setContextProperty(QStringLiteral("perf"), &perfClient);

    return app.runModule(QStringLiteral("Nova.Performance"), QStringLiteral("Main"));
}
