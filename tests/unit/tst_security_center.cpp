#include <QtTest>

#include <QDBusAbstractAdaptor>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QFile>
#include <QMap>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "SecurityClient.h"
#include "SecurityService.h"

namespace {
struct SecurityPolkitSubject {
    QString kind;
    QVariantMap details;
};
}  // namespace

using TestInnerZoneMap = QMap<QString, QStringList>;
using TestZoneMap = QMap<QString, TestInnerZoneMap>;

Q_DECLARE_METATYPE(SecurityPolkitSubject)
Q_DECLARE_METATYPE(TestInnerZoneMap)
Q_DECLARE_METATYPE(TestZoneMap)

inline QDBusArgument& operator<<(QDBusArgument& arg, const SecurityPolkitSubject& s) {
    arg.beginStructure();
    arg << s.kind << s.details;
    arg.endStructure();
    return arg;
}

inline const QDBusArgument& operator>>(const QDBusArgument& arg, SecurityPolkitSubject& s) {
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

class SecMockPolkitAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PolicyKit1.Authority")

public:
    QDBusConnection* bus = nullptr;
    bool denySecurityAction = false;
    bool returnChallenge = false;

    explicit SecMockPolkitAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void CheckAuthorization(const SecurityPolkitSubject&,
                            const QString& actionId,
                            const QMap<QString, QString>&,
                            uint,
                            const QString&,
                            const QDBusMessage& msg) {
        const bool authorized =
            !returnChallenge && !(denySecurityAction && actionId == QLatin1String("org.novaos.security.firewall-configure"));
        QDBusArgument arg;
        arg.beginStructure();
        arg << authorized << returnChallenge << QMap<QString, QString>{};
        arg.endStructure();
        msg.setDelayedReply(true);
        bus->send(msg.createReply(QVariant::fromValue(arg)));
    }
};

class SecMockFirewallRootAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.fedoraproject.FirewallD1")

public:
    explicit SecMockFirewallRootAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    QString getDefaultZone() const { return QStringLiteral("FedoraWorkstation"); }
};

class SecMockFirewallZoneAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.fedoraproject.FirewallD1.zone")

public:
    explicit SecMockFirewallZoneAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    TestZoneMap getActiveZones() const {
        TestZoneMap out;
        TestInnerZoneMap props;
        props.insert(QStringLiteral("interfaces"), {QStringLiteral("wlp2s0")});
        props.insert(QStringLiteral("sources"), {});
        out.insert(QStringLiteral("FedoraWorkstation"), props);
        return out;
    }

    QStringList getServices(const QString& zone) const {
        if (zone == QLatin1String("FedoraWorkstation")) {
            return {QStringLiteral("ssh"), QStringLiteral("mdns")};
        }
        return {};
    }

    QList<QStringList> getPorts(const QString& zone) const {
        if (zone == QLatin1String("FedoraWorkstation")) {
            return {{QStringLiteral("8443"), QStringLiteral("tcp")}};
        }
        return {};
    }
};

class SecMockPortalAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Desktop")

public:
    explicit SecMockPortalAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}
};

class SecMalformedFirewallRootAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.fedoraproject.FirewallD1")

public:
    QString defaultZone{QStringLiteral("public")};
    explicit SecMalformedFirewallRootAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    QString getDefaultZone() const { return defaultZone; }
};

class SecMalformedFirewallZoneAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.fedoraproject.FirewallD1.zone")

public:
    explicit SecMalformedFirewallZoneAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    QString getActiveZones() const { return QStringLiteral("CORRUPT_NOT_A_MAP"); }
    QStringList getServices(const QString&) const { return {}; }
    QString getPorts(const QString&) const { return QStringLiteral("CORRUPT_NOT_PORTS"); }
};

class SecurityCenterTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        qRegisterMetaType<SecurityPolkitSubject>();
        qDBusRegisterMetaType<SecurityPolkitSubject>();
        qRegisterMetaType<TestInnerZoneMap>();
        qDBusRegisterMetaType<TestInnerZoneMap>();
        qRegisterMetaType<TestZoneMap>();
        qDBusRegisterMetaType<TestZoneMap>();
        qRegisterMetaType<QList<QStringList>>();
        qDBusRegisterMetaType<QList<QStringList>>();
    }

    void assessesSecurityAndOverlaysDbusServices() {
        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }

        const QString busName = QStringLiteral("nova_sec_test_bus");
        QDBusConnection bus = QDBusConnection::connectToBus(busAddr, busName);
        QVERIFY(bus.isConnected());

        // Mock Polkit Authority
        QObject polkitHost;
        auto* polkitAdaptor = new SecMockPolkitAdaptor(&polkitHost);
        polkitAdaptor->bus = &bus;
        QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                   &polkitHost,
                                   QDBusConnection::ExportAdaptors));
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.PolicyKit1")));

        // Mock FirewallD1
        QObject fwHost;
        new SecMockFirewallRootAdaptor(&fwHost);
        new SecMockFirewallZoneAdaptor(&fwHost);
        QVERIFY(bus.registerObject(QStringLiteral("/org/fedoraproject/FirewallD1"),
                                   &fwHost,
                                   QDBusConnection::ExportAdaptors));
        QVERIFY(bus.registerService(QStringLiteral("org.fedoraproject.FirewallD1")));

        // Mock XDG Desktop Portal
        QObject portalHost;
        new SecMockPortalAdaptor(&portalHost);
        QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/portal/desktop"),
                                   &portalHost,
                                   QDBusConnection::ExportAdaptors));
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.portal.Desktop")));

        // Start real SecurityService backed by nova-securityd
        nova::security::SecurityService service(bus, bus);
        QVERIFY(service.startService(QStringLiteral("org.novaos.Security1")));

        // Duplicate instance ownership check
        nova::security::SecurityService duplicate(bus, bus);
        QVERIFY(!duplicate.startService(QStringLiteral("org.novaos.Security1")));

        nova::security::SecurityClient client(bus, false);
        QSignalSpy spy(&client, &nova::security::SecurityClient::assessmentUpdated);
        if (!client.isServiceAvailable() || client.totalChecks() == 0) {
            QVERIFY(spy.wait(12000));
        }
        QTRY_VERIFY_WITH_TIMEOUT(client.isServiceAvailable() && client.totalChecks() > 0, 12000);

        QCOMPARE(client.lastError(), QString());
        QVERIFY(!client.assessedAt().isEmpty());
        const int tallied = client.enabledCount() + client.warningCount() + client.disabledCount() +
                            client.unavailableCount() + client.unsupportedCount() +
                            client.permissionDeniedCount();
        QCOMPARE(tallied, client.totalChecks());

        // Real SELinux + detection source present
        QVERIFY(!client.selinuxState().isEmpty());
        QVERIFY(!client.selinuxSource().isEmpty());
        QVERIFY(!client.avcState().isEmpty());

        // FirewallD1 D-Bus overlay verified
        QCOMPARE(client.firewallState(), QStringLiteral("Enabled"));
        QVERIFY(client.firewallRunning());
        QCOMPARE(client.firewallDefaultZone(), QStringLiteral("FedoraWorkstation"));
        QCOMPARE(client.firewallSource(), QStringLiteral("org.fedoraproject.FirewallD1 (D-Bus)"));
        QVERIFY(client.firewallInterfaces().contains(QStringLiteral("wlp2s0 (FedoraWorkstation)")));
        QVERIFY(client.firewallServices().contains(QStringLiteral("ssh")));
        QVERIFY(client.firewallPorts().contains(QStringLiteral("8443/tcp")));

        // XDG Desktop Portal + Polkit active
        QCOMPARE(client.portalState(), QStringLiteral("Enabled"));
        QVERIFY(client.polkitAvailable());

        // Invalid & Polkit action checks
        QDBusInterface secIface(QStringLiteral("org.novaos.Security1"),
                                QStringLiteral("/org/novaos/Security"),
                                QStringLiteral("org.novaos.Security1"),
                                bus);

        QDBusReply<QString> badReply =
            secIface.call(QStringLiteral("PrepareSecurityAction"), QStringLiteral("invalid-op"));
        QVERIFY(!badReply.isValid());
        QCOMPARE(badReply.error().name(), QStringLiteral("org.novaos.Security1.Error.InvalidAction"));

        QDBusReply<QString> emptyReply =
            secIface.call(QStringLiteral("PrepareSecurityAction"), QString());
        QVERIFY(!emptyReply.isValid());
        QCOMPARE(emptyReply.error().name(), QStringLiteral("org.novaos.Security1.Error.InvalidAction"));

        QDBusReply<QString> injReply = secIface.call(
            QStringLiteral("PrepareSecurityAction"),
            QStringLiteral("org.novaos.security.firewall-configure; touch /tmp/x"));
        QVERIFY(!injReply.isValid());
        QCOMPARE(injReply.error().name(), QStringLiteral("org.novaos.Security1.Error.InvalidAction"));

        QDBusReply<QString> okReply = secIface.call(
            QStringLiteral("PrepareSecurityAction"), QStringLiteral("org.novaos.security.firewall-configure"));
        QVERIFY(okReply.isValid());
        QVERIFY(okReply.value().contains(QStringLiteral("read-only")));

        polkitAdaptor->denySecurityAction = true;
        QDBusReply<QString> deniedReply = secIface.call(
            QStringLiteral("PrepareSecurityAction"), QStringLiteral("org.novaos.security.firewall-configure"));
        QVERIFY(!deniedReply.isValid());
        QCOMPARE(deniedReply.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));

        // Disconnect & Reconnect recovery
        service.stopService();
        QTRY_VERIFY_WITH_TIMEOUT(!client.isServiceAvailable(), 4000);
        QVERIFY(!client.lastError().isEmpty());

        QVERIFY(service.startService(QStringLiteral("org.novaos.Security1")));
        QTRY_VERIFY_WITH_TIMEOUT(client.isServiceAvailable() && client.totalChecks() > 0, 12000);

        service.stopService();
        QDBusConnection::disconnectFromBus(busName);
        dbusProc.terminate();
        if (!dbusProc.waitForFinished(1500)) {
            dbusProc.kill();
            dbusProc.waitForFinished(500);
        }
    }

    void handlesMalformedWorkerOutputWithoutCrashing() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString fakeBin = tempDir.filePath(QStringLiteral("bad-securityd.sh"));
        QFile f(fakeBin);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("#!/bin/sh\nwhile IFS= read -r cmd; do echo \"NOT_VALID_JSON\"; done\n");
        f.close();
        QVERIFY(QFile::setPermissions(fakeBin,
                                      QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                          QFileDevice::ExeOwner));

        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }
        const QString busName = QStringLiteral("nova_sec_malformed_bus");
        QDBusConnection bus = QDBusConnection::connectToBus(busAddr, busName);
        QVERIFY(bus.isConnected());

        nova::security::SecurityService service(bus, bus, fakeBin);
        QVERIFY(service.startService(QStringLiteral("org.novaos.Security1")));

        const QString payload = service.collectAssessmentJson();
        QCOMPARE(payload, QStringLiteral("{}"));

        nova::security::SecurityClient client(bus, false);
        QTRY_VERIFY_WITH_TIMEOUT(!client.lastError().isEmpty(), 5000);

        service.stopService();
        QDBusConnection::disconnectFromBus(busName);
        dbusProc.terminate();
        dbusProc.waitForFinished(2000);
    }

    void handlesMissingAndMalformedFirewallDbusResponses() {
        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }
        const QString busName = QStringLiteral("nova_sec_fw_edge_bus");
        QDBusConnection bus = QDBusConnection::connectToBus(busAddr, busName);
        QVERIFY(bus.isConnected());

        nova::security::SecurityService service(bus, bus);
        QVERIFY(service.startService(QStringLiteral("org.novaos.Security1")));

        // 1. Missing org.fedoraproject.FirewallD1: must not falsely report Enabled or running.
        nova::security::SecurityClient client(bus, false);
        QTRY_VERIFY_WITH_TIMEOUT(client.isServiceAvailable() && client.totalChecks() > 0, 12000);
        QVERIFY(!client.firewallRunning());
        QVERIFY(client.firewallState() != QLatin1String("Enabled"));

        // 2. Malformed org.fedoraproject.FirewallD1 signature/payload -> Warning, never Enabled.
        QObject malformedFwHost;
        auto* rootAdaptor = new SecMalformedFirewallRootAdaptor(&malformedFwHost);
        new SecMalformedFirewallZoneAdaptor(&malformedFwHost);
        QVERIFY(bus.registerObject(QStringLiteral("/org/fedoraproject/FirewallD1"),
                                   &malformedFwHost,
                                   QDBusConnection::ExportAdaptors));
        QVERIFY(bus.registerService(QStringLiteral("org.fedoraproject.FirewallD1")));

        client.refreshNow();
        QTRY_VERIFY_WITH_TIMEOUT(client.firewallState() == QLatin1String("Warning"), 7000);
        QVERIFY(!client.firewallRunning());

        // Also verify empty defaultZone from FirewallD1 produces Warning.
        rootAdaptor->defaultZone.clear();
        client.refreshNow();
        QTRY_VERIFY_WITH_TIMEOUT(
            !client.isBusy() && client.firewallState() == QLatin1String("Warning"), 7000);
        QVERIFY(!client.firewallRunning());

        service.stopService();
        QDBusConnection::disconnectFromBus(busName);
        dbusProc.terminate();
        if (!dbusProc.waitForFinished(1500)) {
            dbusProc.kill();
            dbusProc.waitForFinished(500);
        }
    }

    void handlesWorkerTimeoutWithoutHanging() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString slowBin = tempDir.filePath(QStringLiteral("slow-securityd.sh"));
        QFile f(slowBin);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("#!/bin/sh\nwhile IFS= read -r cmd; do sleep 5; done\n");
        f.close();
        QVERIFY(QFile::setPermissions(slowBin,
                                      QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                          QFileDevice::ExeOwner));

        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }
        const QString busName = QStringLiteral("nova_sec_timeout_bus");
        QDBusConnection bus = QDBusConnection::connectToBus(busAddr, busName);
        QVERIFY(bus.isConnected());

        nova::security::SecurityService service(bus, bus, slowBin);
        service.setWorkerTimeoutMs(250);
        QVERIFY(service.startService(QStringLiteral("org.novaos.Security1")));

        QElapsedTimer elapsed;
        elapsed.start();
        const QString payload = service.collectAssessmentJson();
        QCOMPARE(payload, QStringLiteral("{}"));
        QVERIFY(elapsed.elapsed() < 2000);

        service.stopService();
        QDBusConnection::disconnectFromBus(busName);
        dbusProc.terminate();
        if (!dbusProc.waitForFinished(1500)) {
            dbusProc.kill();
            dbusProc.waitForFinished(500);
        }
    }

    void enforcesFailClosedPolkitStatesAndCallerIdentity() {
        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }
        const QString busName = QStringLiteral("nova_sec_polkit_bus");
        QDBusConnection bus = QDBusConnection::connectToBus(busAddr, busName);
        QVERIFY(bus.isConnected());

        QObject polkitHost;
        auto* polkitAdaptor = new SecMockPolkitAdaptor(&polkitHost);
        polkitAdaptor->bus = &bus;
        QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                   &polkitHost,
                                   QDBusConnection::ExportAdaptors));
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.PolicyKit1")));

        nova::security::SecurityService service(bus, bus);
        QVERIFY(service.startService(QStringLiteral("org.novaos.Security1")));

        QDBusInterface iface(QStringLiteral("org.novaos.Security1"),
                             QStringLiteral("/org/novaos/Security"),
                             QStringLiteral("org.novaos.Security1"),
                             bus);

        // Authorized passes
        QDBusReply<QString> okReply = iface.call(
            QStringLiteral("PrepareSecurityAction"), QStringLiteral("org.novaos.security.firewall-configure"));
        QVERIFY(okReply.isValid());

        // NeedsAuthOrAuthorized (isAuthorized=false, isChallenge=true) must FAIL CLOSED
        polkitAdaptor->returnChallenge = true;
        QDBusReply<QString> chalReply = iface.call(
            QStringLiteral("PrepareSecurityAction"), QStringLiteral("org.novaos.security.firewall-configure"));
        QVERIFY(!chalReply.isValid());
        QCOMPARE(chalReply.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));

        // ServiceUnavailable must FAIL CLOSED
        polkitAdaptor->returnChallenge = false;
        bus.unregisterService(QStringLiteral("org.freedesktop.PolicyKit1"));
        QDBusReply<QString> unavailReply = iface.call(
            QStringLiteral("PrepareSecurityAction"), QStringLiteral("org.novaos.security.firewall-configure"));
        QVERIFY(!unavailReply.isValid());
        QCOMPARE(unavailReply.error().name(), QStringLiteral("org.novaos.Security1.Error.PolkitUnavailable"));

        // Re-register Polkit and verify invalid/missing caller identity fails closed
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.PolicyKit1")));
        QString errName;
        QString errMsg;
        QVERIFY(service.prepareSecurityAction(
                    QStringLiteral("org.novaos.security.firewall-configure"), errName, errMsg, QStringLiteral(":1.999999"))
                    .isEmpty());
        QCOMPARE(errName, QStringLiteral("org.novaos.Security1.Error.InvalidCaller"));

        service.stopService();
        QDBusConnection::disconnectFromBus(busName);
        dbusProc.terminate();
        if (!dbusProc.waitForFinished(1500)) {
            dbusProc.kill();
            dbusProc.waitForFinished(500);
        }
    }
};

QTEST_MAIN(SecurityCenterTest)
#include "tst_security_center.moc"
