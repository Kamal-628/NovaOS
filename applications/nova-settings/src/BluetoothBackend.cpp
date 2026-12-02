#include "BluetoothBackend.h"

#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QMap>

#include <algorithm>

using BluezInterfaceMap = QMap<QString, QVariantMap>;
using BluezManagedObjects = QMap<QDBusObjectPath, BluezInterfaceMap>;

Q_DECLARE_METATYPE(BluezInterfaceMap)
Q_DECLARE_METATYPE(BluezManagedObjects)

namespace nova::settings {

namespace {

const QString kBluezService = QStringLiteral("org.bluez");
const QString kBluezRootPath = QStringLiteral("/");
const QString kBluezMgrPath = QStringLiteral("/org/bluez");
const QString kObjMgrIface = QStringLiteral("org.freedesktop.DBus.ObjectManager");
const QString kPropsIface = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kAdapterIface = QStringLiteral("org.bluez.Adapter1");
const QString kDeviceIface = QStringLiteral("org.bluez.Device1");
const QString kBatteryIface = QStringLiteral("org.bluez.Battery1");
const QString kAgentMgrIface = QStringLiteral("org.bluez.AgentManager1");
const QString kAgentPath = QStringLiteral("/org/novaos/BluetoothAgent");

void ensureBluezMetaTypes() {
    static const bool registered = []() {
        qDBusRegisterMetaType<BluezInterfaceMap>();
        qDBusRegisterMetaType<BluezManagedObjects>();
        return true;
    }();
    Q_UNUSED(registered);
}

QString categoryLabel(const QString& iconName) {
    if (iconName.contains(QLatin1String("audio")) ||
        iconName.contains(QLatin1String("headset")) ||
        iconName.contains(QLatin1String("headphone"))) {
        return QStringLiteral("Audio");
    }
    if (iconName.contains(QLatin1String("keyboard"))) return QStringLiteral("Keyboard");
    if (iconName.contains(QLatin1String("mouse"))) return QStringLiteral("Mouse");
    if (iconName.contains(QLatin1String("phone"))) return QStringLiteral("Phone");
    if (iconName.contains(QLatin1String("computer"))) return QStringLiteral("Computer");
    if (iconName.contains(QLatin1String("gaming")) || iconName.contains(QLatin1String("joypad"))) {
        return QStringLiteral("Controller");
    }
    return QStringLiteral("Accessory");
}

QString iconGlyphForCategory(const QString& category) {
    if (category == QLatin1String("Audio")) return QStringLiteral("🎧");
    if (category == QLatin1String("Keyboard")) return QStringLiteral("⌨");
    if (category == QLatin1String("Mouse")) return QStringLiteral("🖱");
    if (category == QLatin1String("Phone")) return QStringLiteral("📱");
    if (category == QLatin1String("Computer")) return QStringLiteral("💻");
    if (category == QLatin1String("Controller")) return QStringLiteral("🎮");
    return QStringLiteral("ᛒ");
}

QString formatPasskey(uint passkey) {
    return QStringLiteral("%1").arg(passkey, 6, 10, QLatin1Char('0'));
}

}  // namespace

NovaBluezAgentAdaptor::NovaBluezAgentAdaptor(BluetoothBackend* parent)
    : QDBusAbstractAdaptor(parent), m_backend(parent) {}

void NovaBluezAgentAdaptor::Release() {
    if (m_backend != nullptr) {
        m_backend->onAgentCancelled();
    }
}

QString NovaBluezAgentAdaptor::RequestPinCode(const QDBusObjectPath& device, const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_backend != nullptr) {
        m_backend->onAgentConfirmation(device, QStringLiteral("pin"), QString(), message);
    }
    return {};
}

void NovaBluezAgentAdaptor::DisplayPinCode(const QDBusObjectPath& device, const QString& pincode) {
    Q_UNUSED(device);
    Q_UNUSED(pincode);
}

uint NovaBluezAgentAdaptor::RequestPasskey(const QDBusObjectPath& device, const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_backend != nullptr) {
        m_backend->onAgentConfirmation(device, QStringLiteral("passkey-input"), QString(), message);
    }
    return 0;
}

void NovaBluezAgentAdaptor::DisplayPasskey(const QDBusObjectPath& device, uint passkey, ushort entered) {
    Q_UNUSED(device);
    Q_UNUSED(passkey);
    Q_UNUSED(entered);
}

void NovaBluezAgentAdaptor::RequestConfirmation(const QDBusObjectPath& device,
                                                uint passkey,
                                                const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_backend != nullptr) {
        m_backend->onAgentConfirmation(device, QStringLiteral("confirm"), formatPasskey(passkey), message);
    }
}

void NovaBluezAgentAdaptor::RequestAuthorization(const QDBusObjectPath& device,
                                                 const QDBusMessage& message) {
    message.setDelayedReply(true);
    if (m_backend != nullptr) {
        m_backend->onAgentConfirmation(device, QStringLiteral("authorize"), QString(), message);
    }
}

void NovaBluezAgentAdaptor::AuthorizeService(const QDBusObjectPath& device,
                                             const QString& uuid,
                                             const QDBusMessage& message) {
    Q_UNUSED(uuid);
    message.setDelayedReply(true);
    if (m_backend != nullptr) {
        m_backend->onAgentConfirmation(device, QStringLiteral("authorize"), QString(), message);
    }
}

void NovaBluezAgentAdaptor::Cancel() {
    if (m_backend != nullptr) {
        m_backend->onAgentCancelled();
    }
}

BluetoothBackend::BluetoothBackend(const QDBusConnection& bus, QObject* parent)
    : QObject(parent),
      m_bus(bus),
      m_watcher(kBluezService, bus, QDBusServiceWatcher::WatchForOwnerChange) {
    ensureBluezMetaTypes();

    m_agentAdaptor = new NovaBluezAgentAdaptor(this);
    m_agentObjRegistered = m_bus.registerObject(kAgentPath, this, QDBusConnection::ExportAdaptors);

    connect(&m_watcher, &QDBusServiceWatcher::serviceRegistered,
            this, &BluetoothBackend::onServiceRegistered);
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered,
            this, &BluetoothBackend::onServiceUnregistered);

    setupServiceSubscriptions();
    refreshAll();
}

BluetoothBackend::~BluetoothBackend() {
    onAgentCancelled();
    if (m_available && m_agentRegistered && m_bus.isConnected()) {
        QDBusInterface mgr(kBluezService, kBluezMgrPath, kAgentMgrIface, m_bus);
        if (mgr.isValid()) {
            mgr.call(QDBus::NoBlock,
                     QStringLiteral("UnregisterAgent"),
                     QVariant::fromValue(QDBusObjectPath(kAgentPath)));
        }
    }
    if (m_agentObjRegistered) {
        m_bus.unregisterObject(kAgentPath);
    }
    teardownServiceSubscriptions();
}

QString BluetoothBackend::categoryForIcon(const QString& iconName) {
    return categoryLabel(iconName);
}

void BluetoothBackend::setError(const QString& err) {
    if (m_lastError != err) {
        m_lastError = err;
        emit errorChanged();
    }
}

void BluetoothBackend::clearError() {
    setError(QString());
}

void BluetoothBackend::setActionStatus(const QString& status) {
    if (m_actionStatus != status) {
        m_actionStatus = status;
        emit actionStatusChanged();
    }
}

void BluetoothBackend::setupServiceSubscriptions() {
    if (!m_bus.isConnected()) return;

    m_bus.connect(kBluezService, kBluezRootPath, kObjMgrIface, QStringLiteral("InterfacesAdded"),
                  this, SLOT(onBluezSignal()));
    m_bus.connect(kBluezService, kBluezRootPath, kObjMgrIface, QStringLiteral("InterfacesRemoved"),
                  this, SLOT(onBluezSignal()));
    m_bus.connect(kBluezService, QString(), kPropsIface, QStringLiteral("PropertiesChanged"),
                  this, SLOT(onPropertiesChanged(QString,QVariantMap,QStringList)));
}

void BluetoothBackend::teardownServiceSubscriptions() {
    if (!m_bus.isConnected()) return;

    m_bus.disconnect(kBluezService, kBluezRootPath, kObjMgrIface, QStringLiteral("InterfacesAdded"),
                     this, SLOT(onBluezSignal()));
    m_bus.disconnect(kBluezService, kBluezRootPath, kObjMgrIface, QStringLiteral("InterfacesRemoved"),
                     this, SLOT(onBluezSignal()));
    m_bus.disconnect(kBluezService, QString(), kPropsIface, QStringLiteral("PropertiesChanged"),
                     this, SLOT(onPropertiesChanged(QString,QVariantMap,QStringList)));
}

void BluetoothBackend::registerAgent() {
    m_agentRegistered = false;
    if (!m_agentObjRegistered || !m_available || !m_bus.isConnected()) return;

    QDBusInterface mgr(kBluezService, kBluezMgrPath, kAgentMgrIface, m_bus);
    if (!mgr.isValid()) return;

    const QDBusReply<void> reg = mgr.call(QStringLiteral("RegisterAgent"),
                                          QVariant::fromValue(QDBusObjectPath(kAgentPath)),
                                          QStringLiteral("KeyboardDisplay"));
    if (reg.isValid() || reg.error().name() == QLatin1String("org.bluez.Error.AlreadyExists")) {
        mgr.call(QStringLiteral("RequestDefaultAgent"), QVariant::fromValue(QDBusObjectPath(kAgentPath)));
        m_agentRegistered = true;
    }
}

void BluetoothBackend::refreshAll() {
    const bool registered = m_bus.isConnected() && m_bus.interface() != nullptr &&
                            m_bus.interface()->isServiceRegistered(kBluezService).value();

    m_adapters.clear();
    m_connectedDevices.clear();
    m_pairedDevices.clear();
    m_nearbyDevices.clear();

    if (!registered) {
        m_available = false;
        m_powered = false;
        m_discovering = false;
        m_agentRegistered = false;
        m_selectedDevice.clear();
        m_serviceStatus = QStringLiteral("BlueZ service (org.bluez) unavailable in this environment");
        emit stateChanged();
        emit selectedDeviceChanged();
        return;
    }

    m_available = true;
    registerAgent();

    QDBusInterface objMgr(kBluezService, kBluezRootPath, kObjMgrIface, m_bus);
    const QDBusReply<BluezManagedObjects> reply = objMgr.call(QStringLiteral("GetManagedObjects"));
    if (!reply.isValid()) {
        m_serviceStatus = QStringLiteral("BlueZ active · failed to enumerate adapters: %1").arg(reply.error().message());
        emit stateChanged();
        return;
    }

    const BluezManagedObjects objects = reply.value();
    bool selectedAdapterStillExists = false;

    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const QString path = it.key().path();
        const BluezInterfaceMap& ifaces = it.value();
        if (!ifaces.contains(kAdapterIface)) continue;

        const QVariantMap& a = ifaces.value(kAdapterIface);
        QVariantMap row;
        row.insert(QStringLiteral("objectPath"), path);
        row.insert(QStringLiteral("name"), path.section(QLatin1Char('/'), -1));
        row.insert(QStringLiteral("alias"), a.value(QStringLiteral("Alias"), a.value(QStringLiteral("Name"))).toString());
        row.insert(QStringLiteral("address"), a.value(QStringLiteral("Address")).toString());
        row.insert(QStringLiteral("powered"), a.value(QStringLiteral("Powered")).toBool());
        row.insert(QStringLiteral("discovering"), a.value(QStringLiteral("Discovering")).toBool());
        m_adapters.push_back(row);
        if (path == m_selectedAdapterPath) selectedAdapterStillExists = true;
    }

    if (!selectedAdapterStillExists) {
        m_selectedAdapterPath = m_adapters.isEmpty()
                                    ? QString()
                                    : m_adapters.first().toMap().value(QStringLiteral("objectPath")).toString();
    }

    m_powered = false;
    m_discovering = false;
    QString adapterLabel;
    for (const QVariant& aVar : m_adapters) {
        const QVariantMap a = aVar.toMap();
        if (a.value(QStringLiteral("objectPath")).toString() == m_selectedAdapterPath) {
            m_powered = a.value(QStringLiteral("powered")).toBool();
            m_discovering = a.value(QStringLiteral("discovering")).toBool();
            adapterLabel = a.value(QStringLiteral("name")).toString();
            break;
        }
    }

    m_selectedDevice.clear();
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const QString path = it.key().path();
        const BluezInterfaceMap& ifaces = it.value();
        if (!ifaces.contains(kDeviceIface)) continue;

        const QVariantMap& d = ifaces.value(kDeviceIface);
        const QString adapterPath = d.value(QStringLiteral("Adapter")).value<QDBusObjectPath>().path();
        if (!m_selectedAdapterPath.isEmpty() && !adapterPath.isEmpty() && adapterPath != m_selectedAdapterPath) {
            continue;
        }

        const QString addr = d.value(QStringLiteral("Address")).toString();
        QString name = d.value(QStringLiteral("Alias")).toString();
        if (name.isEmpty()) name = d.value(QStringLiteral("Name")).toString();
        if (name.isEmpty()) name = addr;

        const QString icon = d.value(QStringLiteral("Icon")).toString();
        const QString category = categoryLabel(icon);
        const bool paired = d.value(QStringLiteral("Paired")).toBool();
        const bool trusted = d.value(QStringLiteral("Trusted")).toBool();
        const bool connected = d.value(QStringLiteral("Connected")).toBool();
        const bool hasRssi = d.contains(QStringLiteral("RSSI"));
        const int rssi = hasRssi ? d.value(QStringLiteral("RSSI")).toInt() : 0;

        int battery = -1;
        if (ifaces.contains(kBatteryIface)) {
            battery = ifaces.value(kBatteryIface).value(QStringLiteral("Percentage"), -1).toInt();
        }

        QVariantMap dev;
        dev.insert(QStringLiteral("objectPath"), path);
        dev.insert(QStringLiteral("adapterPath"), adapterPath);
        dev.insert(QStringLiteral("address"), addr);
        dev.insert(QStringLiteral("name"), name);
        dev.insert(QStringLiteral("category"), category);
        dev.insert(QStringLiteral("glyph"), iconGlyphForCategory(category));
        dev.insert(QStringLiteral("paired"), paired);
        dev.insert(QStringLiteral("trusted"), trusted);
        dev.insert(QStringLiteral("connected"), connected);
        dev.insert(QStringLiteral("hasRssi"), hasRssi);
        dev.insert(QStringLiteral("rssi"), rssi);
        dev.insert(QStringLiteral("batteryPercent"), battery);
        dev.insert(QStringLiteral("uuids"), d.value(QStringLiteral("UUIDs")).toStringList());

        if (connected) {
            m_connectedDevices.push_back(dev);
        } else if (paired) {
            m_pairedDevices.push_back(dev);
        } else {
            m_nearbyDevices.push_back(dev);
        }

        if (path == m_selectedDevicePath) {
            m_selectedDevice = dev;
        }
    }

    if (m_adapters.isEmpty()) {
        m_serviceStatus = QStringLiteral("BlueZ active · no Bluetooth controller detected");
    } else if (!m_powered) {
        m_serviceStatus = QStringLiteral("Adapter %1 powered off").arg(adapterLabel);
    } else {
        m_serviceStatus = m_discovering
                              ? QStringLiteral("Adapter %1 discovering nearby devices...").arg(adapterLabel)
                              : QStringLiteral("Adapter %1 ready (%2 connected, %3 paired)")
                                    .arg(adapterLabel)
                                    .arg(m_connectedDevices.size())
                                    .arg(m_pairedDevices.size());
    }

    emit stateChanged();
    emit selectedDeviceChanged();
}

void BluetoothBackend::selectAdapter(const QString& adapterPath) {
    if (m_selectedAdapterPath == adapterPath) return;
    m_selectedAdapterPath = adapterPath;
    refreshAll();
}

bool BluetoothBackend::setPowered(bool powered) {
    clearError();
    if (!m_available || m_selectedAdapterPath.isEmpty()) {
        setError(QStringLiteral("No Bluetooth adapter available"));
        return false;
    }

    QDBusInterface props(kBluezService, m_selectedAdapterPath, kPropsIface, m_bus);
    const QDBusMessage reply = props.call(QStringLiteral("Set"),
                                          kAdapterIface,
                                          QStringLiteral("Powered"),
                                          QVariant::fromValue(QDBusVariant(powered)));
    if (reply.type() == QDBusMessage::ErrorMessage) {
        setError(QStringLiteral("Failed to toggle Bluetooth power: %1").arg(reply.errorMessage()));
        return false;
    }
    setActionStatus(powered ? QStringLiteral("Bluetooth enabled") : QStringLiteral("Bluetooth disabled"));
    refreshAll();
    return true;
}

bool BluetoothBackend::startDiscovery() {
    clearError();
    if (!m_available || m_selectedAdapterPath.isEmpty()) {
        setError(QStringLiteral("No Bluetooth adapter available"));
        return false;
    }
    if (!m_powered) {
        setError(QStringLiteral("Turn Bluetooth on before scanning for devices"));
        return false;
    }

    QDBusInterface adapter(kBluezService, m_selectedAdapterPath, kAdapterIface, m_bus);
    const QDBusReply<void> reply = adapter.call(QStringLiteral("StartDiscovery"));
    if (!reply.isValid()) {
        setError(QStringLiteral("Bluetooth scan failed: %1").arg(reply.error().message()));
        return false;
    }
    setActionStatus(QStringLiteral("Scanning for Bluetooth devices..."));
    refreshAll();
    return true;
}

bool BluetoothBackend::stopDiscovery() {
    clearError();
    if (!m_available || m_selectedAdapterPath.isEmpty()) return false;

    QDBusInterface adapter(kBluezService, m_selectedAdapterPath, kAdapterIface, m_bus);
    const QDBusReply<void> reply = adapter.call(QStringLiteral("StopDiscovery"));
    if (!reply.isValid()) {
        setError(QStringLiteral("Failed to stop discovery: %1").arg(reply.error().message()));
        return false;
    }
    setActionStatus(QStringLiteral("Discovery stopped"));
    refreshAll();
    return true;
}

bool BluetoothBackend::pairDevice(const QString& devicePath) {
    clearError();
    if (!m_available || devicePath.isEmpty()) return false;
    if (!m_powered) {
        setError(QStringLiteral("Turn Bluetooth on before pairing devices"));
        return false;
    }

    const QString devName = resolveDeviceName(devicePath);
    QDBusInterface dev(kBluezService, devicePath, kDeviceIface, m_bus);
    if (!dev.isValid()) {
        setError(QStringLiteral("Bluetooth device unavailable"));
        return false;
    }

    // Async call keeps the Qt event loop live so org.bluez.Agent1 passkey prompts can be answered.
    const QDBusPendingCall pending = dev.asyncCall(QStringLiteral("Pair"));
    auto* watcher = new QDBusPendingCallWatcher(pending, this);
    setActionStatus(QStringLiteral("Pairing with %1...").arg(devName));

    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, devicePath, devName]() {
        if (watcher->isError()) {
            setError(QStringLiteral("Pairing failed: %1").arg(watcher->error().message()));
        } else {
            QDBusInterface props(kBluezService, devicePath, kPropsIface, m_bus);
            props.asyncCall(QStringLiteral("Set"),
                            kDeviceIface,
                            QStringLiteral("Trusted"),
                            QVariant::fromValue(QDBusVariant(true)));
            setActionStatus(QStringLiteral("Paired with %1").arg(devName));
        }
        refreshAll();
        watcher->deleteLater();
    });

    return true;
}

bool BluetoothBackend::connectDevice(const QString& devicePath) {
    clearError();
    if (!m_available || devicePath.isEmpty()) return false;

    QDBusInterface dev(kBluezService, devicePath, kDeviceIface, m_bus);
    const QDBusReply<void> reply = dev.call(QStringLiteral("Connect"));
    if (!reply.isValid()) {
        setError(QStringLiteral("Failed to connect to %1: %2")
                     .arg(resolveDeviceName(devicePath), reply.error().message()));
        return false;
    }
    setActionStatus(QStringLiteral("Connected to %1").arg(resolveDeviceName(devicePath)));
    refreshAll();
    return true;
}

bool BluetoothBackend::disconnectDevice(const QString& devicePath) {
    clearError();
    if (!m_available || devicePath.isEmpty()) return false;

    QDBusInterface dev(kBluezService, devicePath, kDeviceIface, m_bus);
    const QDBusReply<void> reply = dev.call(QStringLiteral("Disconnect"));
    if (!reply.isValid()) {
        setError(QStringLiteral("Failed to disconnect %1: %2")
                     .arg(resolveDeviceName(devicePath), reply.error().message()));
        return false;
    }
    setActionStatus(QStringLiteral("Disconnected %1").arg(resolveDeviceName(devicePath)));
    refreshAll();
    return true;
}

bool BluetoothBackend::removeDevice(const QString& devicePath) {
    clearError();
    if (!m_available || m_selectedAdapterPath.isEmpty() || devicePath.isEmpty()) return false;

    const QString name = resolveDeviceName(devicePath);
    QDBusInterface adapter(kBluezService, m_selectedAdapterPath, kAdapterIface, m_bus);
    const QDBusReply<void> reply = adapter.call(QStringLiteral("RemoveDevice"),
                                                QVariant::fromValue(QDBusObjectPath(devicePath)));
    if (!reply.isValid()) {
        setError(QStringLiteral("Failed to forget %1: %2").arg(name, reply.error().message()));
        return false;
    }
    if (m_selectedDevicePath == devicePath) {
        m_selectedDevicePath.clear();
    }
    setActionStatus(QStringLiteral("Removed %1").arg(name));
    refreshAll();
    return true;
}

void BluetoothBackend::inspectDevice(const QString& devicePath) {
    m_selectedDevicePath = devicePath;
    refreshAll();
}

QString BluetoothBackend::resolveDeviceName(const QString& devicePath) const {
    const auto search = [&](const QVariantList& list) -> QString {
        for (const QVariant& v : list) {
            const QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("objectPath")).toString() == devicePath) {
                return m.value(QStringLiteral("name")).toString();
            }
        }
        return {};
    };
    if (QString n = search(m_connectedDevices); !n.isEmpty()) return n;
    if (QString n = search(m_pairedDevices); !n.isEmpty()) return n;
    if (QString n = search(m_nearbyDevices); !n.isEmpty()) return n;
    return devicePath.section(QLatin1Char('/'), -1);
}

void BluetoothBackend::onAgentConfirmation(const QDBusObjectPath& device,
                                             const QString& mode,
                                             const QString& passkeyDisplay,
                                             const QDBusMessage& message) {
    if (m_pairingPromptVisible) {
        respondPairingPrompt(false);
    }

    m_pairingPromptVisible = true;
    m_pairingMode = mode;
    m_pairingDeviceName = resolveDeviceName(device.path());
    m_pairingPasskey = passkeyDisplay;
    m_pendingAgentReply = message;
    emit pairingPromptChanged();
}

void BluetoothBackend::onAgentCancelled() {
    if (!m_pairingPromptVisible) return;
    respondPairingPrompt(false);
}

void BluetoothBackend::respondPairingPrompt(bool accepted, const QString& pinText) {
    if (!m_pairingPromptVisible) return;

    QDBusMessage reply;
    if (!accepted) {
        reply = m_pendingAgentReply.createErrorReply(
            QStringLiteral("org.bluez.Error.Rejected"),
            QStringLiteral("Pairing rejected by user"));
    } else if (m_pairingMode == QLatin1String("pin")) {
        reply = m_pendingAgentReply.createReply(pinText);
    } else if (m_pairingMode == QLatin1String("passkey-input")) {
        bool ok = false;
        const uint pk = pinText.toUInt(&ok);
        reply = ok ? m_pendingAgentReply.createReply(pk)
                   : m_pendingAgentReply.createErrorReply(
                         QStringLiteral("org.bluez.Error.Rejected"),
                         QStringLiteral("Invalid numeric passkey"));
    } else {
        reply = m_pendingAgentReply.createReply();
    }

    m_bus.send(reply);
    m_pairingPromptVisible = false;
    m_pairingMode.clear();
    m_pairingDeviceName.clear();
    m_pairingPasskey.clear();
    m_pendingAgentReply = QDBusMessage();
    emit pairingPromptChanged();
}

void BluetoothBackend::onServiceRegistered(const QString&) {
    setupServiceSubscriptions();
    clearError();
    refreshAll();
}

void BluetoothBackend::onServiceUnregistered(const QString&) {
    m_available = false;
    m_powered = false;
    m_discovering = false;
    m_agentRegistered = false;
    m_adapters.clear();
    m_connectedDevices.clear();
    m_pairedDevices.clear();
    m_nearbyDevices.clear();
    m_serviceStatus = QStringLiteral("BlueZ service stopped or restarted");
    emit stateChanged();
}

void BluetoothBackend::onBluezSignal() {
    refreshAll();
}

void BluetoothBackend::onPropertiesChanged(const QString&, const QVariantMap&, const QStringList&) {
    refreshAll();
}

}  // namespace nova::settings
