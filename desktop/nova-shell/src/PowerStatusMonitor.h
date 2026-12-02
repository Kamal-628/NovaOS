#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QVariantMap>

namespace nova::shell {

/**
 * @brief Non-blocking D-Bus UPower and PowerProfiles monitor for Nova Shell.
 *        Pure state evaluation logic is factored cleanly for deterministic unit testing.
 */
class PowerStatusMonitor : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool available READ available NOTIFY powerChanged)
    Q_PROPERTY(bool acConnected READ acConnected NOTIFY powerChanged)
    Q_PROPERTY(bool batteryPresent READ batteryPresent NOTIFY powerChanged)
    Q_PROPERTY(int batteryPercentage READ batteryPercentage NOTIFY powerChanged)
    Q_PROPERTY(QString chargingStateText READ chargingStateText NOTIFY powerChanged)
    Q_PROPERTY(QString summaryText READ summaryText NOTIFY powerChanged)
    Q_PROPERTY(QString sourceDescription READ sourceDescription NOTIFY powerChanged)
    Q_PROPERTY(bool powerProfilesAvailable READ powerProfilesAvailable NOTIFY powerChanged)
    Q_PROPERTY(QString powerProfile READ powerProfile NOTIFY powerChanged)

public:
    enum UPowerState : unsigned int {
        UPowerUnknown = 0,
        UPowerCharging = 1,
        UPowerDischarging = 2,
        UPowerEmpty = 3,
        UPowerFullyCharged = 4,
        UPowerPendingCharge = 5,
        UPowerPendingDischarge = 6
    };

    struct PowerSnapshot {
        bool available = false;
        bool acConnected = false;
        bool batteryPresent = false;
        int batteryPercentage = -1;
        QString chargingStateText{QStringLiteral("Unavailable")};
        QString summaryText{QStringLiteral("Power Unavailable")};
        QString sourceDescription{QStringLiteral("UPower service unavailable")};
        bool powerProfilesAvailable = false;
        QString powerProfile{QStringLiteral("Unavailable")};
    };

    explicit PowerStatusMonitor(const QDBusConnection& bus = QDBusConnection::systemBus(),
                                QObject* parent = nullptr);

    static QString normalizePowerProfile(const QString& raw);
    static PowerSnapshot evaluatePowerSnapshot(bool upowerAvailable,
                                               bool onBattery,
                                               bool batteryPresent,
                                               double percentage,
                                               unsigned int uPowerState,
                                               bool linePowerOnline,
                                               bool powerProfilesAvailable,
                                               const QString& rawProfile);

    bool available() const noexcept;
    bool acConnected() const noexcept;
    bool batteryPresent() const noexcept;
    int batteryPercentage() const noexcept;
    QString chargingStateText() const noexcept;
    QString summaryText() const noexcept;
    QString sourceDescription() const noexcept;
    bool powerProfilesAvailable() const noexcept;
    QString powerProfile() const noexcept;

    Q_INVOKABLE void refresh();

    // Used by deterministic unit tests to inject simulated hardware states without touching host UPower.
    void applyEvaluatedState(bool upowerAvailable,
                             bool onBattery,
                             bool batteryPresent,
                             double percentage,
                             unsigned int uPowerState,
                             bool linePowerOnline,
                             bool powerProfilesAvailable,
                             const QString& rawProfile);

signals:
    void powerChanged();

private slots:
    void onUPowerPropertiesChanged(const QString& interfaceName,
                                   const QVariantMap& changedProps,
                                   const QStringList& invalidatedProps);
    void onPerformanceProfileChanged(const QString& profileName);

private:
    void connectSignals();
    void commitSnapshot(const PowerSnapshot& snap);
    void rebuildAndCommit();

    QDBusConnection m_bus;
    bool m_upowerAvailable = false;
    bool m_onBattery = false;
    bool m_batteryPresent = false;
    double m_percentage = 0.0;
    unsigned int m_upowerState = UPowerUnknown;
    bool m_linePowerOnline = false;
    bool m_powerProfilesAvailable = false;
    QString m_rawProfile;
    PowerSnapshot m_snapshot;
};

}  // namespace nova::shell
