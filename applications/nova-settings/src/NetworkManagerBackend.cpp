#include "NetworkManagerBackend.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QUuid>

#include <algorithm>
#include <arpa/inet.h>

namespace nova::settings {

namespace {

const QString kNmService = QStringLiteral("org.freedesktop.NetworkManager");
const QString kNmPath = QStringLiteral("/org/freedesktop/NetworkManager");
const QString kNmIface = QStringLiteral("org.freedesktop.NetworkManager");
const QString kNmDeviceIface = QStringLiteral("org.freedesktop.NetworkManager.Device");
const QString kNmWifiIface = QStringLiteral("org.freedesktop.NetworkManager.Device.Wireless");
const QString kNmApIface = QStringLiteral("org.freedesktop.NetworkManager.AccessPoint");
const QString kNmSettingsPath = QStringLiteral("/org/freedesktop/NetworkManager/Settings");
const QString kNmSettingsIface = QStringLiteral("org.freedesktop.NetworkManager.Settings");
const QString kNmConnIface = QStringLiteral("org.freedesktop.NetworkManager.Settings.Connection");
const QString kNmActiveConnIface = QStringLiteral("org.freedesktop.NetworkManager.Connection.Active");
const QString kNmIp4Iface = QStringLiteral("org.freedesktop.NetworkManager.IP4Config");
const QString kNmIp6Iface = QStringLiteral("org.freedesktop.NetworkManager.IP6Config");
const QString kNmAgentMgrPath = QStringLiteral("/org/freedesktop/NetworkManager/AgentManager");
const QString kNmAgentMgrIface = QStringLiteral("org.freedesktop.NetworkManager.AgentManager");
const QString kSecretAgentObjPath = QStringLiteral("/org/freedesktop/NetworkManager/SecretAgent");
const QString kPropsIface = QStringLiteral("org.freedesktop.DBus.Properties");

void ensureNmMetaTypes() {
    static const bool registered = []() {
        qDBusRegisterMetaType<NMSettingsMap>();
        qDBusRegisterMetaType<QList<QVariantMap>>();
        return true;
    }();
    Q_UNUSED(registered);
}

bool validObjectPath(const QString& path) {
    return !path.isEmpty() && path != QLatin1String("/");
}

QStringList decodeObjectPaths(const QVariant& v) {
    QStringList out;
    if (v.canConvert<QList<QDBusObjectPath>>()) {
        for (const auto& p : v.value<QList<QDBusObjectPath>>()) {
            if (validObjectPath(p.path())) out.push_back(p.path());
        }
    } else if (v.canConvert<QDBusArgument>()) {
        const auto arg = v.value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd()) {
            QDBusObjectPath p;
            arg >> p;
            if (validObjectPath(p.path())) out.push_back(p.path());
        }
        arg.endArray();
    } else if (v.canConvert<QStringList>()) {
        for (const QString& s : v.toStringList()) {
            if (validObjectPath(s)) out.push_back(s);
        }
    }
    return out;
}

NMSettingsMap decodeSettingsMap(const QVariant& v) {
    NMSettingsMap result;
    if (v.canConvert<NMSettingsMap>()) {
        return v.value<NMSettingsMap>();
    }
    if (v.canConvert<QDBusArgument>()) {
        const auto arg = v.value<QDBusArgument>();
        arg >> result;
    }
    return result;
}

QList<QVariantMap> decodeListOfMaps(const QVariant& v) {
    QList<QVariantMap> list;
    if (v.canConvert<QList<QVariantMap>>()) {
        return v.value<QList<QVariantMap>>();
    }
    if (v.canConvert<QDBusArgument>()) {
        const auto arg = v.value<QDBusArgument>();
        arg >> list;
    } else if (v.typeId() == QMetaType::QVariantList) {
        for (const QVariant& item : v.toList()) {
            if (item.canConvert<QVariantMap>()) list.push_back(item.toMap());
        }
    }
    return list;
}

QVariantMap getAllProperties(const QDBusConnection& bus, const QString& path, const QString& iface) {
    QDBusInterface props(kNmService, path, kPropsIface, bus);
    if (!props.isValid()) return {};
    const QDBusReply<QVariantMap> reply = props.call(QStringLiteral("GetAll"), iface);
    return reply.isValid() ? reply.value() : QVariantMap{};
}

QString nmDeviceTypeLabel(uint typeCode) {
    switch (typeCode) {
    case 1: return QStringLiteral("Ethernet");
    case 2: return QStringLiteral("Wi-Fi");
    case 5: return QStringLiteral("Bluetooth PAN");
    case 14: return QStringLiteral("Generic / Loopback");
    default: return QStringLiteral("Network (%1)").arg(typeCode);
    }
}

QString nmDeviceStateLabel(uint stateCode) {
    switch (stateCode) {
    case 20: return QStringLiteral("Unavailable");
    case 30: return QStringLiteral("Disconnected");
    case 40: return QStringLiteral("Preparing");
    case 50: return QStringLiteral("Configuring");
    case 60: return QStringLiteral("Authenticating");
    case 70: return QStringLiteral("Obtaining IP");
    case 100: return QStringLiteral("Connected");
    case 110: return QStringLiteral("Disconnecting");
    case 120: return QStringLiteral("Failed");
    default: return QStringLiteral("State %1").arg(stateCode);
    }
}

}  // namespace

NovaNmSecretAgentAdaptor::NovaNmSecretAgentAdaptor(NetworkManagerBackend* parent)
    : QDBusAbstractAdaptor(parent), m_backend(parent) {}

NMSettingsMap NovaNmSecretAgentAdaptor::GetSecrets(const NMSettingsMap& connection,
                                                   const QDBusObjectPath& connectionPath,
                                                   const QString& settingName,
                                                   const QStringList& hints,
                                                   uint flags,
                                                   const QDBusMessage& message) {
    Q_UNUSED(hints);
    Q_UNUSED(flags);
    message.setDelayedReply(true);
    if (m_backend != nullptr) {
        m_backend->handleAgentGetSecrets(connection, connectionPath, settingName, message);
    }
    return {};
}

void NovaNmSecretAgentAdaptor::CancelGetSecrets(const QDBusObjectPath& connectionPath,
                                                const QString& settingName) {
    if (m_backend != nullptr) {
        m_backend->handleAgentCancelSecrets(connectionPath, settingName);
    }
}

void NovaNmSecretAgentAdaptor::SaveSecrets(const NMSettingsMap& connection,
                                           const QDBusObjectPath& connectionPath) {
    Q_UNUSED(connection);
    Q_UNUSED(connectionPath);
}

void NovaNmSecretAgentAdaptor::DeleteSecrets(const NMSettingsMap& connection,
                                             const QDBusObjectPath& connectionPath) {
    Q_UNUSED(connection);
    Q_UNUSED(connectionPath);
}

NetworkManagerBackend::NetworkManagerBackend(const QDBusConnection& bus,
                                             PolkitHelper* polkit,
                                             QObject* parent)
    : QObject(parent),
      m_bus(bus),
      m_polkit(polkit),
      m_watcher(kNmService, bus, QDBusServiceWatcher::WatchForOwnerChange) {
    ensureNmMetaTypes();

    if (m_polkit == nullptr) {
        m_polkit = new PolkitHelper(m_bus, this);
    }

    m_agentAdaptor = new NovaNmSecretAgentAdaptor(this);
    m_agentObjectRegistered =
        m_bus.registerObject(kSecretAgentObjPath, this, QDBusConnection::ExportAdaptors);

    connect(&m_watcher, &QDBusServiceWatcher::serviceRegistered,
            this, &NetworkManagerBackend::onServiceRegistered);
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered,
            this, &NetworkManagerBackend::onServiceUnregistered);

    setupServiceSubscriptions();
    refreshAll();
}

NetworkManagerBackend::~NetworkManagerBackend() {
    if (m_hasPendingSecret) {
        respondSecretPrompt(QString(), false);
    }
    if (m_available && m_secretAgentRegistered && m_bus.isConnected()) {
        QDBusInterface mgr(kNmService, kNmAgentMgrPath, kNmAgentMgrIface, m_bus);
        if (mgr.isValid()) {
            mgr.call(QDBus::NoBlock, QStringLiteral("Unregister"));
        }
    }
    if (m_agentObjectRegistered) {
        m_bus.unregisterObject(kSecretAgentObjPath);
    }
    teardownServiceSubscriptions();
}

QString NetworkManagerBackend::bandFromFrequency(uint freqMhz) {
    if (freqMhz >= 5925) return QStringLiteral("6 GHz");
    if (freqMhz >= 4900) return QStringLiteral("5 GHz");
    if (freqMhz >= 2400) return QStringLiteral("2.4 GHz");
    return QString();
}

QString NetworkManagerBackend::securityFromFlags(uint flags, uint wpaFlags, uint rsnFlags) {
    if ((rsnFlags & 0x200u) != 0 || (wpaFlags & 0x200u) != 0) {
        return QStringLiteral("Enterprise");
    }
    if ((rsnFlags & 0x400u) != 0) {
        return QStringLiteral("WPA3");
    }
    if (rsnFlags != 0 && wpaFlags != 0) {
        return QStringLiteral("WPA2/WPA3");
    }
    if (rsnFlags != 0) {
        return QStringLiteral("WPA2");
    }
    if (wpaFlags != 0) {
        return QStringLiteral("WPA");
    }
    if ((flags & 0x1u) != 0) {
        return QStringLiteral("WEP");
    }
    return QStringLiteral("Open");
}

QString NetworkManagerBackend::deviceReasonMessage(uint reason) {
    switch (reason) {
    case 7: return QStringLiteral("Authentication failed or incorrect Wi-Fi password");
    case 8: return QStringLiteral("Supplicant disconnected unexpectedly");
    case 10: return QStringLiteral("Authentication secrets required or denied");
    case 11: return QStringLiteral("Supplicant timed out while authenticating");
    case 15: return QStringLiteral("DHCP IP configuration expired or timed out");
    case 53: return QStringLiteral("SSID not found or out of range");
    default: return QString();
    }
}

void NetworkManagerBackend::setError(const QString& err) {
    if (m_lastError != err) {
        m_lastError = err;
        emit errorChanged();
    }
}

void NetworkManagerBackend::clearError() {
    setError(QString());
}

void NetworkManagerBackend::setActionStatus(const QString& status) {
    if (m_actionStatus != status) {
        m_actionStatus = status;
        emit actionStatusChanged();
    }
}

void NetworkManagerBackend::setupServiceSubscriptions() {
    if (!m_bus.isConnected()) return;

    m_bus.connect(kNmService, kNmPath, kPropsIface, QStringLiteral("PropertiesChanged"),
                  this, SLOT(onNmPropertiesChanged(QString,QVariantMap,QStringList)));
    m_bus.connect(kNmService, kNmPath, kNmIface, QStringLiteral("DeviceAdded"),
                  this, SLOT(onDeviceAdded(QDBusObjectPath)));
    m_bus.connect(kNmService, kNmPath, kNmIface, QStringLiteral("DeviceRemoved"),
                  this, SLOT(onDeviceRemoved(QDBusObjectPath)));
    m_bus.connect(kNmService, kNmSettingsPath, kNmSettingsIface, QStringLiteral("NewConnection"),
                  this, SLOT(onConnectionsChanged()));
    m_bus.connect(kNmService, kNmSettingsPath, kNmSettingsIface, QStringLiteral("ConnectionRemoved"),
                  this, SLOT(onConnectionsChanged()));
}

void NetworkManagerBackend::teardownServiceSubscriptions() {
    if (!m_bus.isConnected()) return;

    m_bus.disconnect(kNmService, kNmPath, kPropsIface, QStringLiteral("PropertiesChanged"),
                     this, SLOT(onNmPropertiesChanged(QString,QVariantMap,QStringList)));
    m_bus.disconnect(kNmService, kNmPath, kNmIface, QStringLiteral("DeviceAdded"),
                     this, SLOT(onDeviceAdded(QDBusObjectPath)));
    m_bus.disconnect(kNmService, kNmPath, kNmIface, QStringLiteral("DeviceRemoved"),
                     this, SLOT(onDeviceRemoved(QDBusObjectPath)));
    m_bus.disconnect(kNmService, kNmSettingsPath, kNmSettingsIface, QStringLiteral("NewConnection"),
                     this, SLOT(onConnectionsChanged()));
    m_bus.disconnect(kNmService, kNmSettingsPath, kNmSettingsIface, QStringLiteral("ConnectionRemoved"),
                     this, SLOT(onConnectionsChanged()));

    subscribeWirelessDevice(QString());
}

void NetworkManagerBackend::subscribeWirelessDevice(const QString& devicePath) {
    if (m_subscribedWifiDevicePath == devicePath) return;

    if (!m_subscribedWifiDevicePath.isEmpty() && m_bus.isConnected()) {
        m_bus.disconnect(kNmService, m_subscribedWifiDevicePath, kNmWifiIface,
                         QStringLiteral("AccessPointAdded"), this, SLOT(onWifiDeviceSignal()));
        m_bus.disconnect(kNmService, m_subscribedWifiDevicePath, kNmWifiIface,
                         QStringLiteral("AccessPointRemoved"), this, SLOT(onWifiDeviceSignal()));
        m_bus.disconnect(kNmService, m_subscribedWifiDevicePath, kNmDeviceIface,
                         QStringLiteral("StateChanged"), this, SLOT(onDeviceStateChanged(uint,uint,uint)));
        m_bus.disconnect(kNmService, m_subscribedWifiDevicePath, kPropsIface,
                         QStringLiteral("PropertiesChanged"), this, SLOT(onWifiDeviceSignal()));
    }

    m_subscribedWifiDevicePath = devicePath;
    if (!m_subscribedWifiDevicePath.isEmpty() && m_bus.isConnected()) {
        m_bus.connect(kNmService, m_subscribedWifiDevicePath, kNmWifiIface,
                      QStringLiteral("AccessPointAdded"), this, SLOT(onWifiDeviceSignal()));
        m_bus.connect(kNmService, m_subscribedWifiDevicePath, kNmWifiIface,
                      QStringLiteral("AccessPointRemoved"), this, SLOT(onWifiDeviceSignal()));
        m_bus.connect(kNmService, m_subscribedWifiDevicePath, kNmDeviceIface,
                      QStringLiteral("StateChanged"), this, SLOT(onDeviceStateChanged(uint,uint,uint)));
        m_bus.connect(kNmService, m_subscribedWifiDevicePath, kPropsIface,
                      QStringLiteral("PropertiesChanged"), this, SLOT(onWifiDeviceSignal()));
    }
}

void NetworkManagerBackend::registerSecretAgent() {
    m_secretAgentRegistered = false;
    if (!m_agentObjectRegistered || !m_available || !m_bus.isConnected()) return;

    QDBusInterface mgr(kNmService, kNmAgentMgrPath, kNmAgentMgrIface, m_bus);
    if (!mgr.isValid()) return;

    const QDBusReply<void> reply = mgr.call(QStringLiteral("RegisterWithCapabilities"),
                                            QStringLiteral("org.novaos.Settings"),
                                            static_cast<uint>(0));
    if (reply.isValid()) {
        m_secretAgentRegistered = true;
    } else {
        const QDBusReply<void> fallback = mgr.call(QStringLiteral("Register"),
                                                   QStringLiteral("org.novaos.Settings"));
        m_secretAgentRegistered = fallback.isValid();
    }
}

void NetworkManagerBackend::refreshAll() {
    const bool registered = m_bus.isConnected() && m_bus.interface() != nullptr &&
                            m_bus.interface()->isServiceRegistered(kNmService).value();

    m_wifiDevices.clear();
    m_otherDevices.clear();
    m_networks.clear();
    m_savedConnections.clear();
    m_profiles.clear();
    m_currentConnection.clear();

    if (!registered) {
        m_available = false;
        m_wifiEnabled = false;
        m_scanning = false;
        m_connecting = false;
        m_secretAgentRegistered = false;
        m_serviceStatus = QStringLiteral("NetworkManager service (org.freedesktop.NetworkManager) unavailable");
        emit stateChanged();
        return;
    }

    m_available = true;
    const QVariantMap nmProps = getAllProperties(m_bus, kNmPath, kNmIface);
    m_wifiEnabled = nmProps.value(QStringLiteral("WirelessEnabled")).toBool();
    m_hardwareWifiEnabled = nmProps.contains(QStringLiteral("WirelessHardwareEnabled"))
                                ? nmProps.value(QStringLiteral("WirelessHardwareEnabled")).toBool()
                                : true;

    registerSecretAgent();
    refreshDevices();
    refreshSavedConnections();
    refreshAccessPoints();
    refreshActiveConnectionDetails();

    const QString ifaceName = m_currentConnection.value(QStringLiteral("interfaceName")).toString();
    const QString activeSsid = m_currentConnection.value(QStringLiteral("ssid")).toString();
    if (!activeSsid.isEmpty()) {
        m_serviceStatus = QStringLiteral("Connected to %1 (%2)").arg(activeSsid, ifaceName);
    } else if (m_wifiDevices.isEmpty()) {
        m_serviceStatus = QStringLiteral("NetworkManager active · No Wi-Fi adapter detected");
    } else if (!m_hardwareWifiEnabled) {
        m_serviceStatus = QStringLiteral("Wi-Fi hardware kill-switch active");
    } else {
        m_serviceStatus = m_wifiEnabled
                              ? QStringLiteral("Wi-Fi On (%1 interface%2)").arg(m_wifiDevices.size()).arg(m_wifiDevices.size() == 1 ? "" : "s")
                              : QStringLiteral("Wi-Fi Off");
    }

    emit stateChanged();
}

void NetworkManagerBackend::refreshDevices() {
    QDBusInterface nm(kNmService, kNmPath, kNmIface, m_bus);
    QStringList devPaths;
    const QDBusReply<QList<QDBusObjectPath>> reply = nm.call(QStringLiteral("GetAllDevices"));
    if (reply.isValid()) {
        for (const auto& p : reply.value()) {
            if (validObjectPath(p.path())) devPaths.push_back(p.path());
        }
    } else {
        devPaths = decodeObjectPaths(nm.property("AllDevices"));
        if (devPaths.isEmpty()) {
            devPaths = decodeObjectPaths(nm.property("Devices"));
        }
    }

    bool selectedStillPresent = false;
    for (const QString& devPath : devPaths) {
        const QVariantMap dprops = getAllProperties(m_bus, devPath, kNmDeviceIface);
        const uint dtype = dprops.value(QStringLiteral("DeviceType")).toUInt();
        const uint dstate = dprops.value(QStringLiteral("State")).toUInt();
        const QString iface = dprops.value(QStringLiteral("Interface")).toString();

        QVariantMap item;
        item.insert(QStringLiteral("objectPath"), devPath);
        item.insert(QStringLiteral("interfaceName"), iface);
        item.insert(QStringLiteral("deviceType"), nmDeviceTypeLabel(dtype));
        item.insert(QStringLiteral("state"), dstate);
        item.insert(QStringLiteral("stateLabel"), nmDeviceStateLabel(dstate));

        if (dtype == 2u) {
            m_wifiDevices.push_back(item);
            if (devPath == m_selectedWifiDevicePath) {
                selectedStillPresent = true;
            }
        } else {
            m_otherDevices.push_back(item);
        }
    }

    if (!selectedStillPresent) {
        m_selectedWifiDevicePath = m_wifiDevices.isEmpty()
                                       ? QString()
                                       : m_wifiDevices.first().toMap().value(QStringLiteral("objectPath")).toString();
    }
    subscribeWirelessDevice(m_selectedWifiDevicePath);
}

void NetworkManagerBackend::refreshSavedConnections() {
    QDBusInterface settings(kNmService, kNmSettingsPath, kNmSettingsIface, m_bus);
    if (!settings.isValid()) return;

    const QDBusReply<QList<QDBusObjectPath>> reply = settings.call(QStringLiteral("ListConnections"));
    if (!reply.isValid()) return;

    for (const QDBusObjectPath& connObj : reply.value()) {
        QDBusInterface connIface(kNmService, connObj.path(), kNmConnIface, m_bus);
        if (!connIface.isValid()) continue;

        const QDBusMessage msg = connIface.call(QStringLiteral("GetSettings"));
        if (msg.type() == QDBusMessage::ErrorMessage || msg.arguments().isEmpty()) continue;

        const NMSettingsMap cfg = decodeSettingsMap(msg.arguments().constFirst());
        const QVariantMap connSection = cfg.value(QStringLiteral("connection"));
        if (connSection.value(QStringLiteral("type")).toString() != QLatin1String("802-11-wireless")) {
            continue;
        }

        const QVariantMap wifiSection = cfg.value(QStringLiteral("802-11-wireless"));
        const QVariantMap secSection = cfg.value(QStringLiteral("802-11-wireless-security"));
        const QString ssid = QString::fromUtf8(wifiSection.value(QStringLiteral("ssid")).toByteArray());
        const QString id = connSection.value(QStringLiteral("id")).toString();
        const bool autoConn = connSection.contains(QStringLiteral("autoconnect"))
                                  ? connSection.value(QStringLiteral("autoconnect")).toBool()
                                  : true;
        const QString keyMgmt = secSection.value(QStringLiteral("key-mgmt")).toString();

        SavedProfile profile;
        profile.connectionPath = connObj.path();
        profile.uuid = connSection.value(QStringLiteral("uuid")).toString();
        profile.id = id.isEmpty() ? ssid : id;
        profile.ssid = ssid;
        profile.security = keyMgmt.isEmpty() ? QStringLiteral("Open") : keyMgmt;
        profile.autoConnect = autoConn;
        m_profiles.push_back(profile);

        QVariantMap row;
        row.insert(QStringLiteral("connectionPath"), profile.connectionPath);
        row.insert(QStringLiteral("uuid"), profile.uuid);
        row.insert(QStringLiteral("id"), profile.id);
        row.insert(QStringLiteral("ssid"), profile.ssid);
        row.insert(QStringLiteral("security"), profile.security);
        row.insert(QStringLiteral("autoConnect"), profile.autoConnect);
        m_savedConnections.push_back(row);
    }
}

void NetworkManagerBackend::refreshAccessPoints() {
    if (m_selectedWifiDevicePath.isEmpty()) return;

    QDBusInterface wifiDev(kNmService, m_selectedWifiDevicePath, kNmWifiIface, m_bus);
    if (!wifiDev.isValid()) return;

    const QString activeApPath = wifiDev.property("ActiveAccessPoint").value<QDBusObjectPath>().path();
    QStringList apPaths;
    const QDBusReply<QList<QDBusObjectPath>> reply = wifiDev.call(QStringLiteral("GetAccessPoints"));
    if (reply.isValid()) {
        for (const auto& p : reply.value()) {
            if (validObjectPath(p.path())) apPaths.push_back(p.path());
        }
    } else {
        apPaths = decodeObjectPaths(wifiDev.property("AccessPoints"));
    }

    QMap<QString, QVariantMap> bestBySsid;
    for (const QString& apPath : apPaths) {
        const QVariantMap ap = getAllProperties(m_bus, apPath, kNmApIface);
        const QString ssid = QString::fromUtf8(ap.value(QStringLiteral("Ssid")).toByteArray());
        if (ssid.isEmpty()) continue;

        const uint strength = ap.value(QStringLiteral("Strength")).toUInt();
        const uint freq = ap.value(QStringLiteral("Frequency")).toUInt();
        const QString band = bandFromFrequency(freq);
        const QString security = securityFromFlags(
            ap.value(QStringLiteral("Flags")).toUInt(),
            ap.value(QStringLiteral("WpaFlags")).toUInt(),
            ap.value(QStringLiteral("RsnFlags")).toUInt());
        const bool isConnected = (apPath == activeApPath);

        QString savedPath;
        bool autoConnect = false;
        for (const SavedProfile& p : m_profiles) {
            if (p.ssid == ssid) {
                savedPath = p.connectionPath;
                autoConnect = p.autoConnect;
                break;
            }
        }

        if (bestBySsid.contains(ssid)) {
            const auto& existing = bestBySsid.value(ssid);
            if (!isConnected && existing.value(QStringLiteral("signal")).toUInt() >= strength) {
                continue;
            }
        }

        QVariantMap row;
        row.insert(QStringLiteral("ssid"), ssid);
        row.insert(QStringLiteral("apPath"), apPath);
        row.insert(QStringLiteral("signal"), static_cast<int>(strength));
        row.insert(QStringLiteral("frequencyMhz"), static_cast<int>(freq));
        row.insert(QStringLiteral("band"), band);
        row.insert(QStringLiteral("security"), security);
        row.insert(QStringLiteral("secured"), security != QLatin1String("Open"));
        row.insert(QStringLiteral("connected"), isConnected);
        row.insert(QStringLiteral("saved"), !savedPath.isEmpty());
        row.insert(QStringLiteral("connectionPath"), savedPath);
        row.insert(QStringLiteral("autoConnect"), autoConnect);
        bestBySsid.insert(ssid, row);
    }

    QList<QVariantMap> sorted = bestBySsid.values();
    std::sort(sorted.begin(), sorted.end(), [](const QVariantMap& a, const QVariantMap& b) {
        const bool ac = a.value(QStringLiteral("connected")).toBool();
        const bool bc = b.value(QStringLiteral("connected")).toBool();
        if (ac != bc) return ac;
        const bool as = a.value(QStringLiteral("saved")).toBool();
        const bool bs = b.value(QStringLiteral("saved")).toBool();
        if (as != bs) return as;
        return a.value(QStringLiteral("signal")).toInt() > b.value(QStringLiteral("signal")).toInt();
    });

    for (const QVariantMap& entry : sorted) {
        m_networks.push_back(entry);
    }
}

void NetworkManagerBackend::refreshActiveConnectionDetails() {
    m_connecting = false;
    if (m_selectedWifiDevicePath.isEmpty()) return;

    const QVariantMap devProps = getAllProperties(m_bus, m_selectedWifiDevicePath, kNmDeviceIface);
    const QString activePath = devProps.value(QStringLiteral("ActiveConnection")).value<QDBusObjectPath>().path();
    const uint dstate = devProps.value(QStringLiteral("State")).toUInt();
    m_connecting = (dstate >= 40u && dstate <= 70u);

    if (!validObjectPath(activePath)) return;

    const QVariantMap acProps = getAllProperties(m_bus, activePath, kNmActiveConnIface);
    const QVariantMap wifiProps = getAllProperties(m_bus, m_selectedWifiDevicePath, kNmWifiIface);
    const QString apPath = wifiProps.value(QStringLiteral("ActiveAccessPoint")).value<QDBusObjectPath>().path();
    const QVariantMap apProps = validObjectPath(apPath) ? getAllProperties(m_bus, apPath, kNmApIface) : QVariantMap{};

    QString ssid = QString::fromUtf8(apProps.value(QStringLiteral("Ssid")).toByteArray());
    if (ssid.isEmpty()) {
        ssid = acProps.value(QStringLiteral("Id")).toString();
    }

    QString ipv4Addr;
    QString gateway;
    QStringList dnsServers;
    const QString ip4Path = devProps.value(QStringLiteral("Ip4Config")).value<QDBusObjectPath>().path();
    if (validObjectPath(ip4Path)) {
        const QVariantMap ip4 = getAllProperties(m_bus, ip4Path, kNmIp4Iface);
        const auto addrList = decodeListOfMaps(ip4.value(QStringLiteral("AddressData")));
        if (!addrList.isEmpty()) {
            const auto& first = addrList.first();
            ipv4Addr = QStringLiteral("%1/%2")
                           .arg(first.value(QStringLiteral("address")).toString())
                           .arg(first.value(QStringLiteral("prefix")).toUInt());
        }
        gateway = ip4.value(QStringLiteral("Gateway")).toString();

        const auto nsList = decodeListOfMaps(ip4.value(QStringLiteral("NameserverData")));
        for (const QVariantMap& ns : nsList) {
            const QString addr = ns.value(QStringLiteral("address")).toString();
            if (!addr.isEmpty()) dnsServers.push_back(addr);
        }
        if (dnsServers.isEmpty() && ip4.value(QStringLiteral("Nameservers")).canConvert<QList<uint>>()) {
            for (uint rawIp : ip4.value(QStringLiteral("Nameservers")).value<QList<uint>>()) {
                char buf[INET_ADDRSTRLEN] = {};
                if (::inet_ntop(AF_INET, &rawIp, buf, sizeof(buf)) != nullptr) {
                    dnsServers.push_back(QString::fromLatin1(buf));
                }
            }
        }
    }

    QString ipv6Addr;
    const QString ip6Path = devProps.value(QStringLiteral("Ip6Config")).value<QDBusObjectPath>().path();
    if (validObjectPath(ip6Path)) {
        const QVariantMap ip6 = getAllProperties(m_bus, ip6Path, kNmIp6Iface);
        const auto addr6List = decodeListOfMaps(ip6.value(QStringLiteral("AddressData")));
        if (!addr6List.isEmpty()) {
            const auto& first = addr6List.first();
            ipv6Addr = QStringLiteral("%1/%2")
                           .arg(first.value(QStringLiteral("address")).toString())
                           .arg(first.value(QStringLiteral("prefix")).toUInt());
        }
    }

    const uint bitrateKbps = wifiProps.value(QStringLiteral("Bitrate")).toUInt();
    m_currentConnection.insert(QStringLiteral("active"), true);
    m_currentConnection.insert(QStringLiteral("activeConnectionPath"), activePath);
    m_currentConnection.insert(QStringLiteral("connectionPath"),
                               acProps.value(QStringLiteral("Connection")).value<QDBusObjectPath>().path());
    m_currentConnection.insert(QStringLiteral("ssid"), ssid);
    m_currentConnection.insert(QStringLiteral("interfaceName"), devProps.value(QStringLiteral("Interface")).toString());
    m_currentConnection.insert(QStringLiteral("signal"), apProps.value(QStringLiteral("Strength")).toInt());
    m_currentConnection.insert(QStringLiteral("band"), bandFromFrequency(apProps.value(QStringLiteral("Frequency")).toUInt()));
    m_currentConnection.insert(QStringLiteral("security"), securityFromFlags(
                                                             apProps.value(QStringLiteral("Flags")).toUInt(),
                                                             apProps.value(QStringLiteral("WpaFlags")).toUInt(),
                                                             apProps.value(QStringLiteral("RsnFlags")).toUInt()));
    m_currentConnection.insert(QStringLiteral("ipv4"), ipv4Addr.isEmpty() ? QStringLiteral("Pending / DHCP") : ipv4Addr);
    m_currentConnection.insert(QStringLiteral("ipv6"), ipv6Addr.isEmpty() ? QStringLiteral("None") : ipv6Addr);
    m_currentConnection.insert(QStringLiteral("gateway"), gateway.isEmpty() ? QStringLiteral("—") : gateway);
    m_currentConnection.insert(QStringLiteral("dns"), dnsServers.isEmpty() ? QStringLiteral("Auto / None") : dnsServers.join(QStringLiteral(", ")));
    m_currentConnection.insert(QStringLiteral("speedText"),
                               bitrateKbps > 0 ? QStringLiteral("%1 Mb/s").arg(bitrateKbps / 1000) : QStringLiteral("Unknown"));
}

void NetworkManagerBackend::selectWifiDevice(const QString& devicePath) {
    if (m_selectedWifiDevicePath == devicePath) return;
    m_selectedWifiDevicePath = devicePath;
    subscribeWirelessDevice(m_selectedWifiDevicePath);
    refreshAll();
}

bool NetworkManagerBackend::setWifiEnabled(bool enabled) {
    clearError();
    if (!m_available) {
        setError(QStringLiteral("NetworkManager service unavailable"));
        return false;
    }

    if (m_polkit != nullptr &&
        m_polkit->checkAction(QStringLiteral("org.freedesktop.NetworkManager.enable-disable-wifi")) ==
            PolkitHelper::AuthResult::Denied) {
        setError(QStringLiteral("Authorization denied by Polkit policy for Wi-Fi radio control"));
        return false;
    }

    QDBusInterface props(kNmService, kNmPath, kPropsIface, m_bus);
    const QDBusMessage reply = props.call(QStringLiteral("Set"),
                                          kNmIface,
                                          QStringLiteral("WirelessEnabled"),
                                          QVariant::fromValue(QDBusVariant(enabled)));
    if (reply.type() == QDBusMessage::ErrorMessage) {
        setError(QStringLiteral("Failed to toggle Wi-Fi: %1").arg(reply.errorMessage()));
        return false;
    }
    setActionStatus(enabled ? QStringLiteral("Wi-Fi enabled") : QStringLiteral("Wi-Fi disabled"));
    refreshAll();
    return true;
}

bool NetworkManagerBackend::requestScan() {
    clearError();
    if (!m_available || m_selectedWifiDevicePath.isEmpty()) {
        setError(QStringLiteral("No Wi-Fi adapter available to scan"));
        return false;
    }
    m_scanning = true;
    emit stateChanged();

    QDBusInterface wifiDev(kNmService, m_selectedWifiDevicePath, kNmWifiIface, m_bus);
    const QDBusReply<void> reply = wifiDev.call(QStringLiteral("RequestScan"), QVariantMap{});
    m_scanning = false;

    if (!reply.isValid()) {
        setError(QStringLiteral("Wi-Fi scan failed: %1").arg(reply.error().message()));
        emit stateChanged();
        return false;
    }

    setActionStatus(QStringLiteral("Wi-Fi scan completed"));
    refreshAll();
    return true;
}

bool NetworkManagerBackend::connectToNetwork(const QString& ssid,
                                             const QString& apObjectPath,
                                             const QString& connectionPath,
                                             const QString& securityType,
                                             const QString& password) {
    clearError();
    if (!m_available || m_selectedWifiDevicePath.isEmpty()) {
        setError(QStringLiteral("No Wi-Fi adapter available"));
        return false;
    }

    if (securityType == QLatin1String("Enterprise") && !validObjectPath(connectionPath)) {
        setError(QStringLiteral("802.1X Enterprise provisioning requires importing a certificate/profile in an existing NetworkManager profile"));
        return false;
    }

    if (m_polkit != nullptr &&
        m_polkit->checkAction(QStringLiteral("org.freedesktop.NetworkManager.network-control")) ==
            PolkitHelper::AuthResult::Denied) {
        setError(QStringLiteral("Authorization denied by Polkit policy for network connection"));
        return false;
    }

    QDBusInterface nm(kNmService, kNmPath, kNmIface, m_bus);
    m_connecting = true;
    emit stateChanged();

    // Reuse saved profile when available and no new passphrase override was given
    if (validObjectPath(connectionPath) && password.isEmpty()) {
        const QString specificObj = validObjectPath(apObjectPath) ? apObjectPath : QStringLiteral("/");
        const QDBusReply<QDBusObjectPath> actReply = nm.call(
            QStringLiteral("ActivateConnection"),
            QVariant::fromValue(QDBusObjectPath(connectionPath)),
            QVariant::fromValue(QDBusObjectPath(m_selectedWifiDevicePath)),
            QVariant::fromValue(QDBusObjectPath(specificObj)));
        if (!actReply.isValid()) {
            m_connecting = false;
            setError(QStringLiteral("Failed to activate '%1': %2").arg(ssid, actReply.error().message()));
            emit stateChanged();
            return false;
        }
        setActionStatus(QStringLiteral("Connecting to %1...").arg(ssid));
        refreshAll();
        return true;
    }

    // Build standard NetworkManager 802-11-wireless connection settings map (passphrase never persisted to Nova config)
    NMSettingsMap cfg;
    QVariantMap conn;
    conn.insert(QStringLiteral("id"), ssid);
    conn.insert(QStringLiteral("uuid"), QUuid::createUuid().toString(QUuid::WithoutBraces));
    conn.insert(QStringLiteral("type"), QStringLiteral("802-11-wireless"));
    conn.insert(QStringLiteral("autoconnect"), true);
    cfg.insert(QStringLiteral("connection"), conn);

    QVariantMap wireless;
    wireless.insert(QStringLiteral("ssid"), ssid.toUtf8());
    wireless.insert(QStringLiteral("mode"), QStringLiteral("infrastructure"));
    cfg.insert(QStringLiteral("802-11-wireless"), wireless);

    if (securityType != QLatin1String("Open")) {
        if (password.isEmpty()) {
            m_connecting = false;
            setError(QStringLiteral("Password is required for secured network '%1'").arg(ssid));
            emit stateChanged();
            return false;
        }
        QVariantMap wsec;
        wsec.insert(QStringLiteral("key-mgmt"),
                    securityType.contains(QStringLiteral("WPA3")) ? QStringLiteral("sae")
                                                                  : QStringLiteral("wpa-psk"));
        wsec.insert(QStringLiteral("psk"), password);
        wsec.insert(QStringLiteral("psk-flags"), static_cast<uint>(0));
        cfg.insert(QStringLiteral("802-11-wireless-security"), wsec);
    }

    const QString specificObj = validObjectPath(apObjectPath) ? apObjectPath : QStringLiteral("/");
    const QDBusMessage reply = nm.call(
        QStringLiteral("AddAndActivateConnection"),
        QVariant::fromValue(cfg),
        QVariant::fromValue(QDBusObjectPath(m_selectedWifiDevicePath)),
        QVariant::fromValue(QDBusObjectPath(specificObj)));

    if (reply.type() == QDBusMessage::ErrorMessage) {
        m_connecting = false;
        setError(QStringLiteral("Connection to '%1' failed: %2").arg(ssid, reply.errorMessage()));
        emit stateChanged();
        return false;
    }

    setActionStatus(QStringLiteral("Connected to %1").arg(ssid));
    refreshAll();
    return true;
}

bool NetworkManagerBackend::connectHiddenNetwork(const QString& ssid,
                                                 const QString& securityType,
                                                 const QString& password) {
    clearError();
    if (ssid.trimmed().isEmpty()) {
        setError(QStringLiteral("Hidden network SSID cannot be empty"));
        return false;
    }
    if (!m_available || m_selectedWifiDevicePath.isEmpty()) {
        setError(QStringLiteral("No Wi-Fi adapter available"));
        return false;
    }
    if (m_polkit != nullptr &&
        m_polkit->checkAction(QStringLiteral("org.freedesktop.NetworkManager.network-control")) ==
            PolkitHelper::AuthResult::Denied) {
        setError(QStringLiteral("Authorization denied by Polkit policy for network connection"));
        return false;
    }

    NMSettingsMap cfg;
    QVariantMap conn;
    conn.insert(QStringLiteral("id"), ssid.trimmed());
    conn.insert(QStringLiteral("uuid"), QUuid::createUuid().toString(QUuid::WithoutBraces));
    conn.insert(QStringLiteral("type"), QStringLiteral("802-11-wireless"));
    conn.insert(QStringLiteral("autoconnect"), true);
    cfg.insert(QStringLiteral("connection"), conn);

    QVariantMap wireless;
    wireless.insert(QStringLiteral("ssid"), ssid.trimmed().toUtf8());
    wireless.insert(QStringLiteral("mode"), QStringLiteral("infrastructure"));
    wireless.insert(QStringLiteral("hidden"), true);
    cfg.insert(QStringLiteral("802-11-wireless"), wireless);

    if (securityType != QLatin1String("Open")) {
        if (password.isEmpty()) {
            setError(QStringLiteral("Password required for secured hidden network"));
            return false;
        }
        QVariantMap wsec;
        wsec.insert(QStringLiteral("key-mgmt"),
                    securityType.contains(QStringLiteral("WPA3")) ? QStringLiteral("sae")
                                                                  : QStringLiteral("wpa-psk"));
        wsec.insert(QStringLiteral("psk"), password);
        cfg.insert(QStringLiteral("802-11-wireless-security"), wsec);
    }

    QDBusInterface nm(kNmService, kNmPath, kNmIface, m_bus);
    const QDBusMessage reply = nm.call(
        QStringLiteral("AddAndActivateConnection"),
        QVariant::fromValue(cfg),
        QVariant::fromValue(QDBusObjectPath(m_selectedWifiDevicePath)),
        QVariant::fromValue(QDBusObjectPath(QStringLiteral("/"))));

    if (reply.type() == QDBusMessage::ErrorMessage) {
        setError(QStringLiteral("Hidden network connection failed: %1").arg(reply.errorMessage()));
        return false;
    }

    setActionStatus(QStringLiteral("Joining hidden network '%1'").arg(ssid.trimmed()));
    refreshAll();
    return true;
}

bool NetworkManagerBackend::disconnectCurrent() {
    clearError();
    const QString activePath = m_currentConnection.value(QStringLiteral("activeConnectionPath")).toString();
    if (!validObjectPath(activePath)) {
        setError(QStringLiteral("No active Wi-Fi connection to disconnect"));
        return false;
    }
    if (m_polkit != nullptr &&
        m_polkit->checkAction(QStringLiteral("org.freedesktop.NetworkManager.network-control")) ==
            PolkitHelper::AuthResult::Denied) {
        setError(QStringLiteral("Authorization denied by Polkit policy"));
        return false;
    }
    QDBusInterface nm(kNmService, kNmPath, kNmIface, m_bus);
    const QDBusReply<void> reply = nm.call(
        QStringLiteral("DeactivateConnection"),
        QVariant::fromValue(QDBusObjectPath(activePath)));
    if (!reply.isValid()) {
        setError(QStringLiteral("Failed to disconnect: %1").arg(reply.error().message()));
        return false;
    }
    setActionStatus(QStringLiteral("Disconnected"));
    refreshAll();
    return true;
}

bool NetworkManagerBackend::reconnectConnection(const QString& connectionPath) {
    return connectToNetwork(QStringLiteral("Saved Network"), QString(), connectionPath, QString());
}

bool NetworkManagerBackend::forgetConnection(const QString& connectionPath) {
    clearError();
    if (!validObjectPath(connectionPath)) return false;

    if (m_polkit != nullptr &&
        m_polkit->checkAction(QStringLiteral("org.freedesktop.NetworkManager.settings.modify.system")) ==
            PolkitHelper::AuthResult::Denied) {
        setError(QStringLiteral("Authorization denied by Polkit policy"));
        return false;
    }

    QDBusInterface connIface(kNmService, connectionPath, kNmConnIface, m_bus);
    const QDBusReply<void> reply = connIface.call(QStringLiteral("Delete"));
    if (!reply.isValid()) {
        setError(QStringLiteral("Failed to forget network: %1").arg(reply.error().message()));
        return false;
    }
    setActionStatus(QStringLiteral("Saved network removed"));
    refreshAll();
    return true;
}

bool NetworkManagerBackend::setAutoConnect(const QString& connectionPath, bool autoConnect) {
    clearError();
    if (!validObjectPath(connectionPath)) return false;

    if (m_polkit != nullptr &&
        m_polkit->checkAction(QStringLiteral("org.freedesktop.NetworkManager.settings.modify.system")) ==
            PolkitHelper::AuthResult::Denied) {
        setError(QStringLiteral("Authorization denied by Polkit policy"));
        return false;
    }

    QDBusInterface connIface(kNmService, connectionPath, kNmConnIface, m_bus);
    const QDBusMessage msg = connIface.call(QStringLiteral("GetSettings"));
    if (msg.type() == QDBusMessage::ErrorMessage || msg.arguments().isEmpty()) {
        setError(QStringLiteral("Unable to read network profile settings"));
        return false;
    }

    NMSettingsMap cfg = decodeSettingsMap(msg.arguments().constFirst());
    QVariantMap conn = cfg.value(QStringLiteral("connection"));
    conn.insert(QStringLiteral("autoconnect"), autoConnect);
    cfg.insert(QStringLiteral("connection"), conn);

    const QDBusReply<void> reply = connIface.call(QStringLiteral("Update"), QVariant::fromValue(cfg));
    if (!reply.isValid()) {
        setError(QStringLiteral("Failed to update auto-connect preference: %1").arg(reply.error().message()));
        return false;
    }

    setActionStatus(autoConnect ? QStringLiteral("Auto-join enabled") : QStringLiteral("Auto-join disabled"));
    refreshAll();
    return true;
}

void NetworkManagerBackend::handleAgentGetSecrets(const NMSettingsMap& connection,
                                                  const QDBusObjectPath& connectionPath,
                                                  const QString& settingName,
                                                  const QDBusMessage& message) {
    if (m_hasPendingSecret) {
        respondSecretPrompt(QString(), false);
    }

    const QVariantMap connSec = connection.value(QStringLiteral("connection"));
    const QVariantMap wifiSec = connection.value(QStringLiteral("802-11-wireless"));
    QString ssid = QString::fromUtf8(wifiSec.value(QStringLiteral("ssid")).toByteArray());
    if (ssid.isEmpty()) ssid = connSec.value(QStringLiteral("id")).toString();

    m_hasPendingSecret = true;
    m_pendingSecretSsid = ssid;
    m_pendingSecretSetting = settingName;
    m_pendingSecretConnPath = connectionPath;
    m_pendingSecretReply = message;
    emit secretPromptChanged();
}

void NetworkManagerBackend::handleAgentCancelSecrets(const QDBusObjectPath& connectionPath,
                                                     const QString& settingName) {
    Q_UNUSED(settingName);
    if (m_hasPendingSecret && m_pendingSecretConnPath == connectionPath) {
        respondSecretPrompt(QString(), false);
    }
}

void NetworkManagerBackend::respondSecretPrompt(const QString& password, bool accepted) {
    if (!m_hasPendingSecret) return;

    QDBusMessage reply;
    if (accepted && !password.isEmpty()) {
        NMSettingsMap secrets;
        QVariantMap sec;
        sec.insert(QStringLiteral("psk"), password);
        secrets.insert(m_pendingSecretSetting.isEmpty()
                           ? QStringLiteral("802-11-wireless-security")
                           : m_pendingSecretSetting,
                       sec);
        reply = m_pendingSecretReply.createReply(QVariant::fromValue(secrets));
    } else {
        reply = m_pendingSecretReply.createErrorReply(
            QStringLiteral("org.freedesktop.NetworkManager.SecretAgent.UserCanceled"),
            QStringLiteral("Secret entry canceled by user"));
    }

    m_bus.send(reply);
    m_hasPendingSecret = false;
    m_pendingSecretSsid.clear();
    m_pendingSecretSetting.clear();
    m_pendingSecretConnPath = QDBusObjectPath();
    m_pendingSecretReply = QDBusMessage();
    emit secretPromptChanged();
}

void NetworkManagerBackend::onServiceRegistered(const QString&) {
    setupServiceSubscriptions();
    clearError();
    refreshAll();
}

void NetworkManagerBackend::onServiceUnregistered(const QString&) {
    m_available = false;
    m_secretAgentRegistered = false;
    m_serviceStatus = QStringLiteral("NetworkManager service stopped or restarted");
    m_wifiDevices.clear();
    m_otherDevices.clear();
    m_networks.clear();
    m_currentConnection.clear();
    emit stateChanged();
}

void NetworkManagerBackend::onNmPropertiesChanged(const QString&, const QVariantMap&, const QStringList&) {
    refreshAll();
}

void NetworkManagerBackend::onDeviceAdded(const QDBusObjectPath&) {
    refreshAll();
}

void NetworkManagerBackend::onDeviceRemoved(const QDBusObjectPath&) {
    refreshAll();
}

void NetworkManagerBackend::onWifiDeviceSignal() {
    refreshAll();
}

void NetworkManagerBackend::onDeviceStateChanged(uint newState, uint, uint reason) {
    if (newState == 120u) {
        const QString msg = deviceReasonMessage(reason);
        setError(msg.isEmpty() ? QStringLiteral("Wi-Fi connection failed (reason %1)").arg(reason) : msg);
    } else if (newState == 100u) {
        clearError();
    }
    refreshAll();
}

void NetworkManagerBackend::onConnectionsChanged() {
    refreshAll();
}

}  // namespace nova::settings
