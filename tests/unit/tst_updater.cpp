#include <QtTest>

#include <QDBusAbstractAdaptor>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "UpdaterClient.h"
#include "UpdaterService.h"

namespace {
struct UpdaterPolkitSubject {
    QString kind;
    QVariantMap details;
};
}  // namespace

Q_DECLARE_METATYPE(UpdaterPolkitSubject)

inline QDBusArgument& operator<<(QDBusArgument& arg, const UpdaterPolkitSubject& s) {
    arg.beginStructure();
    arg << s.kind << s.details;
    arg.endStructure();
    return arg;
}

inline const QDBusArgument& operator>>(const QDBusArgument& arg, UpdaterPolkitSubject& s) {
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

void stopDbusDaemon(QProcess& proc) {
    proc.terminate();
    if (!proc.waitForFinished(1500)) {
        proc.kill();
        proc.waitForFinished(500);
    }
}
}  // namespace

class UpdMockPolkitAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PolicyKit1.Authority")

public:
    QDBusConnection* bus = nullptr;
    bool denyAll = false;

    explicit UpdMockPolkitAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void CheckAuthorization(const UpdaterPolkitSubject&,
                            const QString&,
                            const QMap<QString, QString>&,
                            uint,
                            const QString&,
                            const QDBusMessage& msg) {
        const bool authorized = !denyAll;
        QDBusArgument arg;
        arg.beginStructure();
        arg << authorized << false << QMap<QString, QString>{};
        arg.endStructure();
        msg.setDelayedReply(true);
        bus->send(msg.createReply(QVariant::fromValue(arg)));
    }
};

class UpdMockDnfOfflineAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.rpm.dnf.v0.Offline")

public:
    bool pending = true;
    explicit UpdMockDnfOfflineAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    bool get_status(QVariantMap& txStatus) const {
        txStatus.insert(QStringLiteral("status"), QStringLiteral("staged"));
        return pending;
    }
};

class UpdaterTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        qRegisterMetaType<UpdaterPolkitSubject>();
        qDBusRegisterMetaType<UpdaterPolkitSubject>();
    }

    void assessesDnf5ReposBtrfsRecoveryAndPolkitActions() {
        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }

        const QString busName = QStringLiteral("nova_upd_test_bus");
        QDBusConnection bus = QDBusConnection::connectToBus(busAddr, busName);
        QVERIFY(bus.isConnected());

        // Mock Polkit Authority
        QObject polkitHost;
        auto* polkitAdaptor = new UpdMockPolkitAdaptor(&polkitHost);
        polkitAdaptor->bus = &bus;
        QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                   &polkitHost,
                                   QDBusConnection::ExportAdaptors));
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.PolicyKit1")));

        // Mock org.rpm.dnf.v0.Offline
        QObject dnfHost;
        new UpdMockDnfOfflineAdaptor(&dnfHost);
        QVERIFY(bus.registerObject(QStringLiteral("/org/rpm/dnf/v0"),
                                   &dnfHost,
                                   QDBusConnection::ExportAdaptors));
        QVERIFY(bus.registerService(QStringLiteral("org.rpm.dnf.v0")));

        nova::updater::UpdaterService service(bus, bus);
        QVERIFY(service.startService(QStringLiteral("org.novaos.Updater1")));

        nova::updater::UpdaterService duplicate(bus, bus);
        QVERIFY(!duplicate.startService(QStringLiteral("org.novaos.Updater1")));

        nova::updater::UpdaterClient client(bus, false);
        QTRY_VERIFY_WITH_TIMEOUT(client.isServiceAvailable() && !client.assessedAt().isEmpty(), 15000);

        QCOMPARE(client.lastError(), QString());
        QVERIFY(client.dnfAvailable());
        QVERIFY(!client.dnf5Version().isEmpty());
        QVERIFY(client.trustedRepos() > 0);
        QCOMPARE(client.untrustedRepos(), 0);
        QVERIFY(!client.gpgKeys().isEmpty());
        QVERIFY(client.dnfDaemonAvailable());
        QVERIFY(client.pendingOfflineStaged());
        QVERIFY(!client.rootFstype().isEmpty());
        QVERIFY(client.polkitAvailable());

        QDBusInterface iface(QStringLiteral("org.novaos.Updater1"),
                             QStringLiteral("/org/novaos/Updater"),
                             QStringLiteral("org.novaos.Updater1"),
                             bus);

        // Authorized RefreshMetadata
        QDBusReply<QString> refreshOk = iface.call(QStringLiteral("RefreshMetadata"));
        QVERIFY(refreshOk.isValid());
        QVERIFY(refreshOk.value().contains(QStringLiteral("\"dnf\"")));

        // Invalid D-Bus arguments & command-injection rejections
        QDBusReply<QString> badAct =
            iface.call(QStringLiteral("PlanSnapshotAction"), QStringLiteral("wipe-disk"), QStringLiteral("1"));
        QVERIFY(!badAct.isValid());
        QCOMPARE(badAct.error().name(), QStringLiteral("org.novaos.Updater1.Error.InvalidArgument"));

        QDBusReply<QString> badId =
            iface.call(QStringLiteral("PlanSnapshotAction"), QStringLiteral("plan-rollback"), QStringLiteral("1; rm -rf /"));
        QVERIFY(!badId.isValid());
        QCOMPARE(badId.error().name(), QStringLiteral("org.novaos.Updater1.Error.InvalidArgument"));

        QDBusReply<QString> badRpm1 = iface.call(QStringLiteral("VerifyRpmPackage"), QStringLiteral("../bad.rpm"));
        QVERIFY(!badRpm1.isValid());
        QCOMPARE(badRpm1.error().name(), QStringLiteral("org.novaos.Updater1.Error.InvalidArgument"));

        QDBusReply<QString> badRpm2 = iface.call(QStringLiteral("VerifyRpmPackage"), QStringLiteral("/tmp/a.rpm\nASSESS"));
        QVERIFY(!badRpm2.isValid());
        QCOMPARE(badRpm2.error().name(), QStringLiteral("org.novaos.Updater1.Error.InvalidArgument"));

        // Reject symlink RPM path to prevent traversal/redirection
        QTemporaryDir rpmDir;
        QVERIFY(rpmDir.isValid());
        const QString realRpmPath = rpmDir.filePath(QStringLiteral("real.rpm"));
        const QString symRpmPath = rpmDir.filePath(QStringLiteral("sym.rpm"));
        QFile realRpmFile(realRpmPath);
        QVERIFY(realRpmFile.open(QIODevice::WriteOnly));
        realRpmFile.write("dummy");
        realRpmFile.close();
        QVERIFY(QFile::link(realRpmPath, symRpmPath));
        QDBusReply<QString> badRpmSym = iface.call(QStringLiteral("VerifyRpmPackage"), symRpmPath);
        QVERIFY(!badRpmSym.isValid());
        QCOMPARE(badRpmSym.error().name(), QStringLiteral("org.novaos.Updater1.Error.InvalidArgument"));

        // Unsupported filesystem snapshot pre-check must refuse honestly
        QDBusReply<QString> unsup =
            iface.call(QStringLiteral("PlanSnapshotAction"), QStringLiteral("preview-pre-update"), QString());
        if (!client.supportsSafeSnapshot()) {
            QVERIFY(!unsup.isValid());
            QCOMPARE(unsup.error().name(), QStringLiteral("org.novaos.Updater1.Error.Unsupported"));
        }

        // Polkit denial check
        polkitAdaptor->denyAll = true;
        QDBusReply<QString> refreshDenied = iface.call(QStringLiteral("RefreshMetadata"));
        QVERIFY(!refreshDenied.isValid());
        QCOMPARE(refreshDenied.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));

        // Disconnect & Reconnect recovery
        service.stopService();
        QTRY_VERIFY_WITH_TIMEOUT(!client.isServiceAvailable(), 4000);
        QVERIFY(!client.lastError().isEmpty());

        QVERIFY(service.startService(QStringLiteral("org.novaos.Updater1")));
        QTRY_VERIFY_WITH_TIMEOUT(client.isServiceAvailable() && !client.assessedAt().isEmpty(), 15000);

        service.stopService();
        QDBusConnection::disconnectFromBus(busName);
        stopDbusDaemon(dbusProc);
    }

    void handlesRollbackPlanEligibilityAndProtectedSnapshotsWithMockWorker() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString mockBin = tempDir.filePath(QStringLiteral("mock-updaterd.sh"));
        QFile f(mockBin);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write(
            "#!/bin/sh\n"
            "while IFS= read -r cmd; do\n"
            "  if [ \"$cmd\" = \"QUIT\" ]; then exit 0; fi\n"
            "  echo '{\"dnf\":{\"available\":true,\"dnf5Version\":\"5.4.8\",\"libdnf5Version\":\"5.4.8\",\"state\":\"UpToDate\",\"message\":\"ok\",\"metadataError\":\"\",\"totalUpdates\":0,\"securityUpdates\":0,\"trustedRepos\":1,\"untrustedRepos\":0,\"interruptedTransactions\":0,\"pendingOfflineStaged\":false,\"repos\":[],\"updates\":[],\"history\":[],\"gpgKeys\":[]},\"btrfs\":{\"rootFstype\":\"btrfs\",\"isBtrfsRoot\":true,\"btrfsProgsAvailable\":true,\"btrfsProgsVersion\":\"7.1\",\"snapperAvailable\":false,\"activeBootedSubvol\":\"/@\",\"layoutKind\":\"FlatSubvolAtLayout\",\"supportsSafeSnapshot\":true,\"readinessState\":\"Ready\",\"readinessDetail\":\"Ready\",\"rootFreeBytes\":50000,\"rootTotalBytes\":100000,\"hasUpdateSpace\":true,\"mounts\":[],\"subvolumes\":[],\"snapshots\":[{\"id\":1,\"subvolPath\":\"@\",\"timestamp\":\"\",\"description\":\"Active\",\"tool\":\"btrfs\",\"healthy\":true,\"pinned\":true,\"isActive\":true,\"protectsUserData\":false},{\"id\":2,\"subvolPath\":\"@home\",\"timestamp\":\"\",\"description\":\"User data\",\"tool\":\"btrfs\",\"healthy\":true,\"pinned\":true,\"isActive\":false,\"protectsUserData\":true},{\"id\":3,\"subvolPath\":\"@snapshots/pre-3\",\"timestamp\":\"2026-12-01\",\"description\":\"Pre-update\",\"tool\":\"btrfs\",\"healthy\":true,\"pinned\":false,\"isActive\":false,\"protectsUserData\":false},{\"id\":4,\"subvolPath\":\"@snapshots/failed-4\",\"timestamp\":\"2026-12-01\",\"description\":\"Interrupted update\",\"tool\":\"btrfs\",\"healthy\":false,\"pinned\":false,\"isActive\":false,\"protectsUserData\":false}],\"prunableIds\":[]},\"recovery\":{\"environmentState\":\"Available\",\"environmentDetail\":\"Ready\",\"bootMode\":\"UEFI\",\"bootEntriesState\":\"Readable\",\"bootEntriesDetail\":\"ok\",\"activeBootedSystem\":\"/@\",\"rollbackStatus\":\"PlanReady\",\"rollbackEligible\":true,\"rollbackCandidateId\":3,\"rollbackExplanation\":\"ok\",\"instructions\":[],\"implementedCapabilities\":[],\"plannedCapabilities\":[]}}'\n"
            "done\n");
        f.close();
        QVERIFY(QFile::setPermissions(mockBin,
                                      QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                          QFileDevice::ExeOwner));

        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }
        const QString busName = QStringLiteral("nova_upd_rollback_bus");
        QDBusConnection bus = QDBusConnection::connectToBus(busAddr, busName);
        QVERIFY(bus.isConnected());

        QObject polkitHost;
        auto* polkitAdaptor = new UpdMockPolkitAdaptor(&polkitHost);
        polkitAdaptor->bus = &bus;
        QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                   &polkitHost,
                                   QDBusConnection::ExportAdaptors));
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.PolicyKit1")));

        nova::updater::UpdaterService service(bus, bus, mockBin);
        QVERIFY(service.startService(QStringLiteral("org.novaos.Updater1")));

        QDBusInterface iface(QStringLiteral("org.novaos.Updater1"),
                             QStringLiteral("/org/novaos/Updater"),
                             QStringLiteral("org.novaos.Updater1"),
                             bus);

        // Refuse active booted subvolume #1
        QDBusReply<QString> r1 =
            iface.call(QStringLiteral("PlanSnapshotAction"), QStringLiteral("plan-rollback"), QStringLiteral("1"));
        QVERIFY(!r1.isValid());
        QCOMPARE(r1.error().name(), QStringLiteral("org.novaos.Updater1.Error.InvalidSnapshot"));

        // Refuse user data subvolume #2
        QDBusReply<QString> r2 =
            iface.call(QStringLiteral("PlanSnapshotAction"), QStringLiteral("plan-rollback"), QStringLiteral("2"));
        QVERIFY(!r2.isValid());
        QCOMPARE(r2.error().name(), QStringLiteral("org.novaos.Updater1.Error.InvalidSnapshot"));

        // Refuse nonexistent snapshot #999
        QDBusReply<QString> r999 =
            iface.call(QStringLiteral("PlanSnapshotAction"), QStringLiteral("plan-rollback"), QStringLiteral("999"));
        QVERIFY(!r999.isValid());
        QCOMPARE(r999.error().name(), QStringLiteral("org.novaos.Updater1.Error.InvalidSnapshot"));

        // Refuse unhealthy failed-update snapshot #4
        QDBusReply<QString> r4 =
            iface.call(QStringLiteral("PlanSnapshotAction"), QStringLiteral("plan-rollback"), QStringLiteral("4"));
        QVERIFY(!r4.isValid());
        QCOMPARE(r4.error().name(), QStringLiteral("org.novaos.Updater1.Error.InvalidSnapshot"));

        // Accept valid known-good snapshot #3 with Polkit authorization
        QDBusReply<QString> r3 =
            iface.call(QStringLiteral("PlanSnapshotAction"), QStringLiteral("plan-rollback"), QStringLiteral("3"));
        QVERIFY(r3.isValid());
        QVERIFY(r3.value().contains(QStringLiteral("@home user data preserved")));

        service.stopService();
        QDBusConnection::disconnectFromBus(busName);
        stopDbusDaemon(dbusProc);
    }

    void handlesWorkerTimeoutAndMalformedJsonWithoutCrashing() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());

        const QString badBin = tempDir.filePath(QStringLiteral("bad-updaterd.sh"));
        QFile bf(badBin);
        QVERIFY(bf.open(QIODevice::WriteOnly | QIODevice::Text));
        bf.write("#!/bin/sh\nwhile IFS= read -r cmd; do echo \"NOT_JSON\"; done\n");
        bf.close();
        QVERIFY(QFile::setPermissions(badBin, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

        const QString slowBin = tempDir.filePath(QStringLiteral("slow-updaterd.sh"));
        QFile sf(slowBin);
        QVERIFY(sf.open(QIODevice::WriteOnly | QIODevice::Text));
        sf.write("#!/bin/sh\nwhile IFS= read -r cmd; do sleep 5; done\n");
        sf.close();
        QVERIFY(QFile::setPermissions(slowBin, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }
        const QString busName = QStringLiteral("nova_upd_fault_bus");
        QDBusConnection bus = QDBusConnection::connectToBus(busAddr, busName);
        QVERIFY(bus.isConnected());

        nova::updater::UpdaterService badService(bus, bus, badBin);
        QVERIFY(badService.startService(QStringLiteral("org.novaos.Updater1")));
        QCOMPARE(badService.collectStatusJson(), QStringLiteral("{}"));

        nova::updater::UpdaterClient client(bus, false);
        QTRY_VERIFY_WITH_TIMEOUT(!client.lastError().isEmpty(), 5000);
        badService.stopService();

        nova::updater::UpdaterService slowService(bus, bus, slowBin);
        slowService.setWorkerTimeoutMs(250);
        QVERIFY(slowService.startService(QStringLiteral("org.novaos.Updater1")));
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(slowService.collectStatusJson(), QStringLiteral("{}"));
        QVERIFY(timer.elapsed() < 2000);
        slowService.stopService();

        QDBusConnection::disconnectFromBus(busName);
        stopDbusDaemon(dbusProc);
    }
};

QTEST_MAIN(UpdaterTest)
#include "tst_updater.moc"
