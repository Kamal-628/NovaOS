#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace nova::settings {

class BluetoothBackend;

/**
 * @brief D-Bus `org.bluez.Agent1` pairing agent supporting KeyboardDisplay PIN/passkey
 *        confirmations and service authorization without persisting raw keys on disk.
 */
class NovaBluezAgentAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")

public:
    explicit NovaBluezAgentAdaptor(BluetoothBackend* parent);

public slots:
    void Release();
    QString RequestPinCode(const QDBusObjectPath& device, const QDBusMessage& message);
    void DisplayPinCode(const QDBusObjectPath& device, const QString& pincode);
    uint RequestPasskey(const QDBusObjectPath& device, const QDBusMessage& message);
    void DisplayPasskey(const QDBusObjectPath& device, uint passkey, ushort entered);
    void RequestConfirmation(const QDBusObjectPath& device, uint passkey, const QDBusMessage& message);
    void RequestAuthorization(const QDBusObjectPath& device, const QDBusMessage& message);
    void AuthorizeService(const QDBusObjectPath& device, const QString& uuid, const QDBusMessage& message);
    void Cancel();

private:
    BluetoothBackend* m_backend = nullptr;
};

/**
 * @brief Real `org.bluez` D-Bus backend using ObjectManager, Adapter1, Device1, Battery1,
 *        and Agent1 (`KeyboardDisplay`) with multi-adapter support and live signal updates.
 */
class BluetoothBackend : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool available READ isAvailable NOTIFY stateChanged)
    Q_PROPERTY(bool powered READ isPowered NOTIFY stateChanged)
    Q_PROPERTY(bool discovering READ isDiscovering NOTIFY stateChanged)
    Q_PROPERTY(bool agentRegistered READ isAgentRegistered NOTIFY stateChanged)
    Q_PROPERTY(QString serviceStatus READ serviceStatus NOTIFY stateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(QString actionStatus READ actionStatus NOTIFY actionStatusChanged)
    Q_PROPERTY(QString selectedAdapterPath READ selectedAdapterPath WRITE selectAdapter NOTIFY stateChanged)

    Q_PROPERTY(QVariantList adapters READ adapters NOTIFY stateChanged)
    Q_PROPERTY(QVariantList connectedDevices READ connectedDevices NOTIFY stateChanged)
    Q_PROPERTY(QVariantList pairedDevices READ pairedDevices NOTIFY stateChanged)
    Q_PROPERTY(QVariantList nearbyDevices READ nearbyDevices NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap selectedDevice READ selectedDevice NOTIFY selectedDeviceChanged)

    Q_PROPERTY(bool pairingPromptVisible READ isPairingPromptVisible NOTIFY pairingPromptChanged)
    Q_PROPERTY(QString pairingMode READ pairingMode NOTIFY pairingPromptChanged)
    Q_PROPERTY(QString pairingDeviceName READ pairingDeviceName NOTIFY pairingPromptChanged)
    Q_PROPERTY(QString pairingPasskey READ pairingPasskey NOTIFY pairingPromptChanged)

public:
    explicit BluetoothBackend(const QDBusConnection& bus = QDBusConnection::systemBus(),
                              QObject* parent = nullptr);
    ~BluetoothBackend() override;

    bool isAvailable() const noexcept { return m_available; }
    bool isPowered() const noexcept { return m_powered; }
    bool isDiscovering() const noexcept { return m_discovering; }
    bool isAgentRegistered() const noexcept { return m_agentRegistered; }

    QString serviceStatus() const noexcept { return m_serviceStatus; }
    QString lastError() const noexcept { return m_lastError; }
    QString actionStatus() const noexcept { return m_actionStatus; }
    QString selectedAdapterPath() const noexcept { return m_selectedAdapterPath; }

    QVariantList adapters() const noexcept { return m_adapters; }
    QVariantList connectedDevices() const noexcept { return m_connectedDevices; }
    QVariantList pairedDevices() const noexcept { return m_pairedDevices; }
    QVariantList nearbyDevices() const noexcept { return m_nearbyDevices; }
    QVariantMap selectedDevice() const noexcept { return m_selectedDevice; }

    bool isPairingPromptVisible() const noexcept { return m_pairingPromptVisible; }
    QString pairingMode() const noexcept { return m_pairingMode; }
    QString pairingDeviceName() const noexcept { return m_pairingDeviceName; }
    QString pairingPasskey() const noexcept { return m_pairingPasskey; }

    Q_INVOKABLE void refreshAll();
    Q_INVOKABLE void selectAdapter(const QString& adapterPath);
    Q_INVOKABLE bool setPowered(bool powered);
    Q_INVOKABLE bool startDiscovery();
    Q_INVOKABLE bool stopDiscovery();
    Q_INVOKABLE bool pairDevice(const QString& devicePath);
    Q_INVOKABLE bool connectDevice(const QString& devicePath);
    Q_INVOKABLE bool disconnectDevice(const QString& devicePath);
    Q_INVOKABLE bool removeDevice(const QString& devicePath);
    Q_INVOKABLE void inspectDevice(const QString& devicePath);
    Q_INVOKABLE void respondPairingPrompt(bool accepted, const QString& pinText = QString());

    // Internal callbacks from NovaBluezAgentAdaptor
    void onAgentConfirmation(const QDBusObjectPath& device,
                             const QString& mode,
                             const QString& passkeyDisplay,
                             const QDBusMessage& message);
    void onAgentCancelled();

    static QString categoryForIcon(const QString& iconName);

signals:
    void stateChanged();
    void selectedDeviceChanged();
    void errorChanged();
    void actionStatusChanged();
    void pairingPromptChanged();

private slots:
    void onServiceRegistered(const QString& service);
    void onServiceUnregistered(const QString& service);
    void onBluezSignal();
    void onPropertiesChanged(const QString& iface,
                             const QVariantMap& changed,
                             const QStringList& invalidated);

private:
    void setupServiceSubscriptions();
    void teardownServiceSubscriptions();
    void registerAgent();
    QString resolveDeviceName(const QString& devicePath) const;
    void setError(const QString& err);
    void clearError();
    void setActionStatus(const QString& status);

    QDBusConnection m_bus;
    QDBusServiceWatcher m_watcher;
    NovaBluezAgentAdaptor* m_agentAdaptor = nullptr;
    bool m_agentObjRegistered = false;

    bool m_available = false;
    bool m_powered = false;
    bool m_discovering = false;
    bool m_agentRegistered = false;

    QString m_serviceStatus;
    QString m_lastError;
    QString m_actionStatus;
    QString m_selectedAdapterPath;
    QString m_selectedDevicePath;

    QVariantList m_adapters;
    QVariantList m_connectedDevices;
    QVariantList m_pairedDevices;
    QVariantList m_nearbyDevices;
    QVariantMap m_selectedDevice;

    bool m_pairingPromptVisible = false;
    QString m_pairingMode;
    QString m_pairingDeviceName;
    QString m_pairingPasskey;
    QDBusMessage m_pendingAgentReply;
};

}  // namespace nova::settings
