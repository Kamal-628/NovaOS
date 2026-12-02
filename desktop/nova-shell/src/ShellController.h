#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "nova/dock/DockModel.h"
#include "nova/launchpad/LauncherModel.h"

namespace nova::shell {

/**
 * @brief Central coordinator for the Nova Shell development prototype.
 */
class ShellController : public QObject {
    Q_OBJECT

    Q_PROPERTY(nova::dock::DockModel* dockModel READ dockModel CONSTANT)
    Q_PROPERTY(nova::launchpad::LauncherModel* launcherModel READ launcherModel CONSTANT)
    Q_PROPERTY(QString activeAppTitle READ activeAppTitle NOTIFY activeAppChanged)
    Q_PROPERTY(QStringList activeMenuItems READ activeMenuItems NOTIFY activeAppChanged)
    Q_PROPERTY(QString currentTimeText READ currentTimeText NOTIFY timeChanged)
    Q_PROPERTY(bool launchpadOpen READ launchpadOpen WRITE setLaunchpadOpen NOTIFY launchpadOpenChanged)
    Q_PROPERTY(QString statusBanner READ statusBanner NOTIFY statusBannerChanged)

public:
    explicit ShellController(QObject* parent = nullptr);

    nova::dock::DockModel* dockModel() noexcept;
    nova::launchpad::LauncherModel* launcherModel() noexcept;

    QString activeAppTitle() const noexcept;
    QStringList activeMenuItems() const noexcept;
    QString currentTimeText() const noexcept;

    bool launchpadOpen() const noexcept;
    void setLaunchpadOpen(bool open);

    QString statusBanner() const noexcept;

    Q_INVOKABLE void activateApplication(const QString& appId);
    Q_INVOKABLE void toggleLaunchpad();
    Q_INVOKABLE void triggerMenuAction(const QString& menuItem);

signals:
    void activeAppChanged();
    void timeChanged();
    void launchpadOpenChanged();
    void statusBannerChanged();

private slots:
    void refreshClock();

private:
    void updateMenuForApp(const QString& appId);
    void setStatusBanner(const QString& text);
    bool tryLaunchExternalBinary(const QString& binaryName);

    nova::dock::DockModel m_dockModel;
    nova::launchpad::LauncherModel m_launcherModel;
    QString m_activeAppTitle{QStringLiteral("Files")};
    QStringList m_activeMenuItems;
    QString m_currentTimeText;
    bool m_launchpadOpen = false;
    QString m_statusBanner{QStringLiteral("Nova Shell prototype active · Window decorations via NovaWindowFrame")};
    QTimer m_clockTimer;
};

}  // namespace nova::shell
