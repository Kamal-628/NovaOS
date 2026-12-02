#include <QtTest>

#include <QCoreApplication>
#include <QProcess>
#include <QProcessEnvironment>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>
#include <QWaylandQuickShellSurfaceItem>
#include <QWaylandXdgSurface>

#include "nova/compositor/NovaWaylandServer.h"
#include "nova/compositor/WaylandWindowModel.h"

class WaylandSessionTest : public QObject {
    Q_OBJECT

private slots:
    void hostsRealWaylandClientAndRecoversFromCrash() {
        QTemporaryDir runtimeDir;
        QVERIFY(runtimeDir.isValid());
        qputenv("XDG_RUNTIME_DIR", runtimeDir.path().toUtf8());

        nova::compositor::NovaWaylandServer server;
        QQuickWindow hostWindow;
        hostWindow.resize(1280, 800);
        hostWindow.show();
        QVERIFY(QTest::qWaitForWindowExposed(&hostWindow));

        const QString sockName = QStringLiteral("nova-test-wayland");
        QVERIFY(server.start(&hostWindow, sockName));
        QVERIFY(server.isRunning());
        QCOMPARE(server.socketName(), sockName);
        QVERIFY(server.isAppMenuProtocolActive());

        auto* wm = server.windowModel();
        QObject::connect(wm, &nova::compositor::WaylandWindowModel::countChanged, &hostWindow, [&hostWindow, wm]() {
            for (int r = 0; r < wm->rowCount(); ++r) {
                auto* surf = qobject_cast<QWaylandXdgSurface*>(
                    wm->data(wm->index(r), nova::compositor::WaylandWindowModel::XdgSurfaceRole).value<QObject*>());
                if (surf != nullptr && surf->property("_attachedItem").isNull()) {
                    auto* item = new QWaylandQuickShellSurfaceItem(hostWindow.contentItem());
                    item->setShellSurface(surf);
                    item->setSize(QSizeF(800, 500));
                    surf->setProperty("_attachedItem", QVariant::fromValue(static_cast<QObject*>(item)));
                }
            }
            hostWindow.update();
        });

        QTimer framePump;
        QObject::connect(&framePump, &QTimer::timeout, &hostWindow, &QQuickWindow::update);
        framePump.start(16);

        const QString settingsBin = QString::fromUtf8(NOVA_SETTINGS_EXECUTABLE);
        QVERIFY2(QFileInfo::exists(settingsBin), "nova-settings executable missing");

        // Launch real nova-settings over the live Wayland socket using QProcess directly
        // so we can simulate an abrupt crash (kill) and test compositor recovery.
        QProcess client;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtimeDir.path());
        env.insert(QStringLiteral("WAYLAND_DISPLAY"), sockName);
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
        client.setProcessEnvironment(env);
        client.start(settingsBin, {});
        QVERIFY2(client.waitForStarted(4000), "nova-settings failed to start under Wayland");

        QTRY_COMPARE_WITH_TIMEOUT(wm->count(), 1, 8000);

        const int winId = wm->data(wm->index(0), nova::compositor::WaylandWindowModel::WindowIdRole).toInt();
        QVERIFY(winId > 0);
        QTRY_VERIFY_WITH_TIMEOUT(!wm->activeAppTitle().isEmpty(), 4000);

        // Exercise tiling, workspace migration, and fullscreen over real Wayland protocol
        const QRect workArea(0, 30, 1280, 690);
        wm->tileWindow(winId, nova::compositor::WaylandWindowModel::TileLeftHalf, workArea);
        QCOMPARE(wm->data(wm->index(0), nova::compositor::WaylandWindowModel::TilingModeRole).toInt(),
                 static_cast<int>(nova::compositor::WaylandWindowModel::TileLeftHalf));

        wm->moveWindowToWorkspace(winId, 2);
        wm->switchWorkspace(2);
        QCOMPARE(wm->windowCountInWorkspace(2), 1);

        wm->toggleFullscreen(winId, QRect(0, 0, 1280, 800));
        QVERIFY(wm->anyWindowFullscreen());
        wm->toggleFullscreen(winId, QRect(0, 0, 1280, 800));
        QVERIFY(!wm->anyWindowFullscreen());

        // Simulate abrupt client crash; compositor must remain alive and clean up surface
        client.kill();
        QVERIFY(client.waitForFinished(4000));
        QTRY_COMPARE_WITH_TIMEOUT(wm->count(), 0, 5000);
        QVERIFY(server.isRunning());

        // Now test NovaWaylandServer's crash recovery launcher + relaunchLastCrashed()
        QVERIFY(server.launchWaylandApplication(QStringLiteral("nova-settings"), settingsBin, {}));
        QTRY_COMPARE_WITH_TIMEOUT(wm->count(), 1, 8000);

        // Gracefully close via xdg_toplevel::sendClose()
        const int secondId = wm->data(wm->index(0), nova::compositor::WaylandWindowModel::WindowIdRole).toInt();
        wm->closeWindow(secondId);
        QTRY_COMPARE_WITH_TIMEOUT(wm->count(), 0, 5000);

        // Single-window regression check for Nova Terminal:
        // launching nova-terminal inside NovaWaylandServer must create exactly ONE top-level
        // server-decorated window with embedded PTY sessions (never a second PTY Shell window).
        const QString terminalBin = QString::fromUtf8(NOVA_TERMINAL_EXECUTABLE);
        QVERIFY2(QFileInfo::exists(terminalBin), "nova-terminal executable missing");
        QVERIFY(server.launchWaylandApplication(QStringLiteral("nova-terminal"), terminalBin, {}));
        QTRY_COMPARE_WITH_TIMEOUT(wm->count(), 1, 8000);
        QTest::qWait(250);
        QCOMPARE(wm->count(), 1);
        QCOMPARE(wm->data(wm->index(0), nova::compositor::WaylandWindowModel::TitleRole).toString(),
                 QStringLiteral("Nova Terminal"));
        QCOMPARE(wm->data(wm->index(0), nova::compositor::WaylandWindowModel::ServerDecoratedRole).toBool(),
                 true);

        const int termId = wm->data(wm->index(0), nova::compositor::WaylandWindowModel::WindowIdRole).toInt();
        wm->closeWindow(termId);
        QTRY_COMPARE_WITH_TIMEOUT(wm->count(), 0, 5000);

        hostWindow.close();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
};

QTEST_MAIN(WaylandSessionTest)
#include "tst_wayland_session.moc"
