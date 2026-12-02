#include <QtTest/QtTest>

#include "BluetoothBackend.h"
#include "NetworkManagerBackend.h"
#include "PolkitHelper.h"
#include "ShellController.h"
#include "SystemBackend.h"
#include "SystemInfoProvider.h"
#include "nova/appkit/NovaApplication.h"
#include "nova/appkit/NovaPreferences.h"
#include "nova/appkit/NovaThemeController.h"
#include "nova/designsystem/NovaTheme.h"

#include <QColor>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

using nova::appkit::NovaApplication;
using nova::appkit::NovaPreferences;
using nova::appkit::NovaThemeController;
using nova::designsystem::NovaTheme;

namespace {

QObject* findQObjectOrQuickItem(QObject* node, const QString& name) {
    if (!node) {
        return nullptr;
    }
    if (node->objectName() == name) {
        return node;
    }
    for (QObject* child : node->children()) {
        if (QObject* found = findQObjectOrQuickItem(child, name)) {
            return found;
        }
    }
    if (auto* window = qobject_cast<QQuickWindow*>(node)) {
        if (QObject* found = findQObjectOrQuickItem(window->contentItem(), name)) {
            return found;
        }
    }
    if (auto* item = qobject_cast<QQuickItem*>(node)) {
        for (QQuickItem* childItem : item->childItems()) {
            if (QObject* found = findQObjectOrQuickItem(childItem, name)) {
                return found;
            }
        }
    }
    return nullptr;
}

int runChildWriteSettings(int argc, char* argv[]) {
    NovaApplication app(argc, argv,
                        QStringLiteral("nova-settings"),
                        QStringLiteral("Nova System Settings"));

    int exitCode = 0;
    {
        nova::settings::SystemInfoProvider sysInfo;
        nova::settings::SystemBackend sysBackend;
        nova::settings::PolkitHelper polkitHelper;
        nova::settings::NetworkManagerBackend networkBackend(QDBusConnection::systemBus(), &polkitHelper);
        nova::settings::BluetoothBackend bluetoothBackend(QDBusConnection::systemBus());

        auto& engine = app.engine();
        engine.addImportPath(QStringLiteral(NOVA_QML_IMPORT_DIR));
        engine.rootContext()->setContextProperty(QStringLiteral("systemInfo"), &sysInfo);
        engine.rootContext()->setContextProperty(QStringLiteral("systemBackend"), &sysBackend);
        engine.rootContext()->setContextProperty(QStringLiteral("polkitHelper"), &polkitHelper);
        engine.rootContext()->setContextProperty(QStringLiteral("networkBackend"), &networkBackend);
        engine.rootContext()->setContextProperty(QStringLiteral("bluetoothBackend"), &bluetoothBackend);
        engine.load(QUrl::fromLocalFile(
            QStringLiteral(NOVA_SOURCE_DIR "/applications/nova-settings/qml/Main.qml")));
        QCoreApplication::processEvents();
        if (engine.rootObjects().isEmpty()) {
            qWarning("Failed to load Nova.Settings Main.qml in child-write");
            return 2;
        }

        // Exercise real QML UI interactions (Accent swatch mouse click + sliders/switches)
        QObject* rootObj = engine.rootObjects().constFirst();
        auto* window = qobject_cast<QQuickWindow*>(rootObj);
        QObject* modeCtrl = findQObjectOrQuickItem(rootObj, QStringLiteral("appearanceModeControl"));
        auto* swatchItem = qobject_cast<QQuickItem*>(
            findQObjectOrQuickItem(rootObj, QStringLiteral("accentSwatch_#A855F7")));
        QObject* opacitySlider = findQObjectOrQuickItem(rootObj, QStringLiteral("glassOpacitySlider"));
        QObject* magSwitch = findQObjectOrQuickItem(rootObj, QStringLiteral("dockMagnificationSwitch"));
        QObject* motionSwitch = findQObjectOrQuickItem(rootObj, QStringLiteral("reducedMotionSwitch"));
        QObject* scaleSlider = findQObjectOrQuickItem(rootObj, QStringLiteral("uiScaleSlider"));

        if (!window || !modeCtrl || !swatchItem || !opacitySlider || !magSwitch || !motionSwitch || !scaleSlider) {
            qWarning("Missing QML controls in child-write");
            exitCode = 4;
        } else {
            window->show();
            QCoreApplication::processEvents();
            const QPoint swatchCenter =
                swatchItem->mapToScene(QPointF(swatchItem->width() * 0.5, swatchItem->height() * 0.5))
                    .toPoint();
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, swatchCenter);
            QMetaObject::invokeMethod(modeCtrl, "activated", Q_ARG(int, 1));
            QMetaObject::invokeMethod(opacitySlider, "valueEdited", Q_ARG(qreal, 0.62));
            QMetaObject::invokeMethod(magSwitch, "toggled", Q_ARG(bool, false));
            QMetaObject::invokeMethod(motionSwitch, "toggled", Q_ARG(bool, true));
            QMetaObject::invokeMethod(scaleSlider, "valueEdited", Q_ARG(qreal, 1.15));
            QCoreApplication::processEvents();
            app.themeController().sync();
        }

        qDeleteAll(engine.rootObjects());
        QCoreApplication::processEvents();
    }

    return exitCode;
}

int runChildReadSettings(int argc, char* argv[]) {
    NovaApplication app(argc, argv,
                        QStringLiteral("nova-settings"),
                        QStringLiteral("Nova System Settings"));

    int exitCode = 0;
    {
        nova::settings::SystemInfoProvider sysInfo;
        nova::settings::SystemBackend sysBackend;
        nova::settings::PolkitHelper polkitHelper;
        nova::settings::NetworkManagerBackend networkBackend(QDBusConnection::systemBus(), &polkitHelper);
        nova::settings::BluetoothBackend bluetoothBackend(QDBusConnection::systemBus());

        auto& engine = app.engine();
        engine.addImportPath(QStringLiteral(NOVA_QML_IMPORT_DIR));
        engine.rootContext()->setContextProperty(QStringLiteral("systemInfo"), &sysInfo);
        engine.rootContext()->setContextProperty(QStringLiteral("systemBackend"), &sysBackend);
        engine.rootContext()->setContextProperty(QStringLiteral("polkitHelper"), &polkitHelper);
        engine.rootContext()->setContextProperty(QStringLiteral("networkBackend"), &networkBackend);
        engine.rootContext()->setContextProperty(QStringLiteral("bluetoothBackend"), &bluetoothBackend);
        engine.load(QUrl::fromLocalFile(
            QStringLiteral(NOVA_SOURCE_DIR "/applications/nova-settings/qml/Main.qml")));
        QCoreApplication::processEvents();
        if (engine.rootObjects().isEmpty()) {
            qWarning("Failed to load Nova.Settings Main.qml in child-read");
            return 2;
        }

        auto* theme = NovaTheme::instance();
        if (theme->darkMode() != false ||
            NovaThemeController::canonicalAccentHex(theme->accentColor()) != QStringLiteral("#A855F7") ||
            !qFuzzyCompare(theme->glassOpacity(), 0.62) ||
            theme->dockMagnification() != false ||
            theme->reducedMotion() != true ||
            !qFuzzyCompare(theme->uiScale(), 1.15)) {
            qWarning("NovaTheme mismatch on Settings restart: dark=%d accent=%s opacity=%f mag=%d motion=%d scale=%f",
                     theme->darkMode(),
                     qPrintable(theme->accentColor().name()),
                     theme->glassOpacity(),
                     theme->dockMagnification(),
                     theme->reducedMotion(),
                     theme->uiScale());
            exitCode = 3;
        } else {
            QObject* rootObj = engine.rootObjects().constFirst();
            QObject* selectedSwatch = findQObjectOrQuickItem(rootObj, QStringLiteral("accentSwatch_#A855F7"));
            QObject* defaultSwatch = findQObjectOrQuickItem(rootObj, QStringLiteral("accentSwatch_#0EA5E9"));
            QObject* modeCtrl = findQObjectOrQuickItem(rootObj, QStringLiteral("appearanceModeControl"));
            QObject* opacitySlider = findQObjectOrQuickItem(rootObj, QStringLiteral("glassOpacitySlider"));
            QObject* magSwitch = findQObjectOrQuickItem(rootObj, QStringLiteral("dockMagnificationSwitch"));
            QObject* motionSwitch = findQObjectOrQuickItem(rootObj, QStringLiteral("reducedMotionSwitch"));

            if (!selectedSwatch || !defaultSwatch || !modeCtrl || !opacitySlider || !magSwitch || !motionSwitch) {
                qWarning("Missing QML controls: sel=%d def=%d mode=%d op=%d mag=%d mot=%d",
                         selectedSwatch != nullptr,
                         defaultSwatch != nullptr,
                         modeCtrl != nullptr,
                         opacitySlider != nullptr,
                         magSwitch != nullptr,
                         motionSwitch != nullptr);
                exitCode = 4;
            } else if (!selectedSwatch->property("selected").toBool() ||
                       defaultSwatch->property("selected").toBool()) {
                qWarning("Accent swatch selection indicator mismatch: sel=%d (%s) def=%d (%s) theme=%s",
                         selectedSwatch->property("selected").toBool(),
                         qPrintable(selectedSwatch->property("color").toString()),
                         defaultSwatch->property("selected").toBool(),
                         qPrintable(defaultSwatch->property("color").toString()),
                         qPrintable(theme->accentColor().name()));
                exitCode = 5;
            } else if (modeCtrl->property("currentIndex").toInt() != 1 ||
                       !qFuzzyCompare(opacitySlider->property("value").toReal(), 0.62) ||
                       magSwitch->property("checked").toBool() != false ||
                       motionSwitch->property("checked").toBool() != true) {
                qWarning("QML control state mismatch after restart");
                exitCode = 6;
            }
        }

        qDeleteAll(engine.rootObjects());
        QCoreApplication::processEvents();
    }

    return exitCode;
}

int runChildShellRead(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("NovaOS"));
    app.setApplicationName(QStringLiteral("nova-shell"));

    nova::shell::ShellController shell;
    Q_UNUSED(shell);

    auto* theme = NovaTheme::instance();
    if (theme->darkMode() != false ||
        NovaThemeController::canonicalAccentHex(theme->accentColor()) != QStringLiteral("#A855F7") ||
        !qFuzzyCompare(theme->glassOpacity(), 0.62) ||
        theme->dockMagnification() != false ||
        theme->reducedMotion() != true ||
        !qFuzzyCompare(theme->uiScale(), 1.15)) {
        qWarning("ShellController did not load shared Appearance preferences");
        return 7;
    }
    return 0;
}

}  // namespace

class TestAppearancePersistence : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_xdgDir;

    void resetXdgDir() {
        QVERIFY(m_xdgDir.isValid());
        QDir dir(m_xdgDir.path());
        const QStringList entries = dir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries);
        for (const QString& entry : entries) {
            QDir(dir.filePath(entry)).removeRecursively();
        }
        const QString cfg = m_xdgDir.filePath(QStringLiteral("config"));
        const QString data = m_xdgDir.filePath(QStringLiteral("data"));
        QVERIFY(QDir().mkpath(cfg));
        QVERIFY(QDir().mkpath(data));
        qputenv("XDG_CONFIG_HOME", cfg.toUtf8());
        qputenv("XDG_DATA_HOME", data.toUtf8());
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    }

private slots:
    void init() {
        resetXdgDir();
    }

    void test1_selectAccentColorAndAllPrefsSaveImmediately() {
        NovaTheme theme(nullptr);
        NovaThemeController ctrl(&theme);

        QSignalSpy savedSpy(&ctrl, &NovaThemeController::preferencesSaved);
        ctrl.setAccentColor(QStringLiteral("#6366F1"));
        QCOMPARE(NovaThemeController::canonicalAccentHex(theme.accentColor()),
                 QStringLiteral("#6366F1"));
        QVERIFY(savedSpy.count() >= 1);

        ctrl.setDarkMode(false);
        ctrl.setGlassOpacity(0.55);
        ctrl.setDockMagnification(false);
        ctrl.setReducedMotion(true);
        ctrl.setUiScale(1.25);

        QSettings verifySettings(QStringLiteral("NovaOS"), QStringLiteral("novaos"));
        verifySettings.sync();
        QCOMPARE(verifySettings.value(QStringLiteral("appearance/accentColor")).toString(),
                 QStringLiteral("#6366F1"));
        QCOMPARE(verifySettings.value(QStringLiteral("appearance/darkMode")).toBool(), false);
        QCOMPARE(verifySettings.value(QStringLiteral("appearance/glassOpacity")).toReal(), 0.55);
        QCOMPARE(verifySettings.value(QStringLiteral("appearance/dockMagnification")).toBool(), false);
        QCOMPARE(verifySettings.value(QStringLiteral("appearance/reducedMotion")).toBool(), true);
        QCOMPARE(verifySettings.value(QStringLiteral("appearance/uiScale")).toReal(), 1.25);
    }

    void test2_destroyAndRecreateControllerRestoresSelection() {
        {
            NovaTheme theme1(nullptr);
            NovaThemeController ctrl1(&theme1);
            ctrl1.setAccentColor(QStringLiteral("#10B981"));
            ctrl1.setDarkMode(false);
            ctrl1.setGlassOpacity(0.84);
            ctrl1.setDockMagnification(false);
            ctrl1.setReducedMotion(true);
        }

        // Fresh theme instance starts at default #0EA5E9 before controller loads disk state.
        NovaTheme theme2(nullptr);
        QCOMPARE(NovaThemeController::canonicalAccentHex(theme2.accentColor()),
                 QStringLiteral("#0EA5E9"));

        NovaThemeController ctrl2(&theme2);
        QCOMPARE(NovaThemeController::canonicalAccentHex(theme2.accentColor()),
                 QStringLiteral("#10B981"));
        QCOMPARE(theme2.darkMode(), false);
        QCOMPARE(theme2.glassOpacity(), 0.84);
        QCOMPARE(theme2.dockMagnification(), false);
        QCOMPARE(theme2.reducedMotion(), true);
    }

    void test3_to_7_and_9_restartSettingsAndShellProcesses() {
        const QString exe = QCoreApplication::applicationFilePath();

        QProcess writer;
        writer.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
        writer.start(exe, {QStringLiteral("--child-write-settings")});
        QVERIFY2(writer.waitForFinished(15000), "Settings writer subprocess timed out");
        QCOMPARE(writer.exitCode(), 0);

        // Restart Settings process and verify saved color, mode, opacity, magnification, motion & QML swatch.
        QProcess reader;
        reader.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
        reader.start(exe, {QStringLiteral("--child-read-settings")});
        QVERIFY2(reader.waitForFinished(15000), "Settings reader subprocess timed out");
        QVERIFY2(reader.exitCode() == 0,
                 (reader.readAllStandardError() + reader.readAllStandardOutput()).constData());

        // Launch ShellController process and verify Nova Shell reads the exact same shared preferences.
        QProcess shellReader;
        shellReader.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
        shellReader.start(exe, {QStringLiteral("--child-shell-read")});
        QVERIFY2(shellReader.waitForFinished(15000), "Shell reader subprocess timed out");
        QVERIFY2(shellReader.exitCode() == 0,
                 (shellReader.readAllStandardError() + shellReader.readAllStandardOutput()).constData());
    }

    void test8_invalidSavedValuesFallBackSafely() {
        const QString cfgPath =
            QSettings(QStringLiteral("NovaOS"), QStringLiteral("novaos")).fileName();
        QVERIFY(QDir().mkpath(QFileInfo(cfgPath).absolutePath()));

        QFile f(cfgPath);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("[appearance]\n"
                "darkMode=not_a_boolean\n"
                "accentColor=not-a-color\n"
                "glassOpacity=invalid_float\n"
                "dockMagnification=maybe\n"
                "reducedMotion=corrupt\n"
                "uiScale=999.0\n");
        f.close();

        NovaTheme theme(nullptr);
        NovaThemeController ctrl(&theme);
        QCOMPARE(theme.darkMode(), NovaThemeController::kDefaultDarkMode);
        QCOMPARE(NovaThemeController::canonicalAccentHex(theme.accentColor()),
                 NovaThemeController::defaultAccentHex());
        QCOMPARE(theme.glassOpacity(), NovaThemeController::kDefaultGlassOpacity);
        QCOMPARE(theme.dockMagnification(), NovaThemeController::kDefaultDockMagnification);
        QCOMPARE(theme.reducedMotion(), NovaThemeController::kDefaultReducedMotion);
        QCOMPARE(theme.uiScale(), NovaThemeController::kDefaultUiScale);
    }

    void test10_startupDoesNotOverwriteUserPreferencesWithDefaults() {
        // Case A: Empty config directory -> startup does not synthesize defaults onto disk.
        {
            NovaTheme theme(nullptr);
            NovaThemeController ctrl(&theme);
            QVERIFY(!QFile::exists(ctrl.storagePath()));
        }

        // Case B: Partial saved preferences -> startup preserves exact keys without writing missing defaults.
        const QString cfgPath =
            QSettings(QStringLiteral("NovaOS"), QStringLiteral("novaos")).fileName();
        QVERIFY(QDir().mkpath(QFileInfo(cfgPath).absolutePath()));
        {
            QFile f(cfgPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write("[appearance]\n"
                    "accentColor=#F59E0B\n"
                    "darkMode=false\n");
        }

        NovaTheme theme(nullptr);
        NovaThemeController ctrl(&theme);
        QCOMPARE(NovaThemeController::canonicalAccentHex(theme.accentColor()),
                 QStringLiteral("#F59E0B"));
        QCOMPARE(theme.darkMode(), false);

        QSettings check(QStringLiteral("NovaOS"), QStringLiteral("novaos"));
        check.sync();
        QCOMPARE(check.value(QStringLiteral("appearance/accentColor")).toString(),
                 QStringLiteral("#F59E0B"));
        QVERIFY(!check.contains(QStringLiteral("appearance/glassOpacity")));
        QVERIFY(!check.contains(QStringLiteral("appearance/dockMagnification")));
        QVERIFY(!check.contains(QStringLiteral("appearance/reducedMotion")));
    }

    void test11_livePropagationBetweenControllersWithoutRestart() {
        NovaTheme settingsTheme(nullptr);
        NovaTheme appTheme(nullptr);

        NovaThemeController settingsCtrl(&settingsTheme, true);
        NovaThemeController nativeAppCtrl(&appTheme, true);

        settingsCtrl.setAccentColor(QStringLiteral("#EF4444"));
        settingsCtrl.setDarkMode(false);
        settingsCtrl.setDockMagnification(false);

        // Allow Qt file watcher / D-Bus event delivery, and verify native app theme updates live.
        QTRY_COMPARE_WITH_TIMEOUT(
            NovaThemeController::canonicalAccentHex(appTheme.accentColor()),
            QStringLiteral("#EF4444"),
            2000);
        QCOMPARE(appTheme.darkMode(), false);
        QCOMPARE(appTheme.dockMagnification(), false);
    }
};

int main(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QLatin1String("--child-write-settings")) {
            return runChildWriteSettings(argc, argv);
        }
        if (arg == QLatin1String("--child-read-settings")) {
            return runChildReadSettings(argc, argv);
        }
        if (arg == QLatin1String("--child-shell-read")) {
            return runChildShellRead(argc, argv);
        }
    }

    QGuiApplication app(argc, argv);
    TestAppearancePersistence tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "tst_appearance.moc"
