#include <QtQuickTest>
#include <QQmlEngine>

class QmlTestSetup : public QObject {
    Q_OBJECT

public slots:
    void qmlEngineAvailable(QQmlEngine* engine) {
        engine->addImportPath(QStringLiteral("qrc:/qt/qml"));
    }
};

QUICK_TEST_MAIN_WITH_SETUP(nova_qml_tests, QmlTestSetup)
#include "main.moc"
