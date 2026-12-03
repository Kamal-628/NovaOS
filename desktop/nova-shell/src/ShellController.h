#pragma once

#include <QObject>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include "PowerStatusMonitor.h"
#include "nova/appkit/NovaPreferences.h"
#include "nova/appkit/NovaThemeController.h"
#include "nova/appkit/NovaWallpaperController.h"
#include "nova/compositor/NovaWaylandServer.h"
#include "nova/dock/DockModel.h"
#include "nova/launchpad/LauncherModel.h"

class QProcess;
class QWindow;

namespace nova::shell {

/**
 * @brief Coordinates the Nova Wayland compositor, global menu bar, dock,
 *        Launchpad, Mission Control, virtual workspaces, power monitor, and system indicators.
 */
class ShellController : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.novaos.Shell1")

    Q_PROPERTY(nova::compositor::NovaWaylandServer* waylandServer READ waylandServer CONSTANT)
    Q_PROPERTY(nova::dock::DockModel* dockModel READ dockModel CONSTANT)
    Q_PROPERTY(nova::launchpad::LauncherModel* launcherModel READ launcherModel CONSTANT)
    Q_PROPERTY(nova::shell::PowerStatusMonitor* powerMonitor READ powerMonitor CONSTANT)
    Q_PROPERTY(nova::appkit::NovaWallpaperController* wallpaperController READ wallpaperController CONSTANT)

    Q_PROPERTY(QString activeAppTitle READ activeAppTitle NOTIFY activeAppChanged)
    Q_PROPERTY(QStringList activeMenuItems READ activeMenuItems NOTIFY activeAppChanged)
    Q_PROPERTY(QString currentTimeText READ currentTimeText NOTIFY timeChanged)
    Q_PROPERTY(QString powerStatusText READ powerStatusText NOTIFY systemIndicatorsChanged)
    Q_PROPERTY(QString networkStatusText READ networkStatusText NOTIFY systemIndicatorsChanged)
    Q_PROPERTY(bool launchpadOpen READ launchpadOpen WRITE setLaunchpadOpen NOTIFY launchpadOpenChanged)
    Q_PROPERTY(bool missionControlOpen READ missionControlOpen WRITE setMissionControlOpen NOTIFY missionControlOpenChanged)
    Q_PROPERTY(bool appSwitcherOpen READ appSwitcherOpen WRITE setAppSwitcherOpen NOTIFY appSwitcherOpenChanged)
    Q_PROPERTY(QString statusBanner READ statusBanner NOTIFY statusBannerChanged)

    Q_PROPERTY(bool powerPopoverOpen READ powerPopoverOpen WRITE setPowerPopoverOpen NOTIFY overlaysChanged)
    Q_PROPERTY(bool shellPreferencesOpen READ shellPreferencesOpen WRITE setShellPreferencesOpen NOTIFY overlaysChanged)
    Q_PROPERTY(int shellPreferencesTab READ shellPreferencesTab WRITE setShellPreferencesTab NOTIFY overlaysChanged)
    Q_PROPERTY(bool lockScreenOpen READ lockScreenOpen WRITE setLockScreenOpen NOTIFY overlaysChanged)
    Q_PROPERTY(QString infoSheetKind READ infoSheetKind NOTIFY overlaysChanged)
    Q_PROPERTY(QString pendingSessionAction READ pendingSessionAction NOTIFY overlaysChanged)

    Q_PROPERTY(bool showMenuBarDisplayBadge READ showMenuBarDisplayBadge WRITE setShowMenuBarDisplayBadge NOTIFY shellUiPrefsChanged)
    Q_PROPERTY(bool showMenuBarClock READ showMenuBarClock WRITE setShowMenuBarClock NOTIFY shellUiPrefsChanged)
    Q_PROPERTY(QString lastRequestedSettingsPage READ lastRequestedSettingsPage NOTIFY settingsPageRequested)

public:
    explicit ShellController(QObject* parent = nullptr);
    ~ShellController() override;

    nova::compositor::NovaWaylandServer* waylandServer() noexcept;
    nova::dock::DockModel* dockModel() noexcept;
    nova::launchpad::LauncherModel* launcherModel() noexcept;
    PowerStatusMonitor* powerMonitor() noexcept;
    nova::appkit::NovaWallpaperController* wallpaperController() noexcept;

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

    bool powerPopoverOpen() const noexcept;
    void setPowerPopoverOpen(bool open);

    bool shellPreferencesOpen() const noexcept;
    void setShellPreferencesOpen(bool open);

    int shellPreferencesTab() const noexcept;
    void setShellPreferencesTab(int tab);

    bool lockScreenOpen() const noexcept;
    void setLockScreenOpen(bool open);

    QString infoSheetKind() const noexcept;
    QString pendingSessionAction() const noexcept;

    bool showMenuBarDisplayBadge() const noexcept;
    void setShowMenuBarDisplayBadge(bool show);

    bool showMenuBarClock() const noexcept;
    void setShowMenuBarClock(bool show);

    QString lastRequestedSettingsPage() const noexcept;

    Q_INVOKABLE bool initializeCompositor(QWindow* hostWindow);
    static bool shouldStartSpiceAgent(const QString& displayEnv,
                                      bool virtioPortPresent,
                                      const QString& spiceAgentPath);
    Q_INVOKABLE void activateApplication(const QString& appId);
    Q_INVOKABLE void openSettingsPage(const QString& pageKey = QString());
    Q_INVOKABLE void toggleLaunchpad();
    Q_INVOKABLE void toggleMissionControl();
    Q_INVOKABLE void togglePowerPopover();
    Q_INVOKABLE void closeOverlays();
    Q_INVOKABLE void closeInfoSheet();
    Q_INVOKABLE void toggleAppSwitcher();
    Q_INVOKABLE void triggerMenuAction(const QString& menuItem);
    Q_INVOKABLE void triggerShellAction(const QString& actionId,
                                          const QRect& workArea = QRect(0, 30, 1280, 680),
                                          const QRect& fullRect = QRect(0, 0, 1280, 800));
    Q_INVOKABLE QVariantList menuItemsForTopMenu(const QString& menuName);
    Q_INVOKABLE QVariantList displayOutputs();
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
    void overlaysChanged();
    void shellUiPrefsChanged();
    void settingsPageRequested(const QString& pageKey);
    void displayOutputsChanged();

private slots:
    void refreshClock();
    void refreshSystemIndicators();

private:
    void registerDBusService();
    void ensureSpiceAgentRunning();
    void updateMenuForApp(const QString& appId, const QString& fallbackTitle = QString());
    void setStatusBanner(const QString& text);
    void openInfoSheet(const QString& kind, const QString& sessionAction = QString());
    QString resolveNovaBinary(const QString& binaryName) const;

    nova::compositor::NovaWaylandServer m_waylandServer;
    nova::dock::DockModel m_dockModel;
    nova::launchpad::LauncherModel m_launcherModel;
    nova::appkit::NovaThemeController m_themeController;
    nova::appkit::NovaWallpaperController m_wallpaperController;
    nova::appkit::NovaPreferences m_shellPreferences;
    PowerStatusMonitor m_powerMonitor;

    QString m_activeAppTitle{QStringLiteral("Nova Shell")};
    QStringList m_activeMenuItems;
    QString m_currentTimeText;
    QString m_powerStatusText{QStringLiteral("Power Unavailable")};
    QString m_networkStatusText{QStringLiteral("Network Ready")};
    bool m_launchpadOpen = false;
    bool m_missionControlOpen = false;
    bool m_appSwitcherOpen = false;
    bool m_powerPopoverOpen = false;
    bool m_shellPreferencesOpen = false;
    int m_shellPreferencesTab = 0;
    bool m_lockScreenOpen = false;
    QString m_infoSheetKind;
    QString m_pendingSessionAction;
    bool m_showMenuBarDisplayBadge = true;
    bool m_showMenuBarClock = true;
    QString m_lastRequestedSettingsPage;
    QString m_statusBanner{QStringLiteral("Nova Wayland compositor initializing...")};
    QTimer m_clockTimer;
    QTimer m_indicatorTimer;
    QProcess* m_spiceAgentProcess = nullptr;
};

}  // namespace nova::shell
