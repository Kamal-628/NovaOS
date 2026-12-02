#pragma once

#include <QObject>
#include <QRect>
#include <QString>
#include <QStringList>

#include <memory>

#include "nova/compositor/AppMenuProtocol.h"
#include "nova/compositor/DisplayModel.h"
#include "nova/compositor/KWinDBusClient.h"
#include "nova/compositor/WaylandWindowModel.h"

class QWaylandQuickCompositor;
class QWaylandQuickOutput;
class QWaylandXdgDecorationManagerV1;
class QWaylandXdgOutputManagerV1;
class QWaylandXdgOutputV1;
class QWaylandXdgShell;
class QWindow;

namespace nova::compositor {

/**
 * @brief Coordinates the embedded QtWaylandCompositor socket, KWin D-Bus bridge,
 *        multi-monitor display model, and Wayland client process lifecycle/recovery.
 */
class NovaWaylandServer : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)
    Q_PROPERTY(QString socketName READ socketName NOTIFY runningChanged)
    Q_PROPERTY(QString backendDescription READ backendDescription NOTIFY runningChanged)
    Q_PROPERTY(bool appMenuProtocolActive READ isAppMenuProtocolActive NOTIFY runningChanged)
    Q_PROPERTY(nova::compositor::WaylandWindowModel* windowModel READ windowModel CONSTANT)
    Q_PROPERTY(nova::compositor::KWinDBusClient* kwinClient READ kwinClient CONSTANT)
    Q_PROPERTY(nova::compositor::DisplayModel* displayModel READ displayModel CONSTANT)
    Q_PROPERTY(QString lastCrashMessage READ lastCrashMessage NOTIFY crashStateChanged)
    Q_PROPERTY(bool hasCrashBanner READ hasCrashBanner NOTIFY crashStateChanged)

public:
    explicit NovaWaylandServer(QObject* parent = nullptr);
    ~NovaWaylandServer() override;

    Q_INVOKABLE bool start(QWindow* hostWindow, const QString& preferredSocketName = QString());

    bool isRunning() const noexcept;
    QString socketName() const noexcept;
    QString backendDescription() const;
    bool isAppMenuProtocolActive() const noexcept;

    WaylandWindowModel* windowModel() noexcept;
    KWinDBusClient* kwinClient() noexcept;
    DisplayModel* displayModel() noexcept;

    QString lastCrashMessage() const noexcept;
    bool hasCrashBanner() const noexcept;

    Q_INVOKABLE bool launchWaylandApplication(const QString& appId,
                                              const QString& program,
                                              const QStringList& args = {});
    Q_INVOKABLE bool relaunchLastCrashed();
    Q_INVOKABLE void dismissCrashBanner();
    Q_INVOKABLE void setWorkArea(const QRect& workArea);

signals:
    void runningChanged();
    void crashStateChanged();
    void clientLaunched(const QString& appId, qint64 pid);
    void clientCrashed(const QString& appId, int exitCode);

private:
    std::unique_ptr<QWaylandQuickCompositor> m_compositor;
    std::unique_ptr<QWaylandQuickOutput> m_output;
    std::unique_ptr<QWaylandXdgShell> m_xdgShell;
    std::unique_ptr<QWaylandXdgDecorationManagerV1> m_decorationManager;
    std::unique_ptr<QWaylandXdgOutputManagerV1> m_xdgOutputManager;
    std::unique_ptr<QWaylandXdgOutputV1> m_xdgOutput;
    AppMenuProtocol m_appMenuProtocol;

    WaylandWindowModel m_windowModel;
    KWinDBusClient m_kwinClient;
    DisplayModel m_displayModel;

    bool m_running = false;
    QString m_socketName;
    QRect m_workArea{0, 30, 1280, 684};

    QString m_lastCrashMessage;
    QString m_lastCrashedAppId;
    QString m_lastCrashedProgram;
    QStringList m_lastCrashedArgs;
};

}  // namespace nova::compositor
