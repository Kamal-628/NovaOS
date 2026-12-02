#include <QQmlContext>

#include "PreviewController.h"
#include "nova/appkit/NovaApplication.h"

int main(int argc, char* argv[]) {
    nova::appkit::NovaApplication app(argc, argv,
                                      QStringLiteral("nova-preview"),
                                      QStringLiteral("Nova Preview"));

    nova::preview::PreviewController preview;
    if (argc > 1) {
        preview.openFile(QString::fromLocal8Bit(argv[1]));
    }

    app.engine().rootContext()->setContextProperty(QStringLiteral("preview"), &preview);

    return app.runModule(QStringLiteral("Nova.Preview"), QStringLiteral("Main"));
}
