#include <QQmlContext>

#include "TerminalController.h"
#include "nova/appkit/NovaApplication.h"

int main(int argc, char* argv[]) {
    nova::appkit::NovaApplication app(argc, argv,
                                      QStringLiteral("nova-terminal"),
                                      QStringLiteral("Nova Terminal"));

    nova::terminal::TerminalController term;
    if (app.preferences().contains(QStringLiteral("terminal/fontSize"))) {
        term.setFontSize(app.preferences().value(QStringLiteral("terminal/fontSize"), 13).toInt());
    }
    if (app.preferences().contains(QStringLiteral("terminal/dark"))) {
        term.setDarkTerminalTheme(app.preferences().value(QStringLiteral("terminal/dark"), true).toBool());
    }
    term.createTab();

    app.engine().rootContext()->setContextProperty(QStringLiteral("terminal"), &term);
    QObject::connect(&app.guiApp(), &QCoreApplication::aboutToQuit,
                     &term, &nova::terminal::TerminalController::closeAllTabs);

    return app.runModule(QStringLiteral("Nova.Terminal"), QStringLiteral("Main"));
}
