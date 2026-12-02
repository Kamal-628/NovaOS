#include <QtTest>

#include "nova/compositor/DesktopAppScanner.h"
#include "nova/compositor/DisplayModel.h"
#include "nova/compositor/KWinDBusClient.h"
#include "nova/compositor/WaylandWindowModel.h"

class KWinBridgeTest : public QObject {
    Q_OBJECT

private slots:
    void parsesDesktopFileAndStripsFieldCodes() {
        const QString desktopContent = QStringLiteral(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=Nova Sample Editor\n"
            "Exec=/usr/bin/sample-editor --new %U\n"
            "Categories=Utility;Development;\n"
            "Terminal=false\n"
            "[Desktop Action NewWindow]\n"
            "Name=Ignored Action\n");

        nova::compositor::DesktopApplicationEntry entry;
        QVERIFY(nova::compositor::DesktopAppScanner::parseDesktopFileContent(
            QStringLiteral("sample.desktop"), desktopContent, entry));
        QCOMPARE(entry.name, QStringLiteral("Nova Sample Editor"));
        QCOMPARE(entry.execProgram, QStringLiteral("/usr/bin/sample-editor"));
        QCOMPARE(entry.execArgs, QStringList{QStringLiteral("--new")});
        QCOMPARE(entry.category, QStringLiteral("Utilities"));
        QVERIFY(!entry.terminal);

        const QString hiddenContent = QStringLiteral(
            "[Desktop Entry]\n"
            "Type=Application\n"
            "Name=Hidden\n"
            "Exec=hidden\n"
            "NoDisplay=true\n");
        QVERIFY(!nova::compositor::DesktopAppScanner::parseDesktopFileContent(
            QStringLiteral("hidden.desktop"), hiddenContent, entry));
    }

    void computesWindowTilingGeometries() {
        const QRect workArea(0, 30, 1280, 690);
        const QRect left = nova::compositor::WaylandWindowModel::computeTiledGeometry(
            workArea, nova::compositor::WaylandWindowModel::TileLeftHalf);
        const QRect right = nova::compositor::WaylandWindowModel::computeTiledGeometry(
            workArea, nova::compositor::WaylandWindowModel::TileRightHalf);
        const QRect maxRect = nova::compositor::WaylandWindowModel::computeTiledGeometry(
            workArea, nova::compositor::WaylandWindowModel::TileMaximized);

        QVERIFY(left.width() > 500 && right.width() > 500);
        QVERIFY(left.right() < right.left());
        QCOMPARE(left.height(), right.height());
        QVERIFY(maxRect.width() > left.width());
    }

    void managesWorkspacesWithinBounds() {
        nova::compositor::WaylandWindowModel model;
        QCOMPARE(model.workspaceCount(), 4);
        QCOMPARE(model.currentWorkspace(), 0);

        model.switchWorkspace(2);
        QCOMPARE(model.currentWorkspace(), 2);

        model.switchWorkspace(99);
        QCOMPARE(model.currentWorkspace(), 3);

        const int addedIdx = model.addWorkspace();
        QCOMPARE(addedIdx, 4);
        QCOMPARE(model.workspaceCount(), 5);
    }

    void reportsDisplaysAndSafeKWinFallback() {
        nova::compositor::DisplayModel displays;
        QVERIFY(displays.count() >= 1);
        QVERIFY(!displays.summaryText().isEmpty());

        nova::compositor::KWinDBusClient kwin;
        QVERIFY(!kwin.backendName().isEmpty());
        if (!kwin.isKWinAvailable()) {
            QVERIFY(!kwin.setCurrentDesktop(2));
            QVERIFY(!kwin.toggleOverviewEffect());
        }
    }
};

QTEST_MAIN(KWinBridgeTest)
#include "tst_kwin_bridge.moc"
