#include "nova/compositor/AppMenuProtocol.h"

#include <QPointer>
#include <QWaylandCompositor>
#include <QWaylandSurface>

#include <wayland-server-core.h>

extern "C" {
#include "wayland-appmenu-server-protocol.h"
}

namespace nova::compositor {

namespace {

struct AppMenuResourceData {
    QPointer<AppMenuProtocol> protocol;
    QPointer<QWaylandSurface> surface;
};

void handleSetAddress(wl_client* /*client*/,
                      wl_resource* resource,
                      const char* service_name,
                      const char* object_path) {
    auto* data = static_cast<AppMenuResourceData*>(wl_resource_get_user_data(resource));
    if (data == nullptr || data->protocol.isNull() || data->surface.isNull()) {
        return;
    }
    emit data->protocol->appMenuAddressChanged(
        data->surface.data(),
        QString::fromLatin1(service_name ? service_name : ""),
        QString::fromLatin1(object_path ? object_path : ""));
}

void handleRelease(wl_client* /*client*/, wl_resource* resource) {
    wl_resource_destroy(resource);
}

void destroyAppMenuResource(wl_resource* resource) {
    auto* data = static_cast<AppMenuResourceData*>(wl_resource_get_user_data(resource));
    delete data;
}

const struct org_kde_kwin_appmenu_interface kAppMenuImpl = {
    handleSetAddress,
    handleRelease,
};

void handleManagerCreate(wl_client* client,
                         wl_resource* managerResource,
                         uint32_t id,
                         wl_resource* surfaceResource) {
    auto* protocol = static_cast<AppMenuProtocol*>(wl_resource_get_user_data(managerResource));
    QWaylandSurface* surface = QWaylandSurface::fromResource(surfaceResource);

    wl_resource* resource = wl_resource_create(
        client,
        &org_kde_kwin_appmenu_interface,
        wl_resource_get_version(managerResource),
        id);
    if (resource == nullptr) {
        wl_client_post_no_memory(client);
        return;
    }

    auto* data = new AppMenuResourceData{protocol, surface};
    wl_resource_set_implementation(resource, &kAppMenuImpl, data, destroyAppMenuResource);
}

const struct org_kde_kwin_appmenu_manager_interface kAppMenuManagerImpl = {
    handleManagerCreate,
};

void bindAppMenuManager(wl_client* client, void* userData, uint32_t version, uint32_t id) {
    auto* protocol = static_cast<AppMenuProtocol*>(userData);
    wl_resource* resource = wl_resource_create(
        client,
        &org_kde_kwin_appmenu_manager_interface,
        static_cast<int>(version),
        id);
    if (resource == nullptr) {
        wl_client_post_no_memory(client);
        return;
    }
    wl_resource_set_implementation(resource, &kAppMenuManagerImpl, protocol, nullptr);
}

}  // namespace

AppMenuProtocol::AppMenuProtocol(QObject* parent) : QObject(parent) {}

AppMenuProtocol::~AppMenuProtocol() {
    if (m_global != nullptr) {
        wl_global_destroy(m_global);
        m_global = nullptr;
    }
}

bool AppMenuProtocol::initialize(QWaylandCompositor* compositor) {
    if (m_global != nullptr) {
        return true;
    }
    if (compositor == nullptr || compositor->display() == nullptr) {
        return false;
    }
    m_global = wl_global_create(
        compositor->display(),
        &org_kde_kwin_appmenu_manager_interface,
        1,
        this,
        bindAppMenuManager);
    return m_global != nullptr;
}

bool AppMenuProtocol::isInitialized() const noexcept {
    return m_global != nullptr;
}

}  // namespace nova::compositor
