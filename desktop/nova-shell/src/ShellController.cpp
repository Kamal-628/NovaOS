#include "ShellController.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QProcess>

namespace nova::shell {

ShellController::ShellController(QObject* parent) : QObject(parent) {
    updateMenuForApp(QStringLiteral("nova-finder"));
    refreshClock();

    connect(&m_clockTimer, &QTimer::timeout, this, &ShellController::refreshClock);
    m_clockTimer.start(15000);

    connect(&m_dockModel, &nova::dock::DockModel::itemActivated,
            this, &ShellController::activateApplication);
}

nova::dock::DockModel* ShellController::dockModel() noexcept {
    return &m_dockModel;
}

nova::launchpad::LauncherModel* ShellController::launcherModel() noexcept {
    return &m_launcherModel;
}

QString ShellController::activeAppTitle() const noexcept {
    return m_activeAppTitle;
}

QStringList ShellController::activeMenuItems() const noexcept {
    return m_activeMenuItems;
}

QString ShellController::currentTimeText() const noexcept {
    return m_currentTimeText;
}

bool ShellController::launchpadOpen() const noexcept {
    return m_launchpadOpen;
}

void ShellController::setLaunchpadOpen(bool open) {
    if (m_launchpadOpen == open) {
        return;
    }
    m_launchpadOpen = open;
    emit launchpadOpenChanged();
}

QString ShellController::statusBanner() const noexcept {
    return m_statusBanner;
}

void ShellController::toggleLaunchpad() {
    setLaunchpadOpen(!m_launchpadOpen);
}

void ShellController::activateApplication(const QString& appId) {
    if (appId == QStringLiteral("nova-launchpad")) {
        toggleLaunchpad();
        return;
    }

    setLaunchpadOpen(false);
    m_dockModel.setRunning(appId, true);
    updateMenuForApp(appId);

    if (appId == QStringLiteral("nova-settings")) {
        if (tryLaunchExternalBinary(QStringLiteral("nova-settings"))) {
            setStatusBanner(QStringLiteral("Launched native application: nova-settings"));
        } else {
            setStatusBanner(QStringLiteral("Active context: System Settings (binary not adjacent to shell)"));
        }
        return;
    }

    setStatusBanner(QStringLiteral("Active app context: %1 (Phase 4 application planned)").arg(m_activeAppTitle));
}

void ShellController::triggerMenuAction(const QString& menuItem) {
    setStatusBanner(QStringLiteral("Global Menu [%1 → %2] (DBusMenu integration planned in Phase 3)")
                        .arg(m_activeAppTitle, menuItem));
}

void ShellController::refreshClock() {
    const QString formatted = QDateTime::currentDateTime().toString(QStringLiteral("ddd MMM d  hh:mm"));
    if (m_currentTimeText != formatted) {
        m_currentTimeText = formatted;
        emit timeChanged();
    }
}

void ShellController::updateMenuForApp(const QString& appId) {
    if (appId == QStringLiteral("nova-settings")) {
        m_activeAppTitle = QStringLiteral("System Settings");
        m_activeMenuItems = {QStringLiteral("File"), QStringLiteral("Edit"), QStringLiteral("View"), QStringLiteral("Window"), QStringLiteral("Help")};
    } else if (appId == QStringLiteral("nova-browser")) {
        m_activeAppTitle = QStringLiteral("Browser");
        m_activeMenuItems = {QStringLiteral("File"), QStringLiteral("Edit"), QStringLiteral("View"), QStringLiteral("History"), QStringLiteral("Bookmarks"), QStringLiteral("Window")};
    } else if (appId == QStringLiteral("nova-terminal")) {
        m_activeAppTitle = QStringLiteral("Terminal");
        m_activeMenuItems = {QStringLiteral("Shell"), QStringLiteral("Edit"), QStringLiteral("View"), QStringLiteral("Window"), QStringLiteral("Help")};
    } else if (appId == QStringLiteral("nova-notes")) {
        m_activeAppTitle = QStringLiteral("Notes");
        m_activeMenuItems = {QStringLiteral("File"), QStringLiteral("Edit"), QStringLiteral("Format"), QStringLiteral("View"), QStringLiteral("Window")};
    } else {
        m_activeAppTitle = QStringLiteral("Files");
        m_activeMenuItems = {QStringLiteral("File"), QStringLiteral("Edit"), QStringLiteral("View"), QStringLiteral("Go"), QStringLiteral("Window"), QStringLiteral("Help")};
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

bool ShellController::tryLaunchExternalBinary(const QString& binaryName) {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).filePath(binaryName),
        QDir(appDir).filePath(QStringLiteral("../../applications/%1/%1").arg(binaryName)),
    };

    for (const QString& path : candidates) {
        const QFileInfo info(path);
        if (info.exists() && info.isExecutable()) {
            return QProcess::startDetached(info.absoluteFilePath(), {});
        }
    }
    return false;
}

}  // namespace nova::shell
