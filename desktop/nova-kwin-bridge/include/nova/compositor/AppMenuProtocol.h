#pragma once

#include <QObject>
#include <QString>

struct wl_display;
struct wl_global;

class QWaylandCompositor;
class QWaylandSurface;

namespace nova::compositor {

/**
 * @brief Implements the `org_kde_kwin_appmenu_manager` Wayland global on top of
 *        QWaylandCompositor so Wayland clients can publish DBusMenu addresses.
 */
class AppMenuProtocol : public QObject {
    Q_OBJECT

public:
    explicit AppMenuProtocol(QObject* parent = nullptr);
    ~AppMenuProtocol() override;

    bool initialize(QWaylandCompositor* compositor);
    bool isInitialized() const noexcept;

signals:
    void appMenuAddressChanged(QWaylandSurface* surface,
                               const QString& serviceName,
                               const QString& objectPath);

private:
    wl_global* m_global = nullptr;
};

}  // namespace nova::compositor
