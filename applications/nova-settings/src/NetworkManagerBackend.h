#pragma once

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include "PolkitHelper.h"

using NMSettingsMap = QMap<QString, QVariantMap>;
Q_DECLARE_METATYPE(NMSettingsMap)

namespace nova::settings {

class NetworkManagerBackend;

/**
 * @brief D-Bus `org.freedesktop.NetworkManager.SecretAgent` implementation so
 *        authentication prompts flow interactively without plaintext password caching on disk.
 */
class NovaNmSecretAgentAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.NetworkManager.SecretAgent")

public:
    explicit NovaNmSecretAgentAdaptor(NetworkManagerBackend* parent);

public slots:
    NMSettingsMap GetSecrets(const NMSettingsMap& connection,
                             const QDBusObjectPath& connectionPath,
                             const QString& settingName,
                             const QStringList& hints,
                             uint flags,
                             const QDBusMessage& message);
    void CancelGetSecrets(const QDBusObjectPath& connectionPath, const QString& settingName);
    void SaveSecrets(const NMSettingsMap& connection, const QDBusObjectPath& connectionPath);
    void DeleteSecrets(const NMSettingsMap& connection, const QDBusObjectPath& connectionPath);

private:
    NetworkManagerBackend* m_backend = nullptr;
};

/**
 * @brief Real `org.freedesktop.NetworkManager` D-Bus backend handling Wi-Fi radios,
 *        scanning, open/secured/hidden connection activation, profiles, active IP/DNS details,
 *        multiple network interfaces, secret requests, and live D-Bus signal synchronization.
 */
class NetworkManagerBackend : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool available READ isAvailable NOTIFY stateChanged)
    Q_PROPERTY(bool wifiEnabled READ isWifiEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool hardwareWifiEnabled READ isHardwareWifiEnabled NOTIFY stateChanged)
    Q_PROPERTY(bool scanning READ isScanning NOTIFY stateChanged)
    Q_PROPERTY(bool connecting READ isConnecting NOTIFY stateChanged)
    Q_PROPERTY(bool secretAgentRegistered READ isSecretAgentRegistered NOTIFY stateChanged)

    Q_PROPERTY(QString serviceStatus READ serviceStatus NOTIFY stateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(QString actionStatus READ actionStatus NOTIFY actionStatusChanged)
    Q_PROPERTY(QString selectedWifiDevicePath READ selectedWifiDevicePath WRITE selectWifiDevice NOTIFY stateChanged)

    Q_PROPERTY(QVariantList wifiDevices READ wifiDevices NOTIFY stateChanged)
    Q_PROPERTY(QVariantList otherDevices READ otherDevices NOTIFY stateChanged)
    Q_PROPERTY(QVariantList networks READ networks NOTIFY stateChanged)
    Q_PROPERTY(QVariantList savedConnections READ savedConnections NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap currentConnection READ currentConnection NOTIFY stateChanged)
    Q_PROPERTY(bool hasPendingSecretRequest READ hasPendingSecretRequest NOTIFY secretPromptChanged)
    Q_PROPERTY(QString pendingSecretSsid READ pendingSecretSsid NOTIFY secretPromptChanged)

public:
    explicit NetworkManagerBackend(const QDBusConnection& bus = QDBusConnection::systemBus(),
                                   PolkitHelper* polkit = nullptr,
                                   QObject* parent = nullptr);
    ~NetworkManagerBackend() override;

    bool isAvailable() const noexcept { return m_available; }
    bool isWifiEnabled() const noexcept { return m_wifiEnabled; }
    bool isHardwareWifiEnabled() const noexcept { return m_hardwareWifiEnabled; }
    bool isScanning() const noexcept { return m_scanning; }
    bool isConnecting() const noexcept { return m_connecting; }
    bool isSecretAgentRegistered() const noexcept { return m_secretAgentRegistered; }

    QString serviceStatus() const noexcept { return m_serviceStatus; }
    QString lastError() const noexcept { return m_lastError; }
    QString actionStatus() const noexcept { return m_actionStatus; }
    QString selectedWifiDevicePath() const noexcept { return m_selectedWifiDevicePath; }

    QVariantList wifiDevices() const noexcept { return m_wifiDevices; }
    QVariantList otherDevices() const noexcept { return m_otherDevices; }
    QVariantList networks() const noexcept { return m_networks; }
    QVariantList savedConnections() const noexcept { return m_savedConnections; }
    QVariantMap currentConnection() const noexcept { return m_currentConnection; }
    bool hasPendingSecretRequest() const noexcept { return m_hasPendingSecret; }
    QString pendingSecretSsid() const noexcept { return m_pendingSecretSsid; }

    Q_INVOKABLE void refreshAll();
    Q_INVOKABLE bool setWifiEnabled(bool enabled);
    Q_INVOKABLE bool requestScan();
    Q_INVOKABLE void selectWifiDevice(const QString& devicePath);

    Q_INVOKABLE bool connectToNetwork(const QString& ssid,
                                      const QString& apObjectPath,
                                      const QString& connectionPath,
                                      const QString& securityType,
                                      const QString& password = QString());
    Q_INVOKABLE bool connectHiddenNetwork(const QString& ssid,
                                          const QString& securityType,
                                          const QString& password = QString());
    Q_INVOKABLE bool disconnectCurrent();
    Q_INVOKABLE bool reconnectConnection(const QString& connectionPath);
    Q_INVOKABLE bool forgetConnection(const QString& connectionPath);
    Q_INVOKABLE bool setAutoConnect(const QString& connectionPath, bool autoConnect);

    Q_INVOKABLE void respondSecretPrompt(const QString& password, bool accepted);

    // Invoked by NovaNmSecretAgentAdaptor
    void handleAgentGetSecrets(const NMSettingsMap& connection,
                               const QDBusObjectPath& connectionPath,
                               const QString& settingName,
                               const QDBusMessage& message);
    void handleAgentCancelSecrets(const QDBusObjectPath& connectionPath, const QString& settingName);

signals:
    void stateChanged();
    void errorChanged();
    void actionStatusChanged();
    void secretPromptChanged();

private slots:
    void onServiceRegistered(const QString& service);
    void onServiceUnregistered(const QString& service);
    void onNmPropertiesChanged(const QString& iface,
                               const QVariantMap& changed,
                               const QStringList& invalidated);
    void onDeviceAdded(const QDBusObjectPath& path);
    void onDeviceRemoved(const QDBusObjectPath& path);
    void onWifiDeviceSignal();
    void onDeviceStateChanged(uint newState, uint oldState, uint reason);
    void onConnectionsChanged();

private:
    void setupServiceSubscriptions();
    void teardownServiceSubscriptions();
    void registerSecretAgent();
    void subscribeWirelessDevice(const QString& devicePath);
    void refreshDevices();
    void refreshSavedConnections();
    void refreshAccessPoints();
    void refreshActiveConnectionDetails();

    void setError(const QString& err);
    void clearError();
    void setActionStatus(const QString& status);

    static QString bandFromFrequency(uint freqMhz);
    static QString securityFromFlags(uint flags, uint wpaFlags, uint rsnFlags);
    static QString deviceReasonMessage(uint reason);

    QDBusConnection m_bus;
    PolkitHelper* m_polkit = nullptr;
    QDBusServiceWatcher m_watcher;
    NovaNmSecretAgentAdaptor* m_agentAdaptor = nullptr;
    bool m_agentObjectRegistered = false;

    bool m_available = false;
    bool m_wifiEnabled = false;
    bool m_hardwareWifiEnabled = true;
    bool m_scanning = false;
    bool m_connecting = false;
    bool m_secretAgentRegistered = false;

    QString m_serviceStatus;
    QString m_lastError;
    QString m_actionStatus;
    QString m_selectedWifiDevicePath;
    QString m_subscribedWifiDevicePath;

    QVariantList m_wifiDevices;
    QVariantList m_otherDevices;
    QVariantList m_networks;
    QVariantList m_savedConnections;
    QVariantMap m_currentConnection;

    struct SavedProfile {
        QString connectionPath;
        QString uuid;
        QString id;
        QString ssid;
        QString security;
        bool autoConnect = true;
    };
    QList<SavedProfile> m_profiles;

    bool m_hasPendingSecret = false;
    QString m_pendingSecretSsid;
    QString m_pendingSecretSetting;
    QDBusObjectPath m_pendingSecretConnPath;
    QDBusMessage m_pendingSecretReply;
};

}  // namespace nova::settings
