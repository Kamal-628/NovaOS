#include "ShellController.h"

#include "nova/appkit/NovaRuntimePaths.h"
#include "nova/designsystem/NovaTheme.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QVariantMap>
#include <QWindow>

namespace nova::shell {

namespace {

QVariantMap makeMenuEntry(const QString& label,
                          const QString& actionId,
                          const QString& shortcut = QString(),
                          bool enabled = true,
                          const QString& tooltip = QString()) {
    QVariantMap item;
    item.insert(QStringLiteral("label"), label);
    item.insert(QStringLiteral("actionId"), actionId);
    item.insert(QStringLiteral("shortcut"), shortcut);
    item.insert(QStringLiteral("enabled"), enabled);
    if (!tooltip.isEmpty()) {
        item.insert(QStringLiteral("tooltip"), tooltip);
    }
    return item;
}

QVariantMap makeMenuSeparator() {
    QVariantMap item;
    item.insert(QStringLiteral("separator"), true);
    return item;
}

}  // namespace

ShellController::ShellController(QObject* parent)
    : QObject(parent),
      m_themeController(nova::designsystem::NovaTheme::instance(), true),
      m_wallpaperController(true),
      m_shellPreferences(QStringLiteral("nova-shell")) {
    if (m_shellPreferences.contains(QStringLiteral("menubar/showDisplayBadge"))) {
        m_showMenuBarDisplayBadge =
            m_shellPreferences.value(QStringLiteral("menubar/showDisplayBadge"), true).toBool();
    }
    if (m_shellPreferences.contains(QStringLiteral("menubar/showClock"))) {
        m_showMenuBarClock =
            m_shellPreferences.value(QStringLiteral("menubar/showClock"), true).toBool();
    }

    if (QCoreApplication::instance() != nullptr) {
        connect(QCoreApplication::instance(),
                &QCoreApplication::aboutToQuit,
                &m_themeController,
                &nova::appkit::NovaThemeController::sync);
        connect(QCoreApplication::instance(),
                &QCoreApplication::aboutToQuit,
                &m_wallpaperController,
                &nova::appkit::NovaWallpaperController::sync);
        connect(QCoreApplication::instance(),
                &QCoreApplication::aboutToQuit,
                &m_shellPreferences,
                &nova::appkit::NovaPreferences::sync);
    }

    connect(&m_powerMonitor, &PowerStatusMonitor::powerChanged, this, [this]() {
        const QString nextPower = m_powerMonitor.summaryText();
        if (m_powerStatusText != nextPower) {
            m_powerStatusText = nextPower;
            emit systemIndicatorsChanged();
        } else {
            emit systemIndicatorsChanged();
        }
    });

    m_dockModel.bindWindowModel(m_waylandServer.windowModel());
    m_launcherModel.loadSystemApplications();
    updateMenuForApp(QStringLiteral("nova-shell"), QStringLiteral("Nova Shell"));
    refreshClock();
    refreshSystemIndicators();
    registerDBusService();

    connect(&m_clockTimer, &QTimer::timeout, this, &ShellController::refreshClock);
    m_clockTimer.start(15000);

    connect(&m_indicatorTimer, &QTimer::timeout, this, &ShellController::refreshSystemIndicators);
    m_indicatorTimer.start(30000);

    connect(&m_dockModel, &nova::dock::DockModel::itemActivated,
            this, &ShellController::activateApplication);

    connect(m_waylandServer.windowModel(),
            &nova::compositor::WaylandWindowModel::activeWindowChanged,
            this,
            [this]() {
                const auto* wm = m_waylandServer.windowModel();
                if (wm->activeWindowId() >= 0) {
                    updateMenuForApp(wm->activeAppId(), wm->activeAppTitle());
                } else {
                    updateMenuForApp(QStringLiteral("nova-shell"), QStringLiteral("Nova Shell"));
                }
            });

    connect(&m_waylandServer,
            &nova::compositor::NovaWaylandServer::clientCrashed,
            this,
            [this](const QString& appId, int exitCode) {
                setStatusBanner(QStringLiteral("Crash recovery: '%1' exited abnormally (code %2)")
                                    .arg(appId)
                                    .arg(exitCode));
            });

    m_wallpaperController.updateKnownMonitors(m_waylandServer.displayModel()->toVariantList());
    connect(m_waylandServer.displayModel(),
            &nova::compositor::DisplayModel::displaysChanged,
            this,
            [this]() {
                m_wallpaperController.updateKnownMonitors(m_waylandServer.displayModel()->toVariantList());
                emit displayOutputsChanged();
                QDBusConnection bus = QDBusConnection::sessionBus();
                if (bus.isConnected()) {
                    bus.send(QDBusMessage::createSignal(
                        QStringLiteral("/Shell"),
                        QStringLiteral("org.novaos.Shell1"),
                        QStringLiteral("displayOutputsChanged")));
                }
            });
}

ShellController::~ShellController() {
    if (m_spiceAgentProcess != nullptr) {
        if (m_spiceAgentProcess->state() != QProcess::NotRunning) {
            m_spiceAgentProcess->terminate();
            if (!m_spiceAgentProcess->waitForFinished(500)) {
                m_spiceAgentProcess->kill();
                m_spiceAgentProcess->waitForFinished(500);
            }
        }
        m_spiceAgentProcess = nullptr;
    }
}

void ShellController::registerDBusService() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    bus.registerService(QStringLiteral("org.novaos.Shell1"));
    bus.registerObject(QStringLiteral("/Shell"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAllInvokables);
}

bool ShellController::shouldStartSpiceAgent(const QString& displayEnv,
                                            bool virtioPortPresent,
                                            const QString& spiceAgentPath) {
    return !displayEnv.trimmed().isEmpty() &&
           virtioPortPresent &&
           !spiceAgentPath.isEmpty() &&
           QFileInfo(spiceAgentPath).isExecutable();
}

void ShellController::ensureSpiceAgentRunning() {
    if (m_spiceAgentProcess != nullptr && m_spiceAgentProcess->state() != QProcess::NotRunning) {
        return;
    }

    const QString display = qEnvironmentVariable("DISPLAY");
    const bool virtioPresent = QFileInfo::exists(QStringLiteral("/dev/virtio-ports/com.redhat.spice.0"));
    const QString agentBin = QStandardPaths::findExecutable(QStringLiteral("spice-vdagent"));
    if (!shouldStartSpiceAgent(display, virtioPresent, agentBin)) {
        return;
    }

    if (m_spiceAgentProcess == nullptr) {
        m_spiceAgentProcess = new QProcess(this);
        connect(m_spiceAgentProcess,
                &QProcess::finished,
                this,
                [this](int, QProcess::ExitStatus) {
                    // Handled gracefully if vdagent exits or another session instance already owns it.
                });
    }
    // Foreground (-x) binds spice-vdagent lifetime cleanly to the shell session.
    m_spiceAgentProcess->start(agentBin, {QStringLiteral("-x")});
}

bool ShellController::initializeCompositor(QWindow* hostWindow) {
    const bool ok = m_waylandServer.start(hostWindow);
    if (ok) {
        ensureSpiceAgentRunning();
        setStatusBanner(QStringLiteral("Wayland ready (%1) · %2")
                            .arg(m_waylandServer.socketName(), m_waylandServer.backendDescription()));
    } else {
        setStatusBanner(QStringLiteral("Wayland compositor socket unavailable on this environment"));
    }
    return ok;
}

nova::compositor::NovaWaylandServer* ShellController::waylandServer() noexcept {
    return &m_waylandServer;
}

nova::dock::DockModel* ShellController::dockModel() noexcept {
    return &m_dockModel;
}

nova::launchpad::LauncherModel* ShellController::launcherModel() noexcept {
    return &m_launcherModel;
}

PowerStatusMonitor* ShellController::powerMonitor() noexcept {
    return &m_powerMonitor;
}

nova::appkit::NovaWallpaperController* ShellController::wallpaperController() noexcept {
    return &m_wallpaperController;
}

QString ShellController::activeAppTitle() const {
    return m_activeAppTitle;
}

QStringList ShellController::activeMenuItems() const noexcept {
    return m_activeMenuItems;
}

QString ShellController::currentTimeText() const noexcept {
    return m_currentTimeText;
}

QString ShellController::powerStatusText() const noexcept {
    return m_powerStatusText;
}

QString ShellController::networkStatusText() const noexcept {
    return m_networkStatusText;
}

bool ShellController::launchpadOpen() const noexcept {
    return m_launchpadOpen;
}

void ShellController::setLaunchpadOpen(bool open) {
    if (m_launchpadOpen == open) {
        return;
    }
    if (open) {
        setMissionControlOpen(false);
        setAppSwitcherOpen(false);
        setPowerPopoverOpen(false);
        setShellPreferencesOpen(false);
        closeInfoSheet();
    }
    m_launchpadOpen = open;
    emit launchpadOpenChanged();
}

bool ShellController::missionControlOpen() const noexcept {
    return m_missionControlOpen;
}

void ShellController::setMissionControlOpen(bool open) {
    if (m_missionControlOpen == open) {
        return;
    }
    if (open) {
        setLaunchpadOpen(false);
        setAppSwitcherOpen(false);
        setPowerPopoverOpen(false);
        setShellPreferencesOpen(false);
        closeInfoSheet();
        m_waylandServer.kwinClient()->toggleOverviewEffect();
    }
    m_missionControlOpen = open;
    emit missionControlOpenChanged();
}

bool ShellController::appSwitcherOpen() const noexcept {
    return m_appSwitcherOpen;
}

void ShellController::setAppSwitcherOpen(bool open) {
    if (m_appSwitcherOpen == open) {
        return;
    }
    if (open) {
        setLaunchpadOpen(false);
        setMissionControlOpen(false);
        setPowerPopoverOpen(false);
    }
    m_appSwitcherOpen = open;
    emit appSwitcherOpenChanged();
}

QString ShellController::statusBanner() const noexcept {
    return m_statusBanner;
}

bool ShellController::powerPopoverOpen() const noexcept {
    return m_powerPopoverOpen;
}

void ShellController::setPowerPopoverOpen(bool open) {
    if (m_powerPopoverOpen == open) {
        return;
    }
    if (open) {
        setLaunchpadOpen(false);
        setMissionControlOpen(false);
        setShellPreferencesOpen(false);
        closeInfoSheet();
        m_powerMonitor.refresh();
    }
    m_powerPopoverOpen = open;
    emit overlaysChanged();
}

bool ShellController::shellPreferencesOpen() const noexcept {
    return m_shellPreferencesOpen;
}

void ShellController::setShellPreferencesOpen(bool open) {
    if (m_shellPreferencesOpen == open) {
        return;
    }
    if (open) {
        setLaunchpadOpen(false);
        setMissionControlOpen(false);
        setPowerPopoverOpen(false);
        closeInfoSheet();
    }
    m_shellPreferencesOpen = open;
    emit overlaysChanged();
}

int ShellController::shellPreferencesTab() const noexcept {
    return m_shellPreferencesTab;
}

void ShellController::setShellPreferencesTab(int tab) {
    const int clamped = qBound(0, tab, 2);
    if (m_shellPreferencesTab == clamped) {
        return;
    }
    m_shellPreferencesTab = clamped;
    emit overlaysChanged();
}

bool ShellController::lockScreenOpen() const noexcept {
    return m_lockScreenOpen;
}

void ShellController::setLockScreenOpen(bool open) {
    if (m_lockScreenOpen == open) {
        return;
    }
    if (open) {
        closeOverlays();
    }
    m_lockScreenOpen = open;
    emit overlaysChanged();
}

QString ShellController::infoSheetKind() const noexcept {
    return m_infoSheetKind;
}

QString ShellController::pendingSessionAction() const noexcept {
    return m_pendingSessionAction;
}

bool ShellController::showMenuBarDisplayBadge() const noexcept {
    return m_showMenuBarDisplayBadge;
}

void ShellController::setShowMenuBarDisplayBadge(bool show) {
    if (m_showMenuBarDisplayBadge == show) {
        return;
    }
    m_showMenuBarDisplayBadge = show;
    m_shellPreferences.setValue(QStringLiteral("menubar/showDisplayBadge"), show);
    emit shellUiPrefsChanged();
}

bool ShellController::showMenuBarClock() const noexcept {
    return m_showMenuBarClock;
}

void ShellController::setShowMenuBarClock(bool show) {
    if (m_showMenuBarClock == show) {
        return;
    }
    m_showMenuBarClock = show;
    m_shellPreferences.setValue(QStringLiteral("menubar/showClock"), show);
    emit shellUiPrefsChanged();
}

QString ShellController::lastRequestedSettingsPage() const noexcept {
    return m_lastRequestedSettingsPage;
}

void ShellController::toggleLaunchpad() {
    setLaunchpadOpen(!m_launchpadOpen);
}

void ShellController::toggleMissionControl() {
    setMissionControlOpen(!m_missionControlOpen);
}

void ShellController::togglePowerPopover() {
    setPowerPopoverOpen(!m_powerPopoverOpen);
}

void ShellController::closeOverlays() {
    setLaunchpadOpen(false);
    setMissionControlOpen(false);
    setAppSwitcherOpen(false);
    setPowerPopoverOpen(false);
    setShellPreferencesOpen(false);
    closeInfoSheet();
}

void ShellController::closeInfoSheet() {
    if (m_infoSheetKind.isEmpty() && m_pendingSessionAction.isEmpty()) {
        return;
    }
    m_infoSheetKind.clear();
    m_pendingSessionAction.clear();
    emit overlaysChanged();
}

void ShellController::openInfoSheet(const QString& kind, const QString& sessionAction) {
    setLaunchpadOpen(false);
    setMissionControlOpen(false);
    setPowerPopoverOpen(false);
    setShellPreferencesOpen(false);
    m_infoSheetKind = kind;
    m_pendingSessionAction = sessionAction;
    emit overlaysChanged();
}

void ShellController::toggleAppSwitcher() {
    if (m_waylandServer.windowModel()->rowCount() == 0) {
        setStatusBanner(QStringLiteral("No open Wayland windows to switch"));
        return;
    }
    if (!m_appSwitcherOpen) {
        setAppSwitcherOpen(true);
    }
    m_waylandServer.windowModel()->activateNextWindow();
}

QString ShellController::resolveNovaBinary(const QString& binaryName) const {
    const QString devFallback =
        QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("../../applications/%1/%1").arg(binaryName));
    return nova::appkit::resolveNovaExecutable(binaryName, QString(), devFallback);
}

void ShellController::openSettingsPage(const QString& pageKey) {
    setLaunchpadOpen(false);
    setMissionControlOpen(false);
    setPowerPopoverOpen(false);
    setShellPreferencesOpen(false);
    closeInfoSheet();

    const QString normalizedPage = pageKey.trimmed();
    m_lastRequestedSettingsPage = normalizedPage.isEmpty() ? QStringLiteral("appearance") : normalizedPage;
    emit settingsPageRequested(m_lastRequestedSettingsPage);

    auto* wm = m_waylandServer.windowModel();
    if (wm->isAppRunning(QStringLiteral("nova-settings"))) {
        wm->activateOrFocusApp(QStringLiteral("nova-settings"));
        QDBusConnection bus = QDBusConnection::sessionBus();
        if (bus.isConnected() && !normalizedPage.isEmpty()) {
            QDBusMessage msg = QDBusMessage::createMethodCall(
                QStringLiteral("org.novaos.Settings1"),
                QStringLiteral("/Settings"),
                QStringLiteral("org.novaos.Settings1"),
                QStringLiteral("openPage"));
            msg << normalizedPage;
            bus.asyncCall(msg);
        }
        setStatusBanner(QStringLiteral("Focused System Settings (%1)").arg(m_lastRequestedSettingsPage));
        return;
    }

    const QString program = resolveNovaBinary(QStringLiteral("nova-settings"));
    QStringList args;
    if (!normalizedPage.isEmpty()) {
        args << QStringLiteral("--page") << normalizedPage;
    }
    if (!program.isEmpty() && m_waylandServer.launchWaylandApplication(QStringLiteral("nova-settings"), program, args)) {
        setStatusBanner(QStringLiteral("Opened System Settings (%1)").arg(m_lastRequestedSettingsPage));
        return;
    }

    setStatusBanner(QStringLiteral("System Settings page queued: %1").arg(m_lastRequestedSettingsPage));
}

void ShellController::activateApplication(const QString& appId) {
    if (appId == QStringLiteral("nova-launchpad")) {
        toggleLaunchpad();
        return;
    }
    if (appId == QStringLiteral("nova-settings")) {
        openSettingsPage();
        return;
    }

    setLaunchpadOpen(false);
    setMissionControlOpen(false);
    setPowerPopoverOpen(false);

    auto* wm = m_waylandServer.windowModel();
    if (wm->isAppRunning(appId)) {
        wm->activateOrFocusApp(appId);
        setStatusBanner(QStringLiteral("Focused active Wayland window: %1").arg(appId));
        return;
    }

    QString program;
    QStringList args;
    QString displayName = appId;

    const QVariantMap info = m_launcherModel.appInfo(appId);
    if (!info.isEmpty()) {
        displayName = info.value(QStringLiteral("name")).toString();
        program = info.value(QStringLiteral("execProgram")).toString();
        args = info.value(QStringLiteral("execArgs")).toStringList();
    }

    if (appId == QStringLiteral("nova-finder") || program == QLatin1String("nova-finder")) {
        program = resolveNovaBinary(QStringLiteral("nova-finder"));
    } else if (appId == QStringLiteral("nova-terminal") || program == QLatin1String("nova-terminal")) {
        program = resolveNovaBinary(QStringLiteral("nova-terminal"));
    } else if (appId == QStringLiteral("nova-preview") || program == QLatin1String("nova-preview")) {
        program = resolveNovaBinary(QStringLiteral("nova-preview"));
    } else if (appId == QStringLiteral("nova-performance") || program == QLatin1String("nova-performance")) {
        program = resolveNovaBinary(QStringLiteral("nova-performance"));
    } else if (appId == QStringLiteral("nova-security") || program == QLatin1String("nova-security")) {
        program = resolveNovaBinary(QStringLiteral("nova-security"));
    } else if (appId == QStringLiteral("nova-updater") || program == QLatin1String("nova-updater")) {
        program = resolveNovaBinary(QStringLiteral("nova-updater"));
    } else if (appId == QStringLiteral("nova-backup") || program == QLatin1String("nova-backup")) {
        program = resolveNovaBinary(QStringLiteral("nova-backup"));
    } else if (!program.isEmpty() && !QFileInfo(program).isAbsolute()) {
        const QString resolved = resolveNovaBinary(program);
        if (!resolved.isEmpty()) {
            program = resolved;
        }
    }

    if (!program.isEmpty()) {
        if (m_waylandServer.launchWaylandApplication(appId, program, args)) {
            setStatusBanner(QStringLiteral("Launched '%1' on Wayland socket %2")
                                .arg(displayName, m_waylandServer.socketName()));
            return;
        }
        setStatusBanner(QStringLiteral("Failed to start '%1' (%2)").arg(displayName, program));
        return;
    }

    setStatusBanner(QStringLiteral("'%1' is a Phase 4 planned application (not implemented yet)").arg(displayName));
}

QVariantList ShellController::displayOutputs() {
    return m_waylandServer.displayModel()->toVariantList();
}

QVariantList ShellController::menuItemsForTopMenu(const QString& menuName) {
    QVariantList items;
    const auto* wm = m_waylandServer.windowModel();
    const int activeId = wm->activeWindowId();
    const bool hasWindow = activeId >= 0;

    if (menuName == QLatin1String("Nova")) {
        items << makeMenuEntry(QStringLiteral("About Nova OS"),
                               QStringLiteral("about-nova"),
                               QString(),
                               true,
                               QStringLiteral("View Nova OS system and session details"))
              << makeMenuEntry(QStringLiteral("System Settings..."),
                               QStringLiteral("open-settings"),
                               QString(),
                               true,
                               QStringLiteral("Configure appearance, network, power, and hardware"))
              << makeMenuSeparator()
              << makeMenuEntry(QStringLiteral("Lock Screen"),
                               QStringLiteral("lock-screen"),
                               QString(),
                               true,
                               QStringLiteral("Lock the Nova Shell session overlay"))
              << makeMenuSeparator()
              << makeMenuEntry(QStringLiteral("Log Out..."), QStringLiteral("logout-prompt"))
              << makeMenuEntry(QStringLiteral("Restart..."), QStringLiteral("restart-prompt"))
              << makeMenuEntry(QStringLiteral("Shut Down..."), QStringLiteral("shutdown-prompt"));
        return items;
    }

    if (menuName == QLatin1String("Nova Shell")) {
        items << makeMenuEntry(QStringLiteral("Shell Preferences..."),
                               QStringLiteral("shell-prefs"),
                               QStringLiteral("⌘,"),
                               true,
                               QStringLiteral("Configure Nova Shell, Dock, Menu Bar, and Desktop behavior"))
              << makeMenuSeparator()
              << makeMenuEntry(QStringLiteral("Appearance..."),
                               QStringLiteral("shell-appearance"),
                               QString(),
                               true,
                               QStringLiteral("Open Appearance & Accent Color settings"))
              << makeMenuEntry(QStringLiteral("Dock Settings..."), QStringLiteral("shell-dock-settings"))
              << makeMenuEntry(QStringLiteral("Menu Bar Settings..."), QStringLiteral("shell-menubar-settings"))
              << makeMenuEntry(QStringLiteral("Desktop Settings..."), QStringLiteral("shell-desktop-settings"))
              << makeMenuSeparator()
              << makeMenuEntry(QStringLiteral("Reload Shell State"),
                               QStringLiteral("shell-reload"),
                               QString(),
                               true,
                               QStringLiteral("Safely reload theme and hardware indicators without stopping running Wayland clients"));
        return items;
    }

    if (menuName == QLatin1String("Spaces")) {
        items << makeMenuEntry(QStringLiteral("Mission Control"),
                               QStringLiteral("toggle-mission-control"),
                               QStringLiteral("F3"),
                               true,
                               QStringLiteral("Overview all open Wayland windows and virtual Spaces"))
              << makeMenuSeparator();
        const int wsCount = wm->workspaceCount();
        const int curWs = wm->currentWorkspace();
        for (int i = 0; i < wsCount; ++i) {
            const int wins = wm->windowCountInWorkspace(i);
            const QString countStr = (wins == 1)
                                         ? QStringLiteral("1 window")
                                         : QStringLiteral("%1 windows").arg(wins);
            const QString label = (i == curWs)
                                      ? QStringLiteral("● Space %1 (%2)").arg(i + 1).arg(countStr)
                                      : QStringLiteral("Space %1 (%2)").arg(i + 1).arg(countStr);
            items << makeMenuEntry(label, QStringLiteral("switch-space:%1").arg(i));
        }
        items << makeMenuSeparator()
              << makeMenuEntry(QStringLiteral("Add Space"), QStringLiteral("add-workspace"))
              << makeMenuEntry(QStringLiteral("Manage Spaces..."), QStringLiteral("manage-spaces"));
        return items;
    }

    if (menuName == QLatin1String("Displays")) {
        items << makeMenuEntry(QStringLiteral("Open Display Settings..."),
                               QStringLiteral("open-display-settings"),
                               QString(),
                               true,
                               QStringLiteral("Configure interface scale and monitor layout"))
              << makeMenuSeparator();
        const auto* dm = m_waylandServer.displayModel();
        const int n = dm->rowCount();
        if (n <= 0) {
            items << makeMenuEntry(QStringLiteral("No outputs reported"), QString(), QString(), false);
        } else {
            for (int r = 0; r < n; ++r) {
                const QModelIndex idx = dm->index(r, 0);
                const QString name = dm->data(idx, nova::compositor::DisplayModel::NameRole).toString();
                const QString modelName = dm->data(idx, nova::compositor::DisplayModel::ModelNameRole).toString();
                const QString res = dm->data(idx, nova::compositor::DisplayModel::ResolutionTextRole).toString();
                const bool primary = dm->data(idx, nova::compositor::DisplayModel::PrimaryRole).toBool();
                const bool enabled = dm->data(idx, nova::compositor::DisplayModel::EnabledRole).toBool();
                const QString title = modelName.isEmpty() ? name : QStringLiteral("%1 (%2)").arg(name, modelName);
                const QString status = !enabled
                                           ? QStringLiteral("Connected, Disabled")
                                           : (primary ? QStringLiteral("%1 · Primary").arg(res) : res);
                const QString label = QStringLiteral("%1 — %2").arg(title, status);
                items << makeMenuEntry(label, QStringLiteral("open-display-settings"));
            }
        }
        return items;
    }

    if (menuName == QLatin1String("Window")) {
        items << makeMenuEntry(QStringLiteral("Minimize"), QStringLiteral("window-minimize"), QString(), hasWindow)
              << makeMenuEntry(QStringLiteral("Maximize / Restore"), QStringLiteral("window-maximize"), QStringLiteral("Ctrl+Alt+⏎"), hasWindow)
              << makeMenuEntry(QStringLiteral("Full Screen"), QStringLiteral("window-fullscreen"), QStringLiteral("F11"), hasWindow)
              << makeMenuSeparator()
              << makeMenuEntry(QStringLiteral("Tile Left"), QStringLiteral("tile-left"), QStringLiteral("Ctrl+Alt+←"), hasWindow)
              << makeMenuEntry(QStringLiteral("Tile Right"), QStringLiteral("tile-right"), QStringLiteral("Ctrl+Alt+→"), hasWindow)
              << makeMenuSeparator()
              << makeMenuEntry(QStringLiteral("Close"), QStringLiteral("close-active"), QStringLiteral("Ctrl+Q"), hasWindow);
        return items;
    }

    if (menuName == QLatin1String("Help")) {
        items << makeMenuEntry(QStringLiteral("Nova OS Help"), QStringLiteral("nova-help"))
              << makeMenuEntry(QStringLiteral("Keyboard Shortcuts"), QStringLiteral("keyboard-shortcuts"))
              << makeMenuSeparator()
              << makeMenuEntry(QStringLiteral("About This Desktop"), QStringLiteral("about-desktop"));
        return items;
    }

    return items;
}

void ShellController::triggerShellAction(const QString& actionId,
                                         const QRect& workArea,
                                         const QRect& fullRect) {
    if (actionId.isEmpty()) {
        return;
    }
    if (actionId == QLatin1String("open-settings")) {
        openSettingsPage();
    } else if (actionId == QLatin1String("open-display-settings")) {
        openSettingsPage(QStringLiteral("displays"));
    } else if (actionId == QLatin1String("open-wallpaper-settings")) {
        openSettingsPage(QStringLiteral("wallpaper"));
    } else if (actionId == QLatin1String("open-power-settings")) {
        openSettingsPage(QStringLiteral("power"));
    } else if (actionId == QLatin1String("open-network-settings")) {
        openSettingsPage(QStringLiteral("network"));
    } else if (actionId == QLatin1String("open-performance")) {
        activateApplication(QStringLiteral("nova-performance"));
    } else if (actionId == QLatin1String("shell-appearance")) {
        openSettingsPage(QStringLiteral("appearance"));
    } else if (actionId == QLatin1String("shell-prefs") || actionId == QLatin1String("shell-desktop-settings")) {
        setShellPreferencesTab(0);
        setShellPreferencesOpen(true);
    } else if (actionId == QLatin1String("shell-dock-settings")) {
        setShellPreferencesTab(1);
        setShellPreferencesOpen(true);
    } else if (actionId == QLatin1String("shell-menubar-settings")) {
        setShellPreferencesTab(2);
        setShellPreferencesOpen(true);
    } else if (actionId == QLatin1String("shell-reload")) {
        m_themeController.reloadFromDisk();
        refreshSystemIndicators();
        setStatusBanner(QStringLiteral("Nova Shell state reloaded safely"));
    } else if (actionId == QLatin1String("open-launchpad")) {
        toggleLaunchpad();
    } else if (actionId == QLatin1String("toggle-mission-control") || actionId == QLatin1String("manage-spaces")) {
        toggleMissionControl();
    } else if (actionId.startsWith(QLatin1String("switch-space:"))) {
        bool ok = false;
        const int idx = actionId.mid(13).toInt(&ok);
        if (ok) {
            switchWorkspace(idx);
        }
    } else if (actionId == QLatin1String("add-workspace")) {
        const int ws = m_waylandServer.windowModel()->addWorkspace();
        switchWorkspace(ws);
    } else if (actionId == QLatin1String("toggle-theme")) {
        nova::designsystem::NovaTheme::instance()->toggleTheme();
    } else if (actionId == QLatin1String("tile-left")) {
        tileActiveWindow(nova::compositor::WaylandWindowModel::TileLeftHalf, workArea);
    } else if (actionId == QLatin1String("tile-right")) {
        tileActiveWindow(nova::compositor::WaylandWindowModel::TileRightHalf, workArea);
    } else if (actionId == QLatin1String("window-minimize")) {
        auto* wm = m_waylandServer.windowModel();
        if (wm->activeWindowId() >= 0) {
            wm->toggleMinimize(wm->activeWindowId());
        }
    } else if (actionId == QLatin1String("window-maximize")) {
        auto* wm = m_waylandServer.windowModel();
        if (wm->activeWindowId() >= 0) {
            wm->toggleMaximize(wm->activeWindowId(), workArea);
        }
    } else if (actionId == QLatin1String("window-fullscreen") || actionId == QLatin1String("toggle-fullscreen")) {
        toggleActiveFullscreen(fullRect);
    } else if (actionId == QLatin1String("close-active")) {
        closeActiveWindow();
    } else if (actionId == QLatin1String("lock-screen")) {
        setLockScreenOpen(true);
    } else if (actionId == QLatin1String("about-nova")) {
        openInfoSheet(QStringLiteral("about-nova"));
    } else if (actionId == QLatin1String("about-desktop")) {
        openInfoSheet(QStringLiteral("about-desktop"));
    } else if (actionId == QLatin1String("keyboard-shortcuts")) {
        openInfoSheet(QStringLiteral("shortcuts"));
    } else if (actionId == QLatin1String("nova-help")) {
        openInfoSheet(QStringLiteral("help"));
    } else if (actionId == QLatin1String("logout-prompt")) {
        openInfoSheet(QStringLiteral("session-confirm"), QStringLiteral("logout"));
    } else if (actionId == QLatin1String("restart-prompt")) {
        openInfoSheet(QStringLiteral("session-confirm"), QStringLiteral("restart"));
    } else if (actionId == QLatin1String("shutdown-prompt")) {
        openInfoSheet(QStringLiteral("session-confirm"), QStringLiteral("shutdown"));
    } else if (actionId.startsWith(QLatin1String("dock-open:"))) {
        activateApplication(actionId.mid(10));
    }
}

void ShellController::triggerMenuAction(const QString& menuItem) {
    auto* wm = m_waylandServer.windowModel();
    const int winId = wm->activeWindowId();
    const QRect defaultArea(0, 34, 1280, 680);

    if (winId >= 0) {
        if (menuItem == QLatin1String("Tile Left")) {
            wm->tileWindow(winId, nova::compositor::WaylandWindowModel::TileLeftHalf, defaultArea);
            return;
        }
        if (menuItem == QLatin1String("Tile Right")) {
            wm->tileWindow(winId, nova::compositor::WaylandWindowModel::TileRightHalf, defaultArea);
            return;
        }
        if (menuItem == QLatin1String("Maximize")) {
            wm->toggleMaximize(winId, defaultArea);
            return;
        }
        if (menuItem == QLatin1String("Minimize")) {
            wm->toggleMinimize(winId);
            return;
        }
        if (menuItem == QLatin1String("Close")) {
            wm->closeWindow(winId);
            return;
        }
    }
    setStatusBanner(QStringLiteral("Menu [%1 → %2]").arg(m_activeAppTitle, menuItem));
}

void ShellController::switchWorkspace(int workspaceIndex) {
    m_waylandServer.windowModel()->switchWorkspace(workspaceIndex);
    if (m_waylandServer.kwinClient()->isKWinAvailable()) {
        m_waylandServer.kwinClient()->setCurrentDesktop(workspaceIndex + 1);
    }
    setStatusBanner(QStringLiteral("Switched to Space %1 of %2")
                        .arg(m_waylandServer.windowModel()->currentWorkspace() + 1)
                        .arg(m_waylandServer.windowModel()->workspaceCount()));
}

void ShellController::nextWorkspace() {
    const auto* wm = m_waylandServer.windowModel();
    switchWorkspace((wm->currentWorkspace() + 1) % wm->workspaceCount());
}

void ShellController::previousWorkspace() {
    const auto* wm = m_waylandServer.windowModel();
    switchWorkspace((wm->currentWorkspace() - 1 + wm->workspaceCount()) % wm->workspaceCount());
}

void ShellController::tileActiveWindow(int mode, const QRect& workArea) {
    auto* wm = m_waylandServer.windowModel();
    if (wm->activeWindowId() >= 0) {
        wm->tileWindow(wm->activeWindowId(), mode, workArea);
    }
}

void ShellController::toggleActiveFullscreen(const QRect& fullRect) {
    auto* wm = m_waylandServer.windowModel();
    if (wm->activeWindowId() >= 0) {
        wm->toggleFullscreen(wm->activeWindowId(), fullRect);
    }
}

void ShellController::closeActiveWindow() {
    auto* wm = m_waylandServer.windowModel();
    if (wm->activeWindowId() >= 0) {
        wm->closeWindow(wm->activeWindowId());
    }
}

void ShellController::setDarkMode(bool dark) {
    m_themeController.setDarkMode(dark);
}

void ShellController::setGlassOpacity(qreal opacity) {
    m_themeController.setGlassOpacity(opacity);
}

void ShellController::setAccentColor(const QString& hexColor) {
    m_themeController.setAccentColor(hexColor);
}

void ShellController::setReducedMotion(bool reduced) {
    m_themeController.setReducedMotion(reduced);
}

void ShellController::setDockMagnification(bool enabled) {
    m_themeController.setDockMagnification(enabled);
}

void ShellController::setUiScale(qreal scale) {
    m_themeController.setUiScale(scale);
}

void ShellController::refreshClock() {
    const QString formatted = QDateTime::currentDateTime().toString(QStringLiteral("ddd MMM d  hh:mm"));
    if (m_currentTimeText != formatted) {
        m_currentTimeText = formatted;
        emit timeChanged();
    }
}

void ShellController::refreshSystemIndicators() {
    m_powerMonitor.refresh();

    QDBusConnection sysBus = QDBusConnection::systemBus();
    if (!sysBus.isConnected()) {
        if (m_networkStatusText != QLatin1String("Network Ready")) {
            m_networkStatusText = QStringLiteral("Network Ready");
            emit systemIndicatorsChanged();
        }
        return;
    }

    QDBusMessage hasOwnerCall = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("NameHasOwner"));
    hasOwnerCall << QStringLiteral("org.freedesktop.NetworkManager");
    auto* watcher = new QDBusPendingCallWatcher(sysBus.asyncCall(hasOwnerCall), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        QDBusPendingReply<bool> reply = *w;
        w->deleteLater();
        if (reply.isError() || !reply.value()) {
            return;
        }
        QDBusMessage stateCall = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.NetworkManager"),
            QStringLiteral("/org/freedesktop/NetworkManager"),
            QStringLiteral("org.freedesktop.DBus.Properties"),
            QStringLiteral("Get"));
        stateCall << QStringLiteral("org.freedesktop.NetworkManager") << QStringLiteral("State");
        auto* sw = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(stateCall), this);
        connect(sw, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* pw) {
            QDBusPendingReply<QVariant> sr = *pw;
            pw->deleteLater();
            if (sr.isError()) {
                return;
            }
            const uint state = sr.value().toUInt();
            const QString net = (state >= 60) ? QStringLiteral("Connected") : QStringLiteral("Offline");
            if (m_networkStatusText != net) {
                m_networkStatusText = net;
                emit systemIndicatorsChanged();
            }
        });
    });
}

void ShellController::updateMenuForApp(const QString& appId, const QString& fallbackTitle) {
    m_activeAppTitle = fallbackTitle.isEmpty() ? appId : fallbackTitle;
    if (appId == QStringLiteral("nova-shell")) {
        m_activeMenuItems = {QStringLiteral("Spaces"), QStringLiteral("Displays"), QStringLiteral("Window"), QStringLiteral("Help")};
    } else {
        m_activeMenuItems = {QStringLiteral("File"), QStringLiteral("Edit"), QStringLiteral("Tile Left"), QStringLiteral("Tile Right"), QStringLiteral("Maximize"), QStringLiteral("Minimize"), QStringLiteral("Close")};
    }
    emit activeAppChanged();
}

void ShellController::setStatusBanner(const QString& text) {
    if (m_statusBanner == text) {
        return;
    }
    m_statusBanner = text;
    emit statusBannerChanged();
}

}  // namespace nova::shell
