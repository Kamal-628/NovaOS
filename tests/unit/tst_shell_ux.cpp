#include <QtTest/QtTest>

#include "PowerStatusMonitor.h"
#include "SettingsNavigator.h"
#include "ShellController.h"
#include "nova/designsystem/NovaTheme.h"

#include <QDBusConnection>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>

using nova::settings::SettingsNavigator;
using nova::shell::PowerStatusMonitor;
using nova::shell::ShellController;

namespace {

QStringList labelsFromMenu(const QVariantList& entries) {
    QStringList out;
    for (const QVariant& v : entries) {
        const QVariantMap m = v.toMap();
        if (!m.value(QStringLiteral("separator")).toBool()) {
            out << m.value(QStringLiteral("label")).toString();
        }
    }
    return out;
}

QVariantMap findMenuEntryByAction(const QVariantList& entries, const QString& actionId) {
    for (const QVariant& v : entries) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("actionId")).toString() == actionId) {
            return m;
        }
    }
    return {};
}

}  // namespace

class TestShellUx : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_xdgDir;

private slots:
    void initTestCase() {
        QVERIFY(m_xdgDir.isValid());
        const QString cfg = m_xdgDir.filePath(QStringLiteral("config"));
        const QString data = m_xdgDir.filePath(QStringLiteral("data"));
        QVERIFY(QDir().mkpath(cfg));
        QVERIFY(QDir().mkpath(data));
        qputenv("XDG_CONFIG_HOME", cfg.toUtf8());
        qputenv("XDG_DATA_HOME", data.toUtf8());
    }

    void test1_missingUpowerGraceful() {
        PowerStatusMonitor monitor(QDBusConnection(QStringLiteral("nova_missing_dbus_test")));
        monitor.refresh();
        QCOMPARE(monitor.available(), false);
        QCOMPARE(monitor.batteryPresent(), false);
        QCOMPARE(monitor.batteryPercentage(), -1);
        QCOMPARE(monitor.summaryText(), QStringLiteral("Power Unavailable"));

        const auto snap = PowerStatusMonitor::evaluatePowerSnapshot(
            false, false, false, 0.0, PowerStatusMonitor::UPowerUnknown, false, false, {});
        QCOMPARE(snap.summaryText, QStringLiteral("Power Unavailable"));
        QCOMPARE(snap.batteryPresent, false);
        QCOMPARE(snap.batteryPercentage, -1);
    }

    void test2_desktopWithoutBatteryNoFakeBatteryInfo() {
        PowerStatusMonitor monitor(QDBusConnection(QStringLiteral("nova_desktop_test")));
        monitor.applyEvaluatedState(true,
                                    false,
                                    false,
                                    0.0,
                                    PowerStatusMonitor::UPowerUnknown,
                                    true,
                                    true,
                                    QStringLiteral("balanced"));
        QCOMPARE(monitor.available(), true);
        QCOMPARE(monitor.acConnected(), true);
        QCOMPARE(monitor.batteryPresent(), false);
        QCOMPARE(monitor.batteryPercentage(), -1);
        QCOMPARE(monitor.summaryText(), QStringLiteral("AC Power"));
        QCOMPARE(monitor.powerProfilesAvailable(), true);
        QCOMPARE(monitor.powerProfile(), QStringLiteral("Balanced"));
    }

    void test3_batteryChargingDischargingFullAndAcEvents() {
        PowerStatusMonitor monitor(QDBusConnection(QStringLiteral("nova_laptop_test")));
        QSignalSpy spy(&monitor, &PowerStatusMonitor::powerChanged);

        // AC connected + Charging at 64%
        monitor.applyEvaluatedState(true,
                                    false,
                                    true,
                                    64.4,
                                    PowerStatusMonitor::UPowerCharging,
                                    true,
                                    true,
                                    QStringLiteral("performance"));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(monitor.acConnected(), true);
        QCOMPARE(monitor.batteryPresent(), true);
        QCOMPARE(monitor.batteryPercentage(), 64);
        QCOMPARE(monitor.summaryText(), QStringLiteral("Charging · 64%"));
        QCOMPARE(monitor.powerProfile(), QStringLiteral("Performance"));

        // Fully Charged at 100%
        monitor.applyEvaluatedState(true,
                                    false,
                                    true,
                                    100.0,
                                    PowerStatusMonitor::UPowerFullyCharged,
                                    true,
                                    true,
                                    QStringLiteral("balanced"));
        QCOMPARE(spy.count(), 2);
        QCOMPARE(monitor.summaryText(), QStringLiteral("Fully Charged"));
        QCOMPARE(monitor.batteryPercentage(), 100);

        // AC disconnected -> Discharging battery at 58%
        monitor.applyEvaluatedState(true,
                                    true,
                                    true,
                                    58.0,
                                    PowerStatusMonitor::UPowerDischarging,
                                    false,
                                    true,
                                    QStringLiteral("power-saver"));
        QCOMPARE(spy.count(), 3);
        QCOMPARE(monitor.acConnected(), false);
        QCOMPARE(monitor.summaryText(), QStringLiteral("Battery 58%"));
        QCOMPARE(monitor.powerProfile(), QStringLiteral("Power Saver"));
    }

    void test4_menusHaveClearPurposeAndActionRouting() {
        ShellController shell;

        const QVariantList novaMenu = shell.menuItemsForTopMenu(QStringLiteral("Nova"));
        const QStringList novaLabels = labelsFromMenu(novaMenu);
        QVERIFY(novaLabels.contains(QStringLiteral("About Nova OS")));
        QVERIFY(novaLabels.contains(QStringLiteral("System Settings...")));
        QVERIFY(novaLabels.contains(QStringLiteral("Lock Screen")));
        QVERIFY(novaLabels.contains(QStringLiteral("Log Out...")));
        QVERIFY(novaLabels.contains(QStringLiteral("Restart...")));
        QVERIFY(novaLabels.contains(QStringLiteral("Shut Down...")));

        const QVariantList shellMenu = shell.menuItemsForTopMenu(QStringLiteral("Nova Shell"));
        QVERIFY(!findMenuEntryByAction(shellMenu, QStringLiteral("shell-prefs")).isEmpty());
        QVERIFY(!findMenuEntryByAction(shellMenu, QStringLiteral("shell-appearance")).isEmpty());
        QVERIFY(!findMenuEntryByAction(shellMenu, QStringLiteral("shell-dock-settings")).isEmpty());
        QVERIFY(!findMenuEntryByAction(shellMenu, QStringLiteral("shell-menubar-settings")).isEmpty());
        QVERIFY(!findMenuEntryByAction(shellMenu, QStringLiteral("shell-desktop-settings")).isEmpty());
        QVERIFY(findMenuEntryByAction(shellMenu, QStringLiteral("toggle-mission-control")).isEmpty());

        const QVariantList winMenu = shell.menuItemsForTopMenu(QStringLiteral("Window"));
        QVERIFY(!findMenuEntryByAction(winMenu, QStringLiteral("tile-left")).isEmpty());
        QCOMPARE(findMenuEntryByAction(winMenu, QStringLiteral("tile-left")).value(QStringLiteral("enabled")).toBool(), false);
        QVERIFY(!findMenuEntryByAction(winMenu, QStringLiteral("window-minimize")).isEmpty());
        QVERIFY(!findMenuEntryByAction(winMenu, QStringLiteral("window-maximize")).isEmpty());
        QVERIFY(!findMenuEntryByAction(winMenu, QStringLiteral("window-fullscreen")).isEmpty());
        QVERIFY(!findMenuEntryByAction(winMenu, QStringLiteral("close-active")).isEmpty());

        const QVariantList dispMenu = shell.menuItemsForTopMenu(QStringLiteral("Displays"));
        QVERIFY(!findMenuEntryByAction(dispMenu, QStringLiteral("open-display-settings")).isEmpty());

        const QVariantList helpMenu = shell.menuItemsForTopMenu(QStringLiteral("Help"));
        QVERIFY(!findMenuEntryByAction(helpMenu, QStringLiteral("nova-help")).isEmpty());
        QVERIFY(!findMenuEntryByAction(helpMenu, QStringLiteral("keyboard-shortcuts")).isEmpty());
        QVERIFY(!findMenuEntryByAction(helpMenu, QStringLiteral("about-desktop")).isEmpty());
    }

    void test5_novaShellOpensPreferencesAndNotEmptySpaces() {
        ShellController shell;
        QCOMPARE(shell.activeAppTitle(), QStringLiteral("Nova Shell"));
        QVERIFY(!shell.missionControlOpen());
        QVERIFY(!shell.shellPreferencesOpen());

        // Trigger Shell Preferences action from the Nova Shell menu
        shell.triggerShellAction(QStringLiteral("shell-prefs"));
        QVERIFY(shell.shellPreferencesOpen());
        QCOMPARE(shell.shellPreferencesTab(), 0);
        QVERIFY(!shell.missionControlOpen());

        // Dock & Menu Bar sub-settings open cleanly on their respective tabs
        shell.triggerShellAction(QStringLiteral("shell-dock-settings"));
        QVERIFY(shell.shellPreferencesOpen());
        QCOMPARE(shell.shellPreferencesTab(), 1);
        QVERIFY(!shell.missionControlOpen());

        shell.triggerShellAction(QStringLiteral("shell-menubar-settings"));
        QVERIFY(shell.shellPreferencesOpen());
        QCOMPARE(shell.shellPreferencesTab(), 2);
        QVERIFY(!shell.missionControlOpen());

        // Appearance routes cleanly to Settings appearance page without opening Mission Control
        shell.triggerShellAction(QStringLiteral("shell-appearance"));
        QCOMPARE(shell.lastRequestedSettingsPage(), QStringLiteral("appearance"));
        QVERIFY(!shell.missionControlOpen());
    }

    void test6_missionControlAndRealSpacesRemainIntact() {
        ShellController shell;
        auto* wm = shell.waylandServer()->windowModel();
        const int initialSpaces = wm->workspaceCount();
        QCOMPARE(wm->currentWorkspace(), 0);

        const QVariantList spacesMenu = shell.menuItemsForTopMenu(QStringLiteral("Spaces"));
        QVERIFY(!findMenuEntryByAction(spacesMenu, QStringLiteral("toggle-mission-control")).isEmpty());
        QVERIFY(!findMenuEntryByAction(spacesMenu, QStringLiteral("add-workspace")).isEmpty());
        QVERIFY(!findMenuEntryByAction(spacesMenu, QStringLiteral("manage-spaces")).isEmpty());
        // Check real window count is accurately shown (0 windows, never fabricated)
        QVERIFY(findMenuEntryByAction(spacesMenu, QStringLiteral("switch-space:0"))
                    .value(QStringLiteral("label"))
                    .toString()
                    .contains(QStringLiteral("0 windows")));

        // Mission Control toggles via its own action cleanly
        shell.triggerShellAction(QStringLiteral("toggle-mission-control"));
        QVERIFY(shell.missionControlOpen());

        // Adding and switching Space preserves workspace mechanics
        shell.triggerShellAction(QStringLiteral("add-workspace"));
        QCOMPARE(wm->workspaceCount(), initialSpaces + 1);
        QCOMPARE(wm->currentWorkspace(), initialSpaces);

        shell.triggerShellAction(QStringLiteral("switch-space:1"));
        QCOMPARE(wm->currentWorkspace(), 1);
    }

    void test7_powerPopoverAndSafeSessionLockAndSettingsNavigator() {
        ShellController shell;

        shell.togglePowerPopover();
        QVERIFY(shell.powerPopoverOpen());

        shell.triggerShellAction(QStringLiteral("lock-screen"));
        QVERIFY(shell.lockScreenOpen());
        QVERIFY(!shell.powerPopoverOpen());
        shell.setLockScreenOpen(false);
        QVERIFY(!shell.lockScreenOpen());

        // Session actions open safe confirmation without touching host power
        shell.triggerShellAction(QStringLiteral("shutdown-prompt"));
        QCOMPARE(shell.infoSheetKind(), QStringLiteral("session-confirm"));
        QCOMPARE(shell.pendingSessionAction(), QStringLiteral("shutdown"));
        shell.closeInfoSheet();
        QVERIFY(shell.infoSheetKind().isEmpty());

        QCOMPARE(SettingsNavigator::tabIndexForKey(QStringLiteral("appearance")), 0);
        QCOMPARE(SettingsNavigator::tabIndexForKey(QStringLiteral("displays")), 1);
        QCOMPARE(SettingsNavigator::tabIndexForKey(QStringLiteral("network")), 2);
        QCOMPARE(SettingsNavigator::tabIndexForKey(QStringLiteral("power")), 8);
        QCOMPARE(SettingsNavigator::tabIndexForKey(QStringLiteral("about")), 13);
        QCOMPARE(SettingsNavigator::tabIndexForKey(QStringLiteral("unknown-page")), 0);
    }

    void test8_plannedBrowserDoesNotHijackShellState() {
        ShellController shell;
        QCOMPARE(shell.activeAppTitle(), QStringLiteral("Nova Shell"));

        const QVariantMap browserInfo = shell.launcherModel()->appInfo(QStringLiteral("nova-browser"));
        QVERIFY(!browserInfo.isEmpty());
        QCOMPARE(browserInfo.value(QStringLiteral("implemented")).toBool(), false);
        QVERIFY(browserInfo.value(QStringLiteral("execProgram")).toString().isEmpty());

        shell.activateApplication(QStringLiteral("nova-browser"));
        QCOMPARE(shell.activeAppTitle(), QStringLiteral("Nova Shell"));
        QVERIFY(shell.statusBanner().contains(QStringLiteral("planned application")));
        QVERIFY(!shell.dockModel()->isRunning(QStringLiteral("nova-browser")));

        // Verify PowerStatusMonitor does not latch AC online when OnBattery=true and linePowerOnline=false
        const auto onBatSnap = PowerStatusMonitor::evaluatePowerSnapshot(
            true, true, true, 55.0, PowerStatusMonitor::UPowerDischarging, false, false, {});
        QCOMPARE(onBatSnap.acConnected, false);
        QCOMPARE(onBatSnap.summaryText, QStringLiteral("Battery 55%"));
    }

    void test9_spiceVdagentActivationGating() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString fakeAgent = tempDir.filePath(QStringLiteral("spice-vdagent"));
        {
            QFile f(fakeAgent);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
            f.write("#!/bin/sh\nexit 0\n");
            QVERIFY(f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));
        }

        QVERIFY(!ShellController::shouldStartSpiceAgent(QString(), true, fakeAgent));
        QVERIFY(!ShellController::shouldStartSpiceAgent(QStringLiteral(":0"), false, fakeAgent));
        QVERIFY(!ShellController::shouldStartSpiceAgent(QStringLiteral(":0"), true, QString()));
        QVERIFY(!ShellController::shouldStartSpiceAgent(
            QStringLiteral(":0"), true, tempDir.filePath(QStringLiteral("missing-agent"))));
        QVERIFY(ShellController::shouldStartSpiceAgent(QStringLiteral(":0"), true, fakeAgent));
    }
};

QTEST_MAIN(TestShellUx)
#include "tst_shell_ux.moc"
