#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace nova::settings {

/**
 * @brief Queries and controls real Linux system interfaces (D-Bus, PipeWire/PulseAudio,
 *        NetworkManager, BlueZ, UPower, SELinux, firewalld, Accounts, QStorageInfo, DNF5)
 *        while transparently reporting unavailable services in restricted environments.
 */
class SystemBackend : public QObject {
    Q_OBJECT

    // Network & Wi-Fi
    Q_PROPERTY(bool networkAvailable READ networkAvailable NOTIFY refreshed)
    Q_PROPERTY(bool wifiEnabled READ wifiEnabled NOTIFY refreshed)
    Q_PROPERTY(QString networkSummary READ networkSummary NOTIFY refreshed)
    Q_PROPERTY(QStringList networkDevices READ networkDevices NOTIFY refreshed)
    Q_PROPERTY(QStringList wifiNetworks READ wifiNetworks NOTIFY refreshed)

    // Bluetooth
    Q_PROPERTY(bool bluetoothAvailable READ bluetoothAvailable NOTIFY refreshed)
    Q_PROPERTY(bool bluetoothPowered READ bluetoothPowered NOTIFY refreshed)
    Q_PROPERTY(QString bluetoothSummary READ bluetoothSummary NOTIFY refreshed)
    Q_PROPERTY(QStringList bluetoothDevices READ bluetoothDevices NOTIFY refreshed)

    // Sound & Audio
    Q_PROPERTY(bool audioAvailable READ audioAvailable NOTIFY refreshed)
    Q_PROPERTY(int audioVolumePercent READ audioVolumePercent NOTIFY refreshed)
    Q_PROPERTY(bool audioMuted READ audioMuted NOTIFY refreshed)
    Q_PROPERTY(QString audioSummary READ audioSummary NOTIFY refreshed)
    Q_PROPERTY(QStringList audioSinks READ audioSinks NOTIFY refreshed)

    // Keyboard & Input
    Q_PROPERTY(QString keyboardLayout READ keyboardLayout NOTIFY refreshed)
    Q_PROPERTY(QStringList inputDevices READ inputDevices NOTIFY refreshed)

    // Power & Battery
    Q_PROPERTY(bool batteryPresent READ batteryPresent NOTIFY refreshed)
    Q_PROPERTY(int batteryPercentage READ batteryPercentage NOTIFY refreshed)
    Q_PROPERTY(QString powerSummary READ powerSummary NOTIFY refreshed)
    Q_PROPERTY(QString powerProfile READ powerProfile NOTIFY refreshed)
    Q_PROPERTY(bool powerProfilesAvailable READ powerProfilesAvailable NOTIFY refreshed)

    // Privacy & Security
    Q_PROPERTY(QString selinuxStatus READ selinuxStatus NOTIFY refreshed)
    Q_PROPERTY(QString firewallStatus READ firewallStatus NOTIFY refreshed)
    Q_PROPERTY(QString encryptionSummary READ encryptionSummary NOTIFY refreshed)
    Q_PROPERTY(QStringList flatpakApps READ flatpakApps NOTIFY refreshed)
    Q_PROPERTY(QString portalStatus READ portalStatus NOTIFY refreshed)

    // Users & Accounts
    Q_PROPERTY(QString currentUserName READ currentUserName CONSTANT)
    Q_PROPERTY(QString currentUserDetails READ currentUserDetails CONSTANT)
    Q_PROPERTY(QStringList localAccounts READ localAccounts CONSTANT)

    // Storage
    Q_PROPERTY(QVariantList mountedVolumes READ mountedVolumes NOTIFY refreshed)

    // Hardware / System Summary & Updates
    Q_PROPERTY(QString cpuModel READ cpuModel CONSTANT)
    Q_PROPERTY(QString memorySummary READ memorySummary CONSTANT)
    Q_PROPERTY(QString rootFilesystemType READ rootFilesystemType NOTIFY refreshed)
    Q_PROPERTY(QString updateSummary READ updateSummary NOTIFY refreshed)
    Q_PROPERTY(QString lastActionMessage READ lastActionMessage NOTIFY actionMessageChanged)

public:
    explicit SystemBackend(QObject* parent = nullptr);

    bool networkAvailable() const noexcept { return m_networkAvailable; }
    bool wifiEnabled() const noexcept { return m_wifiEnabled; }
    QString networkSummary() const noexcept { return m_networkSummary; }
    QStringList networkDevices() const noexcept { return m_networkDevices; }
    QStringList wifiNetworks() const noexcept { return m_wifiNetworks; }

    bool bluetoothAvailable() const noexcept { return m_bluetoothAvailable; }
    bool bluetoothPowered() const noexcept { return m_bluetoothPowered; }
    QString bluetoothSummary() const noexcept { return m_bluetoothSummary; }
    QStringList bluetoothDevices() const noexcept { return m_bluetoothDevices; }

    bool audioAvailable() const noexcept { return m_audioAvailable; }
    int audioVolumePercent() const noexcept { return m_audioVolumePercent; }
    bool audioMuted() const noexcept { return m_audioMuted; }
    QString audioSummary() const noexcept { return m_audioSummary; }
    QStringList audioSinks() const noexcept { return m_audioSinks; }

    QString keyboardLayout() const noexcept { return m_keyboardLayout; }
    QStringList inputDevices() const noexcept { return m_inputDevices; }

    bool batteryPresent() const noexcept { return m_batteryPresent; }
    int batteryPercentage() const noexcept { return m_batteryPercentage; }
    QString powerSummary() const noexcept { return m_powerSummary; }
    QString powerProfile() const noexcept { return m_powerProfile; }
    bool powerProfilesAvailable() const noexcept { return m_powerProfilesAvailable; }

    QString selinuxStatus() const noexcept { return m_selinuxStatus; }
    QString firewallStatus() const noexcept { return m_firewallStatus; }
    QString encryptionSummary() const noexcept { return m_encryptionSummary; }
    QStringList flatpakApps() const noexcept { return m_flatpakApps; }
    QString portalStatus() const noexcept { return m_portalStatus; }

    QString currentUserName() const noexcept { return m_currentUserName; }
    QString currentUserDetails() const noexcept { return m_currentUserDetails; }
    QStringList localAccounts() const noexcept { return m_localAccounts; }

    QVariantList mountedVolumes() const noexcept { return m_mountedVolumes; }

    QString cpuModel() const noexcept { return m_cpuModel; }
    QString memorySummary() const noexcept { return m_memorySummary; }
    QString rootFilesystemType() const noexcept { return m_rootFilesystemType; }
    QString updateSummary() const noexcept { return m_updateSummary; }
    QString lastActionMessage() const noexcept { return m_lastActionMessage; }

    Q_INVOKABLE void refreshAll();
    Q_INVOKABLE bool setWifiEnabled(bool enabled);
    Q_INVOKABLE bool setBluetoothPowered(bool powered);
    Q_INVOKABLE bool setAudioVolume(int percent);
    Q_INVOKABLE bool toggleAudioMute();
    Q_INVOKABLE bool setPowerProfile(const QString& profile);
    Q_INVOKABLE QString inspectFlatpakPermissions(const QString& appId) const;
    Q_INVOKABLE void checkCachedUpdates();

    static QString parseCpuModel(const QString& procCpuInfo);
    static QString parseMemTotalSummary(const QString& procMemInfo);
    static QStringList parseInputDeviceNames(const QString& procBusInput);

signals:
    void refreshed();
    void actionMessageChanged();

private:
    static QString runReadCommand(const QString& program, const QStringList& args, int* exitCode = nullptr);
    void setActionMessage(const QString& msg);

    void probeNetwork();
    void probeBluetooth();
    void probeAudio();
    void probeInputAndKeyboard();
    void probePower();
    void probeSecurityAndPrivacy();
    void probeAccountsAndHardware();
    void probeStorage();
    void probeUpdates();

    bool m_networkAvailable = false;
    bool m_wifiEnabled = false;
    QString m_networkSummary;
    QStringList m_networkDevices;
    QStringList m_wifiNetworks;

    bool m_bluetoothAvailable = false;
    bool m_bluetoothPowered = false;
    QString m_bluetoothSummary;
    QStringList m_bluetoothDevices;

    bool m_audioAvailable = false;
    int m_audioVolumePercent = 0;
    bool m_audioMuted = false;
    QString m_audioSummary;
    QStringList m_audioSinks;

    QString m_keyboardLayout;
    QStringList m_inputDevices;

    bool m_batteryPresent = false;
    int m_batteryPercentage = 0;
    QString m_powerSummary;
    QString m_powerProfile;
    bool m_powerProfilesAvailable = false;

    QString m_selinuxStatus;
    QString m_firewallStatus;
    QString m_encryptionSummary;
    QStringList m_flatpakApps;
    QString m_portalStatus;

    QString m_currentUserName;
    QString m_currentUserDetails;
    QStringList m_localAccounts;

    QVariantList m_mountedVolumes;

    QString m_cpuModel;
    QString m_memorySummary;
    QString m_rootFilesystemType;
    QString m_updateSummary;
    QString m_lastActionMessage;
};

}  // namespace nova::settings
