#include <QQmlContext>

#include "FinderController.h"
#include "nova/appkit/NovaApplication.h"

int main(int argc, char* argv[]) {
    nova::appkit::NovaApplication app(argc, argv,
                                      QStringLiteral("nova-finder"),
                                      QStringLiteral("Nova Finder"));

    nova::finder::FinderController finder;
    if (argc > 1) {
        finder.navigateTo(QString::fromLocal8Bit(argv[1]));
    }

    app.engine().rootContext()->setContextProperty(QStringLiteral("finder"), &finder);

    return app.runModule(QStringLiteral("Nova.Finder"), QStringLiteral("Main"));
}
