#include "ShellController.h"

#include "nova/designsystem/NovaTheme.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QWindow>

namespace nova::shell {

ShellController::ShellController(QObject* parent) : QObject(parent) {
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
}

void ShellController::registerDBusService() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    bus.registerService(QStringLiteral("org.novaos.Shell1"));
    bus.registerObject(QStringLiteral("/Shell"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportAllInvokables);
}

bool ShellController::initializeCompositor(QWindow* hostWindow) {
    const bool ok = m_waylandServer.start(hostWindow);
    if (ok) {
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
    }
    m_appSwitcherOpen = open;
    emit appSwitcherOpenChanged();
}

QString ShellController::statusBanner() const noexcept {
    return m_statusBanner;
}

void ShellController::toggleLaunchpad() {
    setLaunchpadOpen(!m_launchpadOpen);
}

void ShellController::toggleMissionControl() {
    setMissionControlOpen(!m_missionControlOpen);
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
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).filePath(binaryName),
        QDir(appDir).filePath(QStringLiteral("../../applications/%1/%1").arg(binaryName)),
    };
    for (const QString& path : candidates) {
        const QFileInfo info(path);
        if (info.exists() && info.isExecutable()) {
            return info.absoluteFilePath();
        }
    }
    return QStandardPaths::findExecutable(binaryName);
}

void ShellController::activateApplication(const QString& appId) {
    if (appId == QStringLiteral("nova-launchpad")) {
        toggleLaunchpad();
        return;
    }

    setLaunchpadOpen(false);
    setMissionControlOpen(false);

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

    if (appId == QStringLiteral("nova-settings") || program == QLatin1String("nova-settings")) {
        program = resolveNovaBinary(QStringLiteral("nova-settings"));
    } else if (appId == QStringLiteral("nova-finder") || program == QLatin1String("nova-finder")) {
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

    updateMenuForApp(appId, displayName);
    setStatusBanner(QStringLiteral("'%1' is a Phase 4 planned application (not implemented yet)").arg(displayName));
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
    nova::designsystem::NovaTheme::instance()->setDarkMode(dark);
}

void ShellController::setGlassOpacity(qreal opacity) {
    nova::designsystem::NovaTheme::instance()->setGlassOpacity(opacity);
}

void ShellController::setAccentColor(const QString& hexColor) {
    nova::designsystem::NovaTheme::instance()->setAccentColor(QColor(hexColor));
}

void ShellController::setReducedMotion(bool reduced) {
    nova::designsystem::NovaTheme::instance()->setReducedMotion(reduced);
}

void ShellController::setDockMagnification(bool enabled) {
    nova::designsystem::NovaTheme::instance()->setDockMagnification(enabled);
}

void ShellController::setUiScale(qreal scale) {
    nova::designsystem::NovaTheme::instance()->setUiScale(scale);
}

void ShellController::refreshClock() {
    const QString formatted = QDateTime::currentDateTime().toString(QStringLiteral("ddd MMM d  hh:mm"));
    if (m_currentTimeText != formatted) {
        m_currentTimeText = formatted;
        emit timeChanged();
    }
}

void ShellController::refreshSystemIndicators() {
    QString power = QStringLiteral("AC Power");
    QString net = QStringLiteral("Network Ready");

    QDBusConnection sysBus = QDBusConnection::systemBus();
    if (sysBus.isConnected()) {
        QDBusInterface upower(QStringLiteral("org.freedesktop.UPower"),
                              QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
                              QStringLiteral("org.freedesktop.UPower.Device"),
                              sysBus);
        if (upower.isValid()) {
            const QVariant pct = upower.property("Percentage");
            const QVariant present = upower.property("IsPresent");
            if (present.toBool() && pct.isValid()) {
                power = QStringLiteral("%1%").arg(qRound(pct.toDouble()));
            }
        }

        QDBusInterface nm(QStringLiteral("org.freedesktop.NetworkManager"),
                          QStringLiteral("/org/freedesktop/NetworkManager"),
                          QStringLiteral("org.freedesktop.NetworkManager"),
                          sysBus);
        if (nm.isValid()) {
            const uint state = nm.property("State").toUInt();
            // NM_STATE_CONNECTED_GLOBAL == 70
            net = (state >= 60) ? QStringLiteral("Connected") : QStringLiteral("Offline");
        }
    }

    if (m_powerStatusText != power || m_networkStatusText != net) {
        m_powerStatusText = power;
        m_networkStatusText = net;
        emit systemIndicatorsChanged();
    }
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
