#include "PowerStatusMonitor.h"

#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QtGlobal>

#include <algorithm>
#include <cmath>

namespace nova::shell {

namespace {

const QString kDBusService = QStringLiteral("org.freedesktop.DBus");
const QString kDBusPath = QStringLiteral("/org/freedesktop/DBus");
const QString kDBusIface = QStringLiteral("org.freedesktop.DBus");
const QString kPropsIface = QStringLiteral("org.freedesktop.DBus.Properties");

const QString kUPowerService = QStringLiteral("org.freedesktop.UPower");
const QString kUPowerPath = QStringLiteral("/org/freedesktop/UPower");
const QString kUPowerIface = QStringLiteral("org.freedesktop.UPower");
const QString kDisplayDevicePath = QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice");
const QString kUPowerDeviceIface = QStringLiteral("org.freedesktop.UPower.Device");

const QString kUPowerPpdService = QStringLiteral("org.freedesktop.UPower.PowerProfiles");
const QString kUPowerPpdPath = QStringLiteral("/org/freedesktop/UPower/PowerProfiles");
const QString kHadessPpdService = QStringLiteral("net.hadess.PowerProfiles");
const QString kHadessPpdPath = QStringLiteral("/net/hadess/PowerProfiles");

constexpr unsigned int kUPowerDeviceTypeBattery = 2;

}  // namespace

PowerStatusMonitor::PowerStatusMonitor(const QDBusConnection& bus, QObject* parent)
    : QObject(parent),
      m_bus(bus) {
    connectSignals();
}

QString PowerStatusMonitor::normalizePowerProfile(const QString& raw) {
    const QString lower = raw.trimmed().toLower();
    if (lower == QLatin1String("power-saver") ||
        lower == QLatin1String("power saver") ||
        lower == QLatin1String("powersave")) {
        return QStringLiteral("Power Saver");
    }
    if (lower == QLatin1String("balanced")) {
        return QStringLiteral("Balanced");
    }
    if (lower == QLatin1String("performance")) {
        return QStringLiteral("Performance");
    }
    return {};
}

PowerStatusMonitor::PowerSnapshot PowerStatusMonitor::evaluatePowerSnapshot(
    bool upowerAvailable,
    bool onBattery,
    bool batteryPresent,
    double percentage,
    unsigned int uPowerState,
    bool linePowerOnline,
    bool powerProfilesAvailable,
    const QString& rawProfile) {
    PowerSnapshot snap;
    snap.available = upowerAvailable;

    const QString normalizedProf = normalizePowerProfile(rawProfile);
    if (powerProfilesAvailable && !normalizedProf.isEmpty()) {
        snap.powerProfilesAvailable = true;
        snap.powerProfile = normalizedProf;
    }

    if (!upowerAvailable) {
        snap.acConnected = false;
        snap.batteryPresent = false;
        snap.batteryPercentage = -1;
        snap.chargingStateText = QStringLiteral("Unavailable");
        snap.summaryText = QStringLiteral("Power Unavailable");
        snap.sourceDescription = QStringLiteral("UPower service unavailable");
        return snap;
    }

    const bool ac = !onBattery || linePowerOnline;
    snap.acConnected = ac;
    snap.batteryPresent = batteryPresent;

    if (!batteryPresent) {
        snap.batteryPercentage = -1;
        snap.chargingStateText = QStringLiteral("AC Adapter (No Battery)");
        snap.summaryText = QStringLiteral("AC Power");
        snap.sourceDescription = QStringLiteral("External AC power · Desktop / no battery");
        return snap;
    }

    int pct = -1;
    if (std::isfinite(percentage) && percentage >= 0.0) {
        pct = qBound(0, qRound(percentage), 100);
    }
    snap.batteryPercentage = pct;

    if (uPowerState == UPowerFullyCharged || (ac && uPowerState != UPowerDischarging && pct >= 100)) {
        snap.chargingStateText = QStringLiteral("Fully Charged");
        snap.summaryText = QStringLiteral("Fully Charged");
        snap.sourceDescription = (pct >= 0)
                                     ? QStringLiteral("AC connected · Battery at %1% (Fully Charged)").arg(pct)
                                     : QStringLiteral("AC connected · Fully Charged");
        return snap;
    }

    if (uPowerState == UPowerCharging || uPowerState == UPowerPendingCharge) {
        snap.chargingStateText = QStringLiteral("Charging");
        snap.summaryText = (pct >= 0) ? QStringLiteral("Charging · %1%").arg(pct)
                                      : QStringLiteral("Charging");
        snap.sourceDescription = (pct >= 0)
                                     ? QStringLiteral("AC connected · Charging (%1%)").arg(pct)
                                     : QStringLiteral("AC connected · Charging");
        return snap;
    }

    if (uPowerState == UPowerDischarging || uPowerState == UPowerPendingDischarge || !ac) {
        snap.chargingStateText = QStringLiteral("On Battery (Discharging)");
        snap.summaryText = (pct >= 0) ? QStringLiteral("Battery %1%").arg(pct)
                                      : QStringLiteral("Battery");
        snap.sourceDescription = (pct >= 0)
                                     ? QStringLiteral("Discharging on battery (%1%)").arg(pct)
                                     : QStringLiteral("Discharging on battery");
        return snap;
    }

    if (uPowerState == UPowerEmpty) {
        snap.chargingStateText = QStringLiteral("Battery Empty");
        snap.summaryText = QStringLiteral("Battery 0%");
        snap.sourceDescription = QStringLiteral("Battery depleted");
        return snap;
    }

    // Battery present with AC connected in Unknown idle state.
    snap.chargingStateText = ac ? QStringLiteral("AC Connected") : QStringLiteral("Unknown");
    snap.summaryText = QStringLiteral("AC Power");
    snap.sourceDescription = (pct >= 0)
                                 ? QStringLiteral("AC connected · Battery %1%").arg(pct)
                                 : QStringLiteral("AC connected");
    return snap;
}

bool PowerStatusMonitor::available() const noexcept {
    return m_snapshot.available;
}

bool PowerStatusMonitor::acConnected() const noexcept {
    return m_snapshot.acConnected;
}

bool PowerStatusMonitor::batteryPresent() const noexcept {
    return m_snapshot.batteryPresent;
}

int PowerStatusMonitor::batteryPercentage() const noexcept {
    return m_snapshot.batteryPercentage;
}

QString PowerStatusMonitor::chargingStateText() const noexcept {
    return m_snapshot.chargingStateText;
}

QString PowerStatusMonitor::summaryText() const noexcept {
    return m_snapshot.summaryText;
}

QString PowerStatusMonitor::sourceDescription() const noexcept {
    return m_snapshot.sourceDescription;
}

bool PowerStatusMonitor::powerProfilesAvailable() const noexcept {
    return m_snapshot.powerProfilesAvailable;
}

QString PowerStatusMonitor::powerProfile() const noexcept {
    return m_snapshot.powerProfile;
}

void PowerStatusMonitor::connectSignals() {
    if (!m_bus.isConnected()) {
        return;
    }
    m_bus.connect(kUPowerService,
                  kUPowerPath,
                  kPropsIface,
                  QStringLiteral("PropertiesChanged"),
                  this,
                  SLOT(onUPowerPropertiesChanged(QString,QVariantMap,QStringList)));
    m_bus.connect(kUPowerService,
                  kDisplayDevicePath,
                  kPropsIface,
                  QStringLiteral("PropertiesChanged"),
                  this,
                  SLOT(onUPowerPropertiesChanged(QString,QVariantMap,QStringList)));
    m_bus.connect(kUPowerService,
                  kUPowerPath,
                  kUPowerIface,
                  QStringLiteral("DeviceAdded"),
                  this,
                  SLOT(refresh()));
    m_bus.connect(kUPowerService,
                  kUPowerPath,
                  kUPowerIface,
                  QStringLiteral("DeviceRemoved"),
                  this,
                  SLOT(refresh()));
    m_bus.connect(kUPowerPpdService,
                  kUPowerPpdPath,
                  kPropsIface,
                  QStringLiteral("PropertiesChanged"),
                  this,
                  SLOT(onUPowerPropertiesChanged(QString,QVariantMap,QStringList)));
    m_bus.connect(kHadessPpdService,
                  kHadessPpdPath,
                  kPropsIface,
                  QStringLiteral("PropertiesChanged"),
                  this,
                  SLOT(onUPowerPropertiesChanged(QString,QVariantMap,QStringList)));

    QDBusConnection sessBus = QDBusConnection::sessionBus();
    if (sessBus.isConnected()) {
        sessBus.connect(QStringLiteral("org.novaos.Performance1"),
                        QStringLiteral("/Performance"),
                        QStringLiteral("org.novaos.Performance1"),
                        QStringLiteral("ProfileChanged"),
                        this,
                        SLOT(onPerformanceProfileChanged(QString)));
    }
}

void PowerStatusMonitor::refresh() {
    if (!m_bus.isConnected()) {
        m_upowerAvailable = false;
        m_batteryPresent = false;
        m_powerProfilesAvailable = false;
        m_rawProfile.clear();
        rebuildAndCommit();
        return;
    }

    // 1. Check asynchronously if org.freedesktop.UPower has a D-Bus owner.
    QDBusMessage ownerCall = QDBusMessage::createMethodCall(
        kDBusService, kDBusPath, kDBusIface, QStringLiteral("NameHasOwner"));
    ownerCall << kUPowerService;
    auto* ownerWatcher = new QDBusPendingCallWatcher(m_bus.asyncCall(ownerCall), this);
    connect(ownerWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        QDBusPendingReply<bool> reply = *w;
        w->deleteLater();
        if (reply.isError() || !reply.value()) {
            m_upowerAvailable = false;
            m_onBattery = false;
            m_batteryPresent = false;
            m_linePowerOnline = false;
            rebuildAndCommit();
            return;
        }
        m_upowerAvailable = true;

        // Query OnBattery on /org/freedesktop/UPower asynchronously.
        QDBusMessage upProps = QDBusMessage::createMethodCall(
            kUPowerService, kUPowerPath, kPropsIface, QStringLiteral("GetAll"));
        upProps << kUPowerIface;
        auto* upWatcher = new QDBusPendingCallWatcher(m_bus.asyncCall(upProps), this);
        connect(upWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* pw) {
            QDBusPendingReply<QVariantMap> pr = *pw;
            pw->deleteLater();
            if (!pr.isError()) {
                const QVariantMap map = pr.value();
                if (map.contains(QStringLiteral("OnBattery"))) {
                    m_onBattery = map.value(QStringLiteral("OnBattery")).toBool();
                }
                rebuildAndCommit();
            }
        });

        // Query DisplayDevice asynchronously for Type, IsPresent, Percentage, State.
        QDBusMessage devProps = QDBusMessage::createMethodCall(
            kUPowerService, kDisplayDevicePath, kPropsIface, QStringLiteral("GetAll"));
        devProps << kUPowerDeviceIface;
        auto* devWatcher = new QDBusPendingCallWatcher(m_bus.asyncCall(devProps), this);
        connect(devWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* dw) {
            QDBusPendingReply<QVariantMap> dr = *dw;
            dw->deleteLater();
            if (!dr.isError()) {
                const QVariantMap map = dr.value();
                const unsigned int devType = map.value(QStringLiteral("Type"), 0).toUInt();
                const bool isPresent = map.value(QStringLiteral("IsPresent")).toBool();
                m_batteryPresent = isPresent && (devType == 0 || devType == kUPowerDeviceTypeBattery);
                m_percentage = map.value(QStringLiteral("Percentage")).toDouble();
                m_upowerState = map.value(QStringLiteral("State")).toUInt();
                m_linePowerOnline = map.value(QStringLiteral("Online")).toBool();
                rebuildAndCommit();
            }
        });
    });

    // 2. Query PowerProfiles daemon asynchronously (UPower.PowerProfiles or net.hadess.PowerProfiles).
    QDBusMessage ppdCall = QDBusMessage::createMethodCall(
        kUPowerPpdService, kUPowerPpdPath, kPropsIface, QStringLiteral("Get"));
    ppdCall << kUPowerPpdService << QStringLiteral("ActiveProfile");
    auto* ppdWatcher = new QDBusPendingCallWatcher(m_bus.asyncCall(ppdCall), this);
    connect(ppdWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        QDBusPendingReply<QVariant> reply = *w;
        w->deleteLater();
        if (!reply.isError() && !reply.value().toString().isEmpty()) {
            m_powerProfilesAvailable = true;
            m_rawProfile = reply.value().toString();
            rebuildAndCommit();
            return;
        }
        // Fallback to legacy net.hadess.PowerProfiles
        QDBusMessage hadessCall = QDBusMessage::createMethodCall(
            kHadessPpdService, kHadessPpdPath, kPropsIface, QStringLiteral("Get"));
        hadessCall << kHadessPpdService << QStringLiteral("ActiveProfile");
        auto* hw = new QDBusPendingCallWatcher(m_bus.asyncCall(hadessCall), this);
        connect(hw, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w2) {
            QDBusPendingReply<QVariant> r2 = *w2;
            w2->deleteLater();
            if (!r2.isError() && !r2.value().toString().isEmpty()) {
                m_powerProfilesAvailable = true;
                m_rawProfile = r2.value().toString();
            } else {
                m_powerProfilesAvailable = false;
                m_rawProfile.clear();
            }
            rebuildAndCommit();
        });
    });
}

void PowerStatusMonitor::applyEvaluatedState(bool upowerAvailable,
                                             bool onBattery,
                                             bool batteryPresent,
                                             double percentage,
                                             unsigned int uPowerState,
                                             bool linePowerOnline,
                                             bool powerProfilesAvailable,
                                             const QString& rawProfile) {
    m_upowerAvailable = upowerAvailable;
    m_onBattery = onBattery;
    m_batteryPresent = batteryPresent;
    m_percentage = percentage;
    m_upowerState = uPowerState;
    m_linePowerOnline = linePowerOnline;
    m_powerProfilesAvailable = powerProfilesAvailable;
    m_rawProfile = rawProfile;
    rebuildAndCommit();
}

void PowerStatusMonitor::onUPowerPropertiesChanged(const QString& interfaceName,
                                                   const QVariantMap& changedProps,
                                                   const QStringList& invalidatedProps) {
    Q_UNUSED(interfaceName);
    Q_UNUSED(changedProps);
    Q_UNUSED(invalidatedProps);
    refresh();
}

void PowerStatusMonitor::onPerformanceProfileChanged(const QString& profileName) {
    const QString norm = normalizePowerProfile(profileName);
    if (!norm.isEmpty()) {
        m_powerProfilesAvailable = true;
        m_rawProfile = norm;
        rebuildAndCommit();
    }
}

void PowerStatusMonitor::rebuildAndCommit() {
    commitSnapshot(evaluatePowerSnapshot(m_upowerAvailable,
                                         m_onBattery,
                                         m_batteryPresent,
                                         m_percentage,
                                         m_upowerState,
                                         m_linePowerOnline,
                                         m_powerProfilesAvailable,
                                         m_rawProfile));
}

void PowerStatusMonitor::commitSnapshot(const PowerSnapshot& snap) {
    if (m_snapshot.available == snap.available &&
        m_snapshot.acConnected == snap.acConnected &&
        m_snapshot.batteryPresent == snap.batteryPresent &&
        m_snapshot.batteryPercentage == snap.batteryPercentage &&
        m_snapshot.chargingStateText == snap.chargingStateText &&
        m_snapshot.summaryText == snap.summaryText &&
        m_snapshot.sourceDescription == snap.sourceDescription &&
        m_snapshot.powerProfilesAvailable == snap.powerProfilesAvailable &&
        m_snapshot.powerProfile == snap.powerProfile) {
        return;
    }
    m_snapshot = snap;
    emit powerChanged();
}

}  // namespace nova::shell
