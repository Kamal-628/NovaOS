#include <QtTest>

#include <QDBusAbstractAdaptor>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QMetaObject>
#include <QProcess>
#include <QSignalSpy>
#include <QThread>

#include <functional>

#include "BluetoothBackend.h"
#include "NetworkManagerBackend.h"
#include "PolkitHelper.h"

using InterfaceMap = NMSettingsMap;
using ManagedObjectsMap = QMap<QDBusObjectPath, InterfaceMap>;

Q_DECLARE_METATYPE(ManagedObjectsMap)

namespace {
struct TestPolkitSubject {
    QString kind;
    QVariantMap details;
};
}  // namespace

Q_DECLARE_METATYPE(TestPolkitSubject)

inline QDBusArgument& operator<<(QDBusArgument& arg, const TestPolkitSubject& s) {
    arg.beginStructure();
    arg << s.kind << s.details;
    arg.endStructure();
    return arg;
}

inline const QDBusArgument& operator>>(const QDBusArgument& arg, TestPolkitSubject& s) {
    arg.beginStructure();
    arg >> s.kind >> s.details;
    arg.endStructure();
    return arg;
}

namespace {
QString startPrivateDbusDaemon(QProcess& proc) {
    proc.start(QStringLiteral("dbus-daemon"),
               {QStringLiteral("--session"),
                QStringLiteral("--nofork"),
                QStringLiteral("--nopidfile"),
                QStringLiteral("--print-address=1")});
    if (!proc.waitForStarted(4000) || !proc.waitForReadyRead(4000)) {
        return {};
    }
    return QString::fromUtf8(proc.readLine()).trimmed();
}
}  // namespace

// Reusable D-Bus Properties adaptor attached alongside service-specific adaptors on a QObject.
class PropsAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.DBus.Properties")

public:
    std::function<QVariantMap(const QString&)> onGetAll;
    std::function<void(const QString&, const QString&, const QVariant&)> onSet;

    explicit PropsAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    QVariantMap GetAll(const QString& iface) { return onGetAll ? onGetAll(iface) : QVariantMap{}; }
    void Set(const QString& iface, const QString& prop, const QDBusVariant& val) {
        if (onSet) onSet(iface, prop, val.variant());
    }
};

class PolkitAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PolicyKit1.Authority")

public:
    std::function<bool(const QString&)> onCheck;
    QDBusConnection* bus = nullptr;

    explicit PolkitAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void CheckAuthorization(const TestPolkitSubject&,
                            const QString& actionId,
                            const QMap<QString, QString>&,
                            uint,
                            const QString&,
                            const QDBusMessage& msg) {
        const bool authorized = onCheck ? onCheck(actionId) : true;
        QDBusArgument arg;
        arg.beginStructure();
        arg << authorized << false << QMap<QString, QString>{};
        arg.endStructure();
        msg.setDelayedReply(true);
        bus->send(msg.createReply(QVariant::fromValue(arg)));
    }
};

class NmRootAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.NetworkManager")

public:
    QDBusConnection* bus = nullptr;
    std::function<QList<QDBusObjectPath>()> onGetDevices;
    std::function<QDBusObjectPath(const NMSettingsMap&, const QDBusObjectPath&, QString&)> onAddActivate;
    std::function<QDBusObjectPath(const QDBusObjectPath&, const QDBusObjectPath&)> onActivate;
    std::function<void(const QDBusObjectPath&)> onDeactivate;

    explicit NmRootAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    QList<QDBusObjectPath> GetAllDevices() { return onGetDevices ? onGetDevices() : QList<QDBusObjectPath>{}; }
    void AddAndActivateConnection(const NMSettingsMap& cfg,
                                  const QDBusObjectPath&,
                                  const QDBusObjectPath& spec,
                                  const QDBusMessage& msg) {
        QString err;
        const QDBusObjectPath ac = onAddActivate ? onAddActivate(cfg, spec, err) : QDBusObjectPath("/");
        msg.setDelayedReply(true);
        if (!err.isEmpty()) {
            bus->send(msg.createErrorReply(QStringLiteral("org.freedesktop.NetworkManager.InvalidSecret"), err));
        } else {
            bus->send(msg.createReply({QVariant::fromValue(QDBusObjectPath("/Conn/New")),
                                         QVariant::fromValue(ac)}));
        }
    }
    QDBusObjectPath ActivateConnection(const QDBusObjectPath& conn,
                                       const QDBusObjectPath&,
                                       const QDBusObjectPath& spec) {
        return onActivate ? onActivate(conn, spec) : QDBusObjectPath("/Active/1");
    }
    void DeactivateConnection(const QDBusObjectPath& ac) {
        if (onDeactivate) onDeactivate(ac);
    }
};

class NmWifiAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.NetworkManager.Device.Wireless")

public:
    std::function<QList<QDBusObjectPath>()> onGetAps;
    std::function<void()> onScan;

    explicit NmWifiAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    QList<QDBusObjectPath> GetAccessPoints() { return onGetAps ? onGetAps() : QList<QDBusObjectPath>{}; }
    void RequestScan(const QVariantMap&) {
        if (onScan) onScan();
    }
};

class NmSettingsAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.NetworkManager.Settings")

public:
    std::function<QList<QDBusObjectPath>()> onList;
    explicit NmSettingsAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    QList<QDBusObjectPath> ListConnections() { return onList ? onList() : QList<QDBusObjectPath>{}; }
};

class NmConnAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.NetworkManager.Settings.Connection")

public:
    std::function<NMSettingsMap()> onGet;
    std::function<void(const NMSettingsMap&)> onUpdate;
    std::function<void()> onDelete;

    explicit NmConnAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    NMSettingsMap GetSettings() { return onGet ? onGet() : NMSettingsMap{}; }
    void Update(const NMSettingsMap& cfg) {
        if (onUpdate) onUpdate(cfg);
    }
    void Delete() {
        if (onDelete) onDelete();
    }
};

class NmAgentMgrAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.NetworkManager.AgentManager")

public:
    std::function<void(const QString&)> onReg;
    explicit NmAgentMgrAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void RegisterWithCapabilities(const QString&, uint, const QDBusMessage& msg) {
        if (onReg) onReg(msg.service());
    }
    void Register(const QString&, const QDBusMessage& msg) {
        if (onReg) onReg(msg.service());
    }
    void Unregister() {}
};

class BluezObjMgrAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.DBus.ObjectManager")

public:
    ManagedObjectsMap* store = nullptr;
    explicit BluezObjMgrAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    ManagedObjectsMap GetManagedObjects() { return *store; }
};

class BluezAgentMgrAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.AgentManager1")

public:
    QString agentService;
    QString agentPath;
    explicit BluezAgentMgrAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void RegisterAgent(const QDBusObjectPath& agent, const QString&, const QDBusMessage& msg) {
        agentService = msg.service();
        agentPath = agent.path();
    }
    void RequestDefaultAgent(const QDBusObjectPath&) {}
    void UnregisterAgent(const QDBusObjectPath&) {}
};

class BluezAdapterAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Adapter1")

public:
    std::function<void()> onStartDiscovery;
    std::function<void()> onStopDiscovery;
    std::function<void(const QDBusObjectPath&)> onRemove;

    explicit BluezAdapterAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void StartDiscovery() {
        if (onStartDiscovery) onStartDiscovery();
    }
    void StopDiscovery() {
        if (onStopDiscovery) onStopDiscovery();
    }
    void RemoveDevice(const QDBusObjectPath& d) {
        if (onRemove) onRemove(d);
    }
};

class BluezDeviceAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Device1")

public:
    std::function<void(const QDBusMessage&)> onPair;
    std::function<void()> onConnect;
    std::function<void()> onDisconnect;

    explicit BluezDeviceAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void Pair(const QDBusMessage& msg) {
        if (onPair) onPair(msg);
    }
    void Connect() {
        if (onConnect) onConnect();
    }
    void Disconnect() {
        if (onDisconnect) onDisconnect();
    }
};

class MockDbusServerWorker : public QObject {
    Q_OBJECT

public:
    explicit MockDbusServerWorker(QString busAddr)
        : m_busAddr(std::move(busAddr)),
          m_bus(QDBusConnection::connectToBus(m_busAddr, QStringLiteral("mock-server-conn"))) {}

    ~MockDbusServerWorker() override {
        QDBusConnection::disconnectFromBus(QStringLiteral("mock-server-conn"));
    }

public slots:
    void init();
    void setPolkitDenyWifi(bool deny) { m_denyWifi = deny; }
    void unregisterNetworkManager() { m_bus.unregisterService(QStringLiteral("org.freedesktop.NetworkManager")); }
    void reregisterNetworkManager() { m_bus.registerService(QStringLiteral("org.freedesktop.NetworkManager")); }
    void unregisterBluez() { m_bus.unregisterService(QStringLiteral("org.bluez")); }
    void reregisterBluez() { m_bus.registerService(QStringLiteral("org.bluez")); }
    void triggerSecretChallenge();

    QString lastCapturedSecretResult() const { return m_capturedSecret; }

signals:
    void ready();
    void secretChallengeFinished(const QString& result);

private:
    QString m_busAddr;
    QDBusConnection m_bus;
    bool m_denyWifi = false;
    bool m_wifiEnabled = true;
    bool m_scannedExtra = false;
    QString m_activeAp = QStringLiteral("/AP/Home");
    QString m_activeConn = QStringLiteral("/Active/1");
    QString m_activeConnId = QStringLiteral("/Conn/Home");
    QStringList m_savedConns{QStringLiteral("/Conn/Home")};
    QMap<QString, NMSettingsMap> m_connConfigs;
    QString m_nmAgentService;
    QString m_capturedSecret;

    QVariantMap m_apHome, m_apWork, m_apCafe;
    ManagedObjectsMap m_btObjects;
    BluezAgentMgrAdaptor* m_btAgentMgr = nullptr;
};

void MockDbusServerWorker::init() {
    qDBusRegisterMetaType<TestPolkitSubject>();
    qDBusRegisterMetaType<InterfaceMap>();
    qDBusRegisterMetaType<ManagedObjectsMap>();
    qDBusRegisterMetaType<NMSettingsMap>();
    qDBusRegisterMetaType<QMap<QString, QString>>();

    NMSettingsMap homeCfg;
    homeCfg[QStringLiteral("connection")] = {
        {QStringLiteral("id"), QStringLiteral("HomeWiFi")},
        {QStringLiteral("uuid"), QStringLiteral("uuid-home-1")},
        {QStringLiteral("type"), QStringLiteral("802-11-wireless")},
        {QStringLiteral("autoconnect"), true}};
    homeCfg[QStringLiteral("802-11-wireless")] = {{QStringLiteral("ssid"), QByteArray("HomeWiFi")}};
    homeCfg[QStringLiteral("802-11-wireless-security")] = {{QStringLiteral("key-mgmt"), QStringLiteral("wpa-psk")}};
    m_connConfigs.insert(QStringLiteral("/Conn/Home"), homeCfg);

    m_apHome = {{QStringLiteral("Ssid"), QByteArray("HomeWiFi")},
                {QStringLiteral("Strength"), static_cast<uchar>(88)},
                {QStringLiteral("Frequency"), 5180u},
                {QStringLiteral("Flags"), 1u},
                {QStringLiteral("WpaFlags"), 0x100u},
                {QStringLiteral("RsnFlags"), 0x100u}};
    m_apWork = {{QStringLiteral("Ssid"), QByteArray("NovaCorp")},
                {QStringLiteral("Strength"), static_cast<uchar>(72)},
                {QStringLiteral("Frequency"), 5240u},
                {QStringLiteral("Flags"), 1u},
                {QStringLiteral("WpaFlags"), 0u},
                {QStringLiteral("RsnFlags"), 0x100u}};
    m_apCafe = {{QStringLiteral("Ssid"), QByteArray("OpenCafe")},
                {QStringLiteral("Strength"), static_cast<uchar>(54)},
                {QStringLiteral("Frequency"), 2437u},
                {QStringLiteral("Flags"), 0u},
                {QStringLiteral("WpaFlags"), 0u},
                {QStringLiteral("RsnFlags"), 0u}};

    // 1. Polkit Authority
    auto* polkitObj = new QObject(this);
    auto* polkitAdp = new PolkitAdaptor(polkitObj);
    polkitAdp->bus = &m_bus;
    polkitAdp->onCheck = [this](const QString& action) {
        return !(m_denyWifi && action.contains(QStringLiteral("enable-disable-wifi")));
    };
    m_bus.registerObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                         polkitObj, QDBusConnection::ExportAdaptors);
    m_bus.registerService(QStringLiteral("org.freedesktop.PolicyKit1"));

    // 2. NetworkManager Root
    auto* nmObj = new QObject(this);
    auto* nmRootAdp = new NmRootAdaptor(nmObj);
    nmRootAdp->bus = &m_bus;
    nmRootAdp->onGetDevices = []() {
        return QList<QDBusObjectPath>{
            QDBusObjectPath(QStringLiteral("/Devices/wlan0")),
            QDBusObjectPath(QStringLiteral("/Devices/wlan1"))};
    };
    nmRootAdp->onAddActivate = [this](const NMSettingsMap& cfg, const QDBusObjectPath& spec, QString& err) {
        const QString ssid = QString::fromUtf8(cfg.value(QStringLiteral("802-11-wireless")).value(QStringLiteral("ssid")).toByteArray());
        const QString psk = cfg.value(QStringLiteral("802-11-wireless-security")).value(QStringLiteral("psk")).toString();
        if (ssid == QLatin1String("NovaCorp") && psk != QLatin1String("correct-pass")) {
            err = QStringLiteral("Incorrect passphrase");
            return QDBusObjectPath("/");
        }
        m_activeAp = spec.path();
        if (m_activeAp == QLatin1String("/") && ssid == QLatin1String("OpenCafe")) {
            m_activeAp = QStringLiteral("/AP/Cafe");
        }
        m_activeConn = QStringLiteral("/Active/1");
        m_activeConnId = QStringLiteral("/Conn/New");

        // Ensure new profile registered dynamically for forget/autoconnect tests
        NMSettingsMap saved = cfg;
        saved[QStringLiteral("802-11-wireless-security")].remove(QStringLiteral("psk"));
        const bool existed = m_connConfigs.contains(QStringLiteral("/Conn/New"));
        m_connConfigs.insert(QStringLiteral("/Conn/New"), saved);
        if (!existed) {
            m_savedConns.push_back(QStringLiteral("/Conn/New"));
            auto* cObj = new QObject(this);
            auto* cAdp = new NmConnAdaptor(cObj);
            cAdp->onGet = [this]() { return m_connConfigs.value(QStringLiteral("/Conn/New")); };
            cAdp->onUpdate = [this](const NMSettingsMap& updated) { m_connConfigs[QStringLiteral("/Conn/New")] = updated; };
            cAdp->onDelete = [this]() {
                m_savedConns.removeAll(QStringLiteral("/Conn/New"));
                if (m_activeConnId == QLatin1String("/Conn/New")) {
                    m_activeConn.clear();
                    m_activeAp.clear();
                }
            };
            m_bus.registerObject(QStringLiteral("/Conn/New"), cObj, QDBusConnection::ExportAdaptors);
        }
        return QDBusObjectPath(m_activeConn);
    };
    nmRootAdp->onActivate = [this](const QDBusObjectPath& conn, const QDBusObjectPath& spec) {
        m_activeConnId = conn.path();
        m_activeAp = (spec.path().isEmpty() || spec.path() == QLatin1String("/"))
                         ? QStringLiteral("/AP/Home")
                         : spec.path();
        m_activeConn = QStringLiteral("/Active/1");
        return QDBusObjectPath(m_activeConn);
    };
    nmRootAdp->onDeactivate = [this](const QDBusObjectPath&) {
        m_activeConn.clear();
        m_activeAp.clear();
    };
    auto* nmPropsAdp = new PropsAdaptor(nmObj);
    nmPropsAdp->onGetAll = [this](const QString&) -> QVariantMap {
        return {{QStringLiteral("WirelessEnabled"), m_wifiEnabled},
                {QStringLiteral("WirelessHardwareEnabled"), true}};
    };
    nmPropsAdp->onSet = [this](const QString&, const QString& prop, const QVariant& v) {
        if (prop == QLatin1String("WirelessEnabled")) {
            m_wifiEnabled = v.toBool();
            QDBusMessage sig = QDBusMessage::createSignal(QStringLiteral("/org/freedesktop/NetworkManager"),
                                                          QStringLiteral("org.freedesktop.DBus.Properties"),
                                                          QStringLiteral("PropertiesChanged"));
            sig << QStringLiteral("org.freedesktop.NetworkManager")
                << QVariantMap{{QStringLiteral("WirelessEnabled"), m_wifiEnabled}}
                << QStringList{};
            m_bus.send(sig);
        }
    };
    m_bus.registerObject(QStringLiteral("/org/freedesktop/NetworkManager"), nmObj, QDBusConnection::ExportAdaptors);

    // AgentManager
    auto* agentMgrObj = new QObject(this);
    auto* agentMgrAdp = new NmAgentMgrAdaptor(agentMgrObj);
    agentMgrAdp->onReg = [this](const QString& svc) { m_nmAgentService = svc; };
    m_bus.registerObject(QStringLiteral("/org/freedesktop/NetworkManager/AgentManager"),
                         agentMgrObj, QDBusConnection::ExportAdaptors);

    // Devices wlan0 & wlan1
    auto* wlan0 = new QObject(this);
    auto* w0Wifi = new NmWifiAdaptor(wlan0);
    w0Wifi->onGetAps = [this]() {
        QList<QDBusObjectPath> aps{QDBusObjectPath(QStringLiteral("/AP/Home")),
                                   QDBusObjectPath(QStringLiteral("/AP/Work"))};
        if (m_scannedExtra) aps.push_back(QDBusObjectPath(QStringLiteral("/AP/Cafe")));
        return aps;
    };
    w0Wifi->onScan = [this]() { m_scannedExtra = true; };
    auto* w0Props = new PropsAdaptor(wlan0);
    w0Props->onGetAll = [this](const QString& iface) -> QVariantMap {
        if (iface == QLatin1String("org.freedesktop.NetworkManager.Device")) {
            return {{QStringLiteral("DeviceType"), 2u},
                    {QStringLiteral("State"), 100u},
                    {QStringLiteral("Interface"), QStringLiteral("wlan0")},
                    {QStringLiteral("ActiveConnection"), QVariant::fromValue(QDBusObjectPath(m_activeConn.isEmpty() ? QStringLiteral("/") : m_activeConn))},
                    {QStringLiteral("Ip4Config"), QVariant::fromValue(QDBusObjectPath(m_activeConn.isEmpty() ? QStringLiteral("/") : QStringLiteral("/IP4/1")))},
                    {QStringLiteral("Ip6Config"), QVariant::fromValue(QDBusObjectPath(m_activeConn.isEmpty() ? QStringLiteral("/") : QStringLiteral("/IP6/1")))}};
        }
        return {{QStringLiteral("ActiveAccessPoint"), QVariant::fromValue(QDBusObjectPath(m_activeAp.isEmpty() ? QStringLiteral("/") : m_activeAp))},
                {QStringLiteral("Bitrate"), 866000u}};
    };
    m_bus.registerObject(QStringLiteral("/Devices/wlan0"), wlan0, QDBusConnection::ExportAdaptors);

    auto* wlan1 = new QObject(this);
    auto* w1Wifi = new NmWifiAdaptor(wlan1);
    w1Wifi->onGetAps = []() { return QList<QDBusObjectPath>{QDBusObjectPath(QStringLiteral("/AP/Cafe"))}; };
    auto* w1Props = new PropsAdaptor(wlan1);
    w1Props->onGetAll = [](const QString& iface) -> QVariantMap {
        if (iface == QLatin1String("org.freedesktop.NetworkManager.Device")) {
            return {{QStringLiteral("DeviceType"), 2u},
                    {QStringLiteral("State"), 30u},
                    {QStringLiteral("Interface"), QStringLiteral("wlan1")},
                    {QStringLiteral("ActiveConnection"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/")))},
                    {QStringLiteral("Ip4Config"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/")))},
                    {QStringLiteral("Ip6Config"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/")))}};
        }
        return {{QStringLiteral("ActiveAccessPoint"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/")))},
                {QStringLiteral("Bitrate"), 0u}};
    };
    m_bus.registerObject(QStringLiteral("/Devices/wlan1"), wlan1, QDBusConnection::ExportAdaptors);

    // AccessPoints
    const auto regAp = [this](const QString& path, const QVariantMap* apMap) {
        auto* o = new QObject(this);
        auto* p = new PropsAdaptor(o);
        p->onGetAll = [apMap](const QString&) { return *apMap; };
        m_bus.registerObject(path, o, QDBusConnection::ExportAdaptors);
    };
    regAp(QStringLiteral("/AP/Home"), &m_apHome);
    regAp(QStringLiteral("/AP/Work"), &m_apWork);
    regAp(QStringLiteral("/AP/Cafe"), &m_apCafe);

    // Settings & /Conn/Home
    auto* setObj = new QObject(this);
    auto* setAdp = new NmSettingsAdaptor(setObj);
    setAdp->onList = [this]() {
        QList<QDBusObjectPath> l;
        for (const QString& p : m_savedConns) l.push_back(QDBusObjectPath(p));
        return l;
    };
    m_bus.registerObject(QStringLiteral("/org/freedesktop/NetworkManager/Settings"), setObj, QDBusConnection::ExportAdaptors);

    auto* chObj = new QObject(this);
    auto* chAdp = new NmConnAdaptor(chObj);
    chAdp->onGet = [this]() { return m_connConfigs.value(QStringLiteral("/Conn/Home")); };
    chAdp->onUpdate = [this](const NMSettingsMap& u) { m_connConfigs[QStringLiteral("/Conn/Home")] = u; };
    chAdp->onDelete = [this]() { m_savedConns.removeAll(QStringLiteral("/Conn/Home")); };
    m_bus.registerObject(QStringLiteral("/Conn/Home"), chObj, QDBusConnection::ExportAdaptors);

    // ActiveConnection, IP4Config, IP6Config
    auto* acObj = new QObject(this);
    auto* acProps = new PropsAdaptor(acObj);
    acProps->onGetAll = [this](const QString&) -> QVariantMap {
        return {{QStringLiteral("Id"), QStringLiteral("HomeWiFi")},
                {QStringLiteral("Connection"), QVariant::fromValue(QDBusObjectPath(m_activeConnId))}};
    };
    m_bus.registerObject(QStringLiteral("/Active/1"), acObj, QDBusConnection::ExportAdaptors);

    auto* ip4Obj = new QObject(this);
    auto* ip4Props = new PropsAdaptor(ip4Obj);
    ip4Props->onGetAll = [](const QString&) -> QVariantMap {
        QList<QVariantMap> addrs{{{QStringLiteral("address"), QStringLiteral("192.168.10.42")}, {QStringLiteral("prefix"), 24u}}};
        QList<QVariantMap> nss{{{QStringLiteral("address"), QStringLiteral("1.1.1.1")}}, {{QStringLiteral("address"), QStringLiteral("9.9.9.9")}}};
        return {{QStringLiteral("AddressData"), QVariant::fromValue(addrs)},
                {QStringLiteral("Gateway"), QStringLiteral("192.168.10.1")},
                {QStringLiteral("NameserverData"), QVariant::fromValue(nss)}};
    };
    m_bus.registerObject(QStringLiteral("/IP4/1"), ip4Obj, QDBusConnection::ExportAdaptors);

    auto* ip6Obj = new QObject(this);
    auto* ip6Props = new PropsAdaptor(ip6Obj);
    ip6Props->onGetAll = [](const QString&) -> QVariantMap {
        QList<QVariantMap> addrs{{{QStringLiteral("address"), QStringLiteral("fd00::42")}, {QStringLiteral("prefix"), 64u}}};
        return {{QStringLiteral("AddressData"), QVariant::fromValue(addrs)}};
    };
    m_bus.registerObject(QStringLiteral("/IP6/1"), ip6Obj, QDBusConnection::ExportAdaptors);

    m_bus.registerService(QStringLiteral("org.freedesktop.NetworkManager"));

    // 3. BlueZ Objects (hci0 + hci1 + dev)
    m_btObjects[QDBusObjectPath(QStringLiteral("/org/bluez/hci0"))] = {
        {QStringLiteral("org.bluez.Adapter1"),
         {{QStringLiteral("Name"), QStringLiteral("hci0")},
          {QStringLiteral("Alias"), QStringLiteral("Nova BT 5.3")},
          {QStringLiteral("Address"), QStringLiteral("00:1A:7D:DA:71:13")},
          {QStringLiteral("Powered"), true},
          {QStringLiteral("Discovering"), false}}}};
    m_btObjects[QDBusObjectPath(QStringLiteral("/org/bluez/hci1"))] = {
        {QStringLiteral("org.bluez.Adapter1"),
         {{QStringLiteral("Name"), QStringLiteral("hci1")},
          {QStringLiteral("Alias"), QStringLiteral("USB Dongle")},
          {QStringLiteral("Address"), QStringLiteral("00:1A:7D:DA:71:99")},
          {QStringLiteral("Powered"), true},
          {QStringLiteral("Discovering"), false}}}};

    auto* btRootObj = new QObject(this);
    auto* btObjMgr = new BluezObjMgrAdaptor(btRootObj);
    btObjMgr->store = &m_btObjects;
    m_bus.registerObject(QStringLiteral("/"), btRootObj, QDBusConnection::ExportAdaptors);

    auto* btMgrObj = new QObject(this);
    m_btAgentMgr = new BluezAgentMgrAdaptor(btMgrObj);
    m_bus.registerObject(QStringLiteral("/org/bluez"), btMgrObj, QDBusConnection::ExportAdaptors);

    // Pairable device registered upfront on discovery trigger
    const auto regBtDevice = [this](const QString& devPath) {
        auto* devObj = new QObject(this);
        auto* devAdp = new BluezDeviceAdaptor(devObj);
        devAdp->onPair = [this, devPath](const QDBusMessage& msg) {
            msg.setDelayedReply(true);
            QDBusMessage call = QDBusMessage::createMethodCall(
                m_btAgentMgr->agentService,
                m_btAgentMgr->agentPath,
                QStringLiteral("org.bluez.Agent1"),
                QStringLiteral("RequestConfirmation"));
            call << QVariant::fromValue(QDBusObjectPath(devPath)) << static_cast<uint>(482910);
            auto* w = new QDBusPendingCallWatcher(m_bus.asyncCall(call, 5000), this);
            connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, msg, devPath]() {
                if (w->isError()) {
                    m_bus.send(msg.createErrorReply(QStringLiteral("org.bluez.Error.Rejected"), w->error().message()));
                } else {
                    m_btObjects[QDBusObjectPath(devPath)][QStringLiteral("org.bluez.Device1")][QStringLiteral("Paired")] = true;
                    m_bus.send(msg.createReply());
                }
                w->deleteLater();
            });
        };
        devAdp->onConnect = [this, devPath]() {
            m_btObjects[QDBusObjectPath(devPath)][QStringLiteral("org.bluez.Device1")][QStringLiteral("Connected")] = true;
        };
        devAdp->onDisconnect = [this, devPath]() {
            m_btObjects[QDBusObjectPath(devPath)][QStringLiteral("org.bluez.Device1")][QStringLiteral("Connected")] = false;
        };
        auto* devProps = new PropsAdaptor(devObj);
        devProps->onSet = [this, devPath](const QString& iface, const QString& prop, const QVariant& v) {
            if (iface == QLatin1String("org.bluez.Device1")) {
                m_btObjects[QDBusObjectPath(devPath)][iface][prop] = v;
            }
        };
        m_bus.registerObject(devPath, devObj, QDBusConnection::ExportAdaptors);
    };

    const QString devPath = QStringLiteral("/org/bluez/hci0/dev_11_22_33_44_55_66");
    regBtDevice(devPath);

    const auto regBtAdapter = [this, devPath](const QString& adpPath) {
        auto* obj = new QObject(this);
        auto* adp = new BluezAdapterAdaptor(obj);
        adp->onStartDiscovery = [this, adpPath, devPath]() {
            m_btObjects[QDBusObjectPath(adpPath)][QStringLiteral("org.bluez.Adapter1")][QStringLiteral("Discovering")] = true;
            if (adpPath == QLatin1String("/org/bluez/hci0") && !m_btObjects.contains(QDBusObjectPath(devPath))) {
                m_btObjects[QDBusObjectPath(devPath)] = {
                    {QStringLiteral("org.bluez.Device1"),
                     {{QStringLiteral("Adapter"), QVariant::fromValue(QDBusObjectPath(adpPath))},
                      {QStringLiteral("Address"), QStringLiteral("11:22:33:44:55:66")},
                      {QStringLiteral("Name"), QStringLiteral("Nova Studio Buds")},
                      {QStringLiteral("Icon"), QStringLiteral("audio-headset")},
                      {QStringLiteral("Paired"), false},
                      {QStringLiteral("Trusted"), false},
                      {QStringLiteral("Connected"), false},
                      {QStringLiteral("RSSI"), -52}}},
                    {QStringLiteral("org.bluez.Battery1"),
                     {{QStringLiteral("Percentage"), static_cast<uchar>(85)}}}};
            }
        };
        adp->onStopDiscovery = [this, adpPath]() {
            m_btObjects[QDBusObjectPath(adpPath)][QStringLiteral("org.bluez.Adapter1")][QStringLiteral("Discovering")] = false;
        };
        adp->onRemove = [this](const QDBusObjectPath& d) { m_btObjects.remove(d); };
        auto* props = new PropsAdaptor(obj);
        props->onSet = [this, adpPath](const QString& iface, const QString& prop, const QVariant& v) {
            m_btObjects[QDBusObjectPath(adpPath)][iface][prop] = v;
        };
        m_bus.registerObject(adpPath, obj, QDBusConnection::ExportAdaptors);
    };
    regBtAdapter(QStringLiteral("/org/bluez/hci0"));
    regBtAdapter(QStringLiteral("/org/bluez/hci1"));

    m_bus.registerService(QStringLiteral("org.bluez"));
    emit ready();
}

void MockDbusServerWorker::triggerSecretChallenge() {
    NMSettingsMap req;
    req[QStringLiteral("connection")] = {{QStringLiteral("id"), QStringLiteral("NovaCorp")}};
    req[QStringLiteral("802-11-wireless")] = {{QStringLiteral("ssid"), QByteArray("NovaCorp")}};

    QDBusMessage call = QDBusMessage::createMethodCall(
        m_nmAgentService,
        QStringLiteral("/org/freedesktop/NetworkManager/SecretAgent"),
        QStringLiteral("org.freedesktop.NetworkManager.SecretAgent"),
        QStringLiteral("GetSecrets"));
    call << QVariant::fromValue(req)
         << QVariant::fromValue(QDBusObjectPath(QStringLiteral("/Conn/Work")))
         << QStringLiteral("802-11-wireless-security")
         << QStringList{}
         << static_cast<uint>(1);

    auto* w = new QDBusPendingCallWatcher(m_bus.asyncCall(call, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w]() {
        if (w->isError()) {
            m_capturedSecret = QStringLiteral("ERROR:") + w->error().name();
        } else {
            const auto args = w->reply().arguments();
            m_capturedSecret = !args.isEmpty() ? QStringLiteral("DELIVERED") : QStringLiteral("EMPTY");
        }
        emit secretChallengeFinished(m_capturedSecret);
        w->deleteLater();
    });
}

class WifiBluetoothTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        m_busAddr = startPrivateDbusDaemon(m_dbusDaemon);
        QVERIFY2(!m_busAddr.isEmpty(), "Isolated dbus-daemon failed to start");

        m_workerThread = new QThread(this);
        m_worker = new MockDbusServerWorker(m_busAddr);
        m_worker->moveToThread(m_workerThread);
        connect(m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);

        QSignalSpy readySpy(m_worker, &MockDbusServerWorker::ready);
        m_workerThread->start();
        QMetaObject::invokeMethod(m_worker, &MockDbusServerWorker::init, Qt::QueuedConnection);
        QVERIFY(readySpy.wait(4000));
    }

    void cleanupTestCase() {
        m_workerThread->quit();
        m_workerThread->wait(3000);
        if (m_dbusDaemon.state() != QProcess::NotRunning) {
            m_dbusDaemon.terminate();
            m_dbusDaemon.waitForFinished(2000);
        }
    }

    void wifiScanConnectDetailsForgetAndRecovery() {
        const QDBusConnection clientBus =
            QDBusConnection::connectToBus(m_busAddr, QStringLiteral("client-wifi-bus"));
        QVERIFY(clientBus.isConnected());

        nova::settings::PolkitHelper polkit(clientBus);
        QVERIFY(polkit.isPolkitAvailable());

        nova::settings::NetworkManagerBackend nm(clientBus, &polkit);
        QVERIFY(nm.isAvailable());
        QVERIFY(nm.isWifiEnabled());
        QVERIFY(nm.isSecretAgentRegistered());
        QCOMPARE(nm.wifiDevices().size(), 2);
        QCOMPARE(nm.networks().size(), 2);
        QCOMPARE(nm.savedConnections().size(), 1);
        QCOMPARE(nm.currentConnection().value(QStringLiteral("ssid")).toString(), QStringLiteral("HomeWiFi"));
        QCOMPARE(nm.currentConnection().value(QStringLiteral("ipv4")).toString(), QStringLiteral("192.168.10.42/24"));
        QCOMPARE(nm.currentConnection().value(QStringLiteral("gateway")).toString(), QStringLiteral("192.168.10.1"));
        QCOMPARE(nm.currentConnection().value(QStringLiteral("speedText")).toString(), QStringLiteral("866 Mb/s"));

        // Scan adds OpenCafe AP
        QVERIFY(nm.requestScan());
        QCOMPARE(nm.networks().size(), 3);

        // Wrong Wi-Fi passphrase must surface clear error
        QVERIFY(!nm.connectToNetwork(QStringLiteral("NovaCorp"),
                                     QStringLiteral("/AP/Work"),
                                     QString(),
                                     QStringLiteral("WPA2"),
                                     QStringLiteral("wrong-pass")));
        QVERIFY(!nm.lastError().isEmpty());

        // Valid WPA2 passphrase connects & creates saved connection profile
        QVERIFY(nm.connectToNetwork(QStringLiteral("NovaCorp"),
                                    QStringLiteral("/AP/Work"),
                                    QString(),
                                    QStringLiteral("WPA2"),
                                    QStringLiteral("correct-pass")));
        QCOMPARE(nm.currentConnection().value(QStringLiteral("ssid")).toString(), QStringLiteral("NovaCorp"));
        QCOMPARE(nm.savedConnections().size(), 2);

        // Update auto-connect on new saved connection & forget it
        const QString newConnPath = nm.savedConnections().at(1).toMap().value(QStringLiteral("connectionPath")).toString();
        QVERIFY(nm.setAutoConnect(newConnPath, false));
        QCOMPARE(nm.savedConnections().at(1).toMap().value(QStringLiteral("autoConnect")).toBool(), false);
        QVERIFY(nm.forgetConnection(newConnPath));
        QCOMPARE(nm.savedConnections().size(), 1);

        // SecretAgent interactive challenge test
        QSignalSpy secSpy(m_worker, &MockDbusServerWorker::secretChallengeFinished);
        QMetaObject::invokeMethod(m_worker, &MockDbusServerWorker::triggerSecretChallenge, Qt::QueuedConnection);
        QTRY_VERIFY_WITH_TIMEOUT(nm.hasPendingSecretRequest(), 3000);
        QCOMPARE(nm.pendingSecretSsid(), QStringLiteral("NovaCorp"));
        nm.respondSecretPrompt(QStringLiteral("transient-secret"), true);
        QTRY_COMPARE_WITH_TIMEOUT(secSpy.count(), 1, 3000);
        QCOMPARE(secSpy.at(0).at(0).toString(), QStringLiteral("DELIVERED"));

        // Switch to secondary Wi-Fi interface wlan1
        const QString wlan1Path = nm.wifiDevices().at(1).toMap().value(QStringLiteral("objectPath")).toString();
        nm.selectWifiDevice(wlan1Path);
        QCOMPARE(nm.networks().size(), 1);
        QCOMPARE(nm.networks().at(0).toMap().value(QStringLiteral("ssid")).toString(), QStringLiteral("OpenCafe"));

        // Open network connect & disconnect
        QVERIFY(nm.connectToNetwork(QStringLiteral("OpenCafe"),
                                    QStringLiteral("/AP/Cafe"),
                                    QString(),
                                    QStringLiteral("Open"),
                                    QString()));

        // Polkit denial blocks radio toggle safely
        QMetaObject::invokeMethod(m_worker, "setPolkitDenyWifi", Qt::BlockingQueuedConnection, Q_ARG(bool, true));
        QVERIFY(!nm.setWifiEnabled(false));
        QVERIFY(nm.lastError().contains(QStringLiteral("Polkit")));
        QMetaObject::invokeMethod(m_worker, "setPolkitDenyWifi", Qt::BlockingQueuedConnection, Q_ARG(bool, false));
        QVERIFY(nm.setWifiEnabled(false));
        QVERIFY(!nm.isWifiEnabled());

        // Service restart interruption & recovery
        QMetaObject::invokeMethod(m_worker, &MockDbusServerWorker::unregisterNetworkManager, Qt::QueuedConnection);
        QTRY_VERIFY_WITH_TIMEOUT(!nm.isAvailable(), 3000);
        QMetaObject::invokeMethod(m_worker, &MockDbusServerWorker::reregisterNetworkManager, Qt::QueuedConnection);
        QTRY_VERIFY_WITH_TIMEOUT(nm.isAvailable(), 3000);

        QDBusConnection::disconnectFromBus(QStringLiteral("client-wifi-bus"));
    }

    void bluetoothDiscoveryPairingBatteryAndRecovery() {
        const QDBusConnection clientBus =
            QDBusConnection::connectToBus(m_busAddr, QStringLiteral("client-bt-bus"));
        QVERIFY(clientBus.isConnected());

        nova::settings::BluetoothBackend bt(clientBus);
        QVERIFY(bt.isAvailable());
        QVERIFY(bt.isPowered());
        QVERIFY(bt.isAgentRegistered());
        QCOMPARE(bt.adapters().size(), 2);

        // Discover Nova Studio Buds (Audio, RSSI -52, Battery 85%)
        QVERIFY(bt.startDiscovery());
        QVERIFY(bt.isDiscovering());
        QCOMPARE(bt.nearbyDevices().size(), 1);
        const QVariantMap buds = bt.nearbyDevices().at(0).toMap();
        QCOMPARE(buds.value(QStringLiteral("name")).toString(), QStringLiteral("Nova Studio Buds"));
        QCOMPARE(buds.value(QStringLiteral("category")).toString(), QStringLiteral("Audio"));
        QCOMPARE(buds.value(QStringLiteral("batteryPercent")).toInt(), 85);
        QCOMPARE(buds.value(QStringLiteral("rssi")).toInt(), -52);
        QVERIFY(bt.stopDiscovery());

        // Pair with live async D-Bus Agent1 RequestConfirmation passkey dialog
        const QString devPath = buds.value(QStringLiteral("objectPath")).toString();
        bool confirmedPasskey = false;
        QObject::connect(&bt, &nova::settings::BluetoothBackend::pairingPromptChanged, &bt, [&]() {
            if (bt.isPairingPromptVisible()) {
                QCOMPARE(bt.pairingPasskey(), QStringLiteral("482910"));
                confirmedPasskey = true;
                bt.respondPairingPrompt(true);
            }
        });
        QVERIFY(bt.pairDevice(devPath));
        QTRY_VERIFY_WITH_TIMEOUT(confirmedPasskey && bt.pairedDevices().size() == 1, 4000);

        // Connect, inspect battery details, disconnect, then forget
        QVERIFY(bt.connectDevice(devPath));
        QCOMPARE(bt.connectedDevices().size(), 1);
        bt.inspectDevice(devPath);
        QCOMPARE(bt.selectedDevice().value(QStringLiteral("batteryPercent")).toInt(), 85);

        QVERIFY(bt.disconnectDevice(devPath));
        QCOMPARE(bt.connectedDevices().size(), 0);
        QCOMPARE(bt.pairedDevices().size(), 1);

        QVERIFY(bt.removeDevice(devPath));
        QCOMPARE(bt.pairedDevices().size(), 0);
        QCOMPARE(bt.nearbyDevices().size(), 0);

        // Powered-off error handling
        QVERIFY(bt.setPowered(false));
        QVERIFY(!bt.isPowered());
        QVERIFY(!bt.startDiscovery());
        QVERIFY(!bt.lastError().isEmpty());

        // Multi-adapter switching & BlueZ service restart recovery
        const QString hci1Path = bt.adapters().at(1).toMap().value(QStringLiteral("objectPath")).toString();
        bt.selectAdapter(hci1Path);
        QVERIFY(bt.isPowered());

        QMetaObject::invokeMethod(m_worker, &MockDbusServerWorker::unregisterBluez, Qt::QueuedConnection);
        QTRY_VERIFY_WITH_TIMEOUT(!bt.isAvailable(), 3000);
        QMetaObject::invokeMethod(m_worker, &MockDbusServerWorker::reregisterBluez, Qt::QueuedConnection);
        QTRY_VERIFY_WITH_TIMEOUT(bt.isAvailable(), 3000);

        QDBusConnection::disconnectFromBus(QStringLiteral("client-bt-bus"));
    }

private:
    QProcess m_dbusDaemon;
    QString m_busAddr;
    QThread* m_workerThread = nullptr;
    MockDbusServerWorker* m_worker = nullptr;
};

QTEST_MAIN(WifiBluetoothTest)
#include "tst_wifi_bluetooth.moc"
