#pragma once

#include <QObject>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "nova/compositor/NovaWaylandServer.h"
#include "nova/dock/DockModel.h"
#include "nova/launchpad/LauncherModel.h"

class QWindow;

namespace nova::shell {

/**
 * @brief Coordinates the Nova Wayland compositor, global menu bar, dock,
 *        Launchpad, Mission Control, virtual workspaces, and system indicators.
 */
class ShellController : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.novaos.Shell1")

    Q_PROPERTY(nova::compositor::NovaWaylandServer* waylandServer READ waylandServer CONSTANT)
    Q_PROPERTY(nova::dock::DockModel* dockModel READ dockModel CONSTANT)
    Q_PROPERTY(nova::launchpad::LauncherModel* launcherModel READ launcherModel CONSTANT)

    Q_PROPERTY(QString activeAppTitle READ activeAppTitle NOTIFY activeAppChanged)
    Q_PROPERTY(QStringList activeMenuItems READ activeMenuItems NOTIFY activeAppChanged)
    Q_PROPERTY(QString currentTimeText READ currentTimeText NOTIFY timeChanged)
    Q_PROPERTY(QString powerStatusText READ powerStatusText NOTIFY systemIndicatorsChanged)
    Q_PROPERTY(QString networkStatusText READ networkStatusText NOTIFY systemIndicatorsChanged)
    Q_PROPERTY(bool launchpadOpen READ launchpadOpen WRITE setLaunchpadOpen NOTIFY launchpadOpenChanged)
    Q_PROPERTY(bool missionControlOpen READ missionControlOpen WRITE setMissionControlOpen NOTIFY missionControlOpenChanged)
    Q_PROPERTY(bool appSwitcherOpen READ appSwitcherOpen WRITE setAppSwitcherOpen NOTIFY appSwitcherOpenChanged)
    Q_PROPERTY(QString statusBanner READ statusBanner NOTIFY statusBannerChanged)

public:
    explicit ShellController(QObject* parent = nullptr);

    nova::compositor::NovaWaylandServer* waylandServer() noexcept;
    nova::dock::DockModel* dockModel() noexcept;
    nova::launchpad::LauncherModel* launcherModel() noexcept;

    QString activeAppTitle() const;
    QStringList activeMenuItems() const noexcept;
    QString currentTimeText() const noexcept;
    QString powerStatusText() const noexcept;
    QString networkStatusText() const noexcept;

    bool launchpadOpen() const noexcept;
    void setLaunchpadOpen(bool open);

    bool missionControlOpen() const noexcept;
    void setMissionControlOpen(bool open);

    bool appSwitcherOpen() const noexcept;
    void setAppSwitcherOpen(bool open);

    QString statusBanner() const noexcept;

    Q_INVOKABLE bool initializeCompositor(QWindow* hostWindow);
    Q_INVOKABLE void activateApplication(const QString& appId);
    Q_INVOKABLE void toggleLaunchpad();
    Q_INVOKABLE void toggleMissionControl();
    Q_INVOKABLE void toggleAppSwitcher();
    Q_INVOKABLE void triggerMenuAction(const QString& menuItem);
    Q_INVOKABLE void switchWorkspace(int workspaceIndex);
    Q_INVOKABLE void nextWorkspace();
    Q_INVOKABLE void previousWorkspace();
    Q_INVOKABLE void tileActiveWindow(int mode, const QRect& workArea);
    Q_INVOKABLE void toggleActiveFullscreen(const QRect& fullRect);
    Q_INVOKABLE void closeActiveWindow();
    Q_INVOKABLE void setDarkMode(bool dark);
    Q_INVOKABLE void setGlassOpacity(qreal opacity);
    Q_INVOKABLE void setAccentColor(const QString& hexColor);
    Q_INVOKABLE void setReducedMotion(bool reduced);
    Q_INVOKABLE void setDockMagnification(bool enabled);
    Q_INVOKABLE void setUiScale(qreal scale);

signals:
    void activeAppChanged();
    void timeChanged();
    void systemIndicatorsChanged();
    void launchpadOpenChanged();
    void missionControlOpenChanged();
    void appSwitcherOpenChanged();
    void statusBannerChanged();

private slots:
    void refreshClock();
    void refreshSystemIndicators();

private:
    void registerDBusService();
    void updateMenuForApp(const QString& appId, const QString& fallbackTitle = QString());
    void setStatusBanner(const QString& text);
    QString resolveNovaBinary(const QString& binaryName) const;

    nova::compositor::NovaWaylandServer m_waylandServer;
    nova::dock::DockModel m_dockModel;
    nova::launchpad::LauncherModel m_launcherModel;

    QString m_activeAppTitle{QStringLiteral("Nova Shell")};
    QStringList m_activeMenuItems;
    QString m_currentTimeText;
    QString m_powerStatusText{QStringLiteral("AC Power")};
    QString m_networkStatusText{QStringLiteral("Network Ready")};
    bool m_launchpadOpen = false;
    bool m_missionControlOpen = false;
    bool m_appSwitcherOpen = false;
    QString m_statusBanner{QStringLiteral("Nova Wayland compositor initializing...")};
    QTimer m_clockTimer;
    QTimer m_indicatorTimer;
};

}  // namespace nova::shell
