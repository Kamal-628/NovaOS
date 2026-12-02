#include <QtTest>

#include "nova/dock/DockModel.h"
#include "nova/launchpad/LauncherModel.h"

class ShellModelsTest : public QObject {
    Q_OBJECT

private slots:
    void dockActivatesAndTracksRunningState() {
        nova::dock::DockModel dock;
        QVERIFY(dock.rowCount() >= 5);
        QVERIFY(!dock.isRunning(QStringLiteral("nova-settings")));

        dock.activateItem(QStringLiteral("nova-settings"));
        QVERIFY(dock.isRunning(QStringLiteral("nova-settings")));
        QCOMPARE(dock.activeAppId(), QStringLiteral("nova-settings"));

        // Planned entries with empty execProgram (e.g. nova-browser) must not claim running/active state
        dock.activateItem(QStringLiteral("nova-browser"));
        QVERIFY(!dock.isRunning(QStringLiteral("nova-browser")));
        QCOMPARE(dock.activeAppId(), QStringLiteral("nova-settings"));
    }

    void launchpadFiltersApplications() {
        nova::launchpad::LauncherModel launcher;
        const int total = launcher.totalCount();
        QVERIFY(total >= 5);
        QCOMPARE(launcher.rowCount(), total);

        launcher.setFilterText(QStringLiteral("Settings"));
        QCOMPARE(launcher.rowCount(), 1);

        launcher.setFilterText(QString());
        QCOMPARE(launcher.rowCount(), total);
    }
};

QTEST_MAIN(ShellModelsTest)
#include "tst_shell_models.moc"
