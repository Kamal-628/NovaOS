#include <QtTest>

#include <QDBusAbstractAdaptor>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>

#include "BackupClient.h"
#include "BackupService.h"

namespace {
struct BackupPolkitSubject {
    QString kind;
    QVariantMap details;
};
}  // namespace

Q_DECLARE_METATYPE(BackupPolkitSubject)

inline QDBusArgument& operator<<(QDBusArgument& arg, const BackupPolkitSubject& s) {
    arg.beginStructure();
    arg << s.kind << s.details;
    arg.endStructure();
    return arg;
}

inline const QDBusArgument& operator>>(const QDBusArgument& arg, BackupPolkitSubject& s) {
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

class BackupMockPolkitAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PolicyKit1.Authority")

public:
    QDBusConnection* bus = nullptr;
    bool denyAll = false;

    explicit BackupMockPolkitAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void CheckAuthorization(const BackupPolkitSubject&,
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

class BackupTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        qRegisterMetaType<BackupPolkitSubject>();
        qDBusRegisterMetaType<BackupPolkitSubject>();
    }

    void runsEncryptedBackupIncrementalRestoreConflictAndRetentionOverDbus() {
        QTemporaryDir ws;
        QVERIFY(ws.isValid());
        const QString srcDir = ws.filePath(QStringLiteral("src"));
        const QString destDir = ws.filePath(QStringLiteral("dest"));
        const QString altRestore = ws.filePath(QStringLiteral("restored"));
        QVERIFY(QDir().mkpath(srcDir + QStringLiteral("/notes")));
        QVERIFY(QDir().mkpath(destDir));

        {
            QFile f1(srcDir + QStringLiteral("/notes/todo.txt"));
            QVERIFY(f1.open(QIODevice::WriteOnly));
            f1.write("task 1\n");
            QFile f2(srcDir + QStringLiteral("/notes/keep.txt"));
            QVERIFY(f2.open(QIODevice::WriteOnly));
            f2.write("original keep\n");
        }

        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }
        const QString busName = QStringLiteral("nova_backup_test_bus");
        QDBusConnection bus = QDBusConnection::connectToBus(busAddr, busName);
        QVERIFY(bus.isConnected());

        QObject polkitHost;
        auto* polkitAdaptor = new BackupMockPolkitAdaptor(&polkitHost);
        polkitAdaptor->bus = &bus;
        QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                   &polkitHost,
                                   QDBusConnection::ExportAdaptors));
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.PolicyKit1")));

        nova::backup::BackupService service(bus, bus);
        QVERIFY(service.startService(QStringLiteral("org.novaos.Backup1")));

        nova::backup::BackupService dup(bus, bus);
        QVERIFY(!dup.startService(QStringLiteral("org.novaos.Backup1")));

        nova::backup::BackupClient client(bus, false);
        client.setDestPath(destDir);
        QTRY_VERIFY_WITH_TIMEOUT(client.isServiceAvailable() && client.destConnected(), 8000);
        QVERIFY(!client.cryptoSummary().isEmpty());

        // 1. Encrypted Full backup via D-Bus
        const QString pass = QStringLiteral("NovaSecretPass#2026");
        QDBusInterface iface(QStringLiteral("org.novaos.Backup1"),
                             QStringLiteral("/org/novaos/Backup"),
                             QStringLiteral("org.novaos.Backup1"),
                             bus);
        QDBusReply<QString> bk1 = iface.call(
            QStringLiteral("StartBackup"), destDir, QStringList{srcDir}, QStringLiteral("Full"), pass);
        QVERIFY2(bk1.isValid(), qPrintable(bk1.error().message()));
        const QJsonObject bk1Obj = QJsonDocument::fromJson(bk1.value().toUtf8()).object();
        const QString id1 = bk1Obj.value(QStringLiteral("meta")).toObject().value(QStringLiteral("id")).toString();
        QVERIFY(!id1.isEmpty());
        QVERIFY(bk1Obj.value(QStringLiteral("meta")).toObject().value(QStringLiteral("encrypted")).toBool());

        // Ensure passphrase NEVER appears in dashboard audit trail or response JSON
        const QString dash = service.getDashboardJson(destDir);
        QVERIFY(!dash.contains(pass));
        QVERIFY(!bk1.value().contains(pass));

        // 2. Modify & delete source files, then run Incremental backup
        {
            QFile f1(srcDir + QStringLiteral("/notes/todo.txt"));
            QVERIFY(f1.open(QIODevice::WriteOnly));
            f1.write("task 1 + task 2 updated\n");
            QVERIFY(QFile::remove(srcDir + QStringLiteral("/notes/keep.txt")));
        }
        QDBusReply<QString> bk2 = iface.call(
            QStringLiteral("StartBackup"), destDir, QStringList{srcDir}, QStringLiteral("Incremental"), pass);
        QVERIFY(bk2.isValid());

        // 3. Verify integrity of bk1 & list files
        QDBusReply<QString> verOk = iface.call(QStringLiteral("VerifyBackup"), destDir, id1, pass);
        QVERIFY(verOk.isValid());
        QVERIFY(QJsonDocument::fromJson(verOk.value().toUtf8()).object().value(QStringLiteral("valid")).toBool());

        QDBusReply<QString> filesReply = iface.call(QStringLiteral("ListFilesJson"), destDir, id1, pass);
        QVERIFY(filesReply.isValid());
        const QJsonArray filesArr =
            QJsonDocument::fromJson(filesReply.value().toUtf8()).object().value(QStringLiteral("files")).toArray();
        QString keepRel;
        for (const QJsonValue& v : filesArr) {
            const QString rp = v.toObject().value(QStringLiteral("relPath")).toString();
            if (rp.endsWith(QLatin1String("notes/keep.txt"))) {
                keepRel = rp;
            }
        }
        QVERIFY(!keepRel.isEmpty());

        // 4. Restore deleted file keep.txt to altRestore; check conflict block on overwrite
        QDBusReply<QString> rest1 = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, false);
        QVERIFY2(rest1.isValid(), qPrintable(rest1.error().message()));
        QFile restoredFile(altRestore + QStringLiteral("/keep.txt"));
        QVERIFY(restoredFile.open(QIODevice::ReadOnly));
        QCOMPARE(restoredFile.readAll(), QByteArray("original keep\n"));

        // Second restore to same destination without confirmOverwrite=true MUST fail with Conflict
        QDBusReply<QString> restConflict = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, false);
        QVERIFY(!restConflict.isValid());
        QCOMPARE(restConflict.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));

        // With confirmOverwrite=true it succeeds
        QDBusReply<QString> restOverwrite = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY(restOverwrite.isValid());

        // 5. Retention safety: prune keepCount=1 removes bk1, second prune keepCount=0 keeps remaining backup
        QDBusReply<QString> prune1 = iface.call(QStringLiteral("PruneBackups"), destDir, 1, pass);
        QVERIFY(prune1.isValid());
        QCOMPARE(QJsonDocument::fromJson(prune1.value().toUtf8()).object().value(QStringLiteral("removed")).toArray().size(), 1);

        QDBusReply<QString> prune2 = iface.call(QStringLiteral("PruneBackups"), destDir, 0, pass);
        QVERIFY(prune2.isValid());
        QCOMPARE(QJsonDocument::fromJson(prune2.value().toUtf8()).object().value(QStringLiteral("removed")).toArray().size(), 0);

        // 6. Disconnect & reconnect recovery via QDBusServiceWatcher
        service.stopService();
        QTRY_VERIFY_WITH_TIMEOUT(!client.isServiceAvailable(), 4000);
        QVERIFY(!client.lastError().isEmpty());

        QVERIFY(service.startService(QStringLiteral("org.novaos.Backup1")));
        QTRY_VERIFY_WITH_TIMEOUT(client.isServiceAvailable(), 8000);

        service.stopService();
        QDBusConnection::disconnectFromBus(busName);
        stopDbusDaemon(dbusProc);
    }

    void rejectsInvalidDbusRequestsEnforcesPolkitAndRecoversFromWorkerFaults() {
        QTemporaryDir ws;
        QVERIFY(ws.isValid());
        const QString srcDir = ws.filePath(QStringLiteral("src"));
        const QString destDir = ws.filePath(QStringLiteral("dest"));
        QVERIFY(QDir().mkpath(srcDir));
        QVERIFY(QDir().mkpath(destDir));

        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }
        const QString busName = QStringLiteral("nova_backup_sec_bus");
        QDBusConnection bus = QDBusConnection::connectToBus(busAddr, busName);
        QVERIFY(bus.isConnected());

        QObject polkitHost;
        auto* polkitAdaptor = new BackupMockPolkitAdaptor(&polkitHost);
        polkitAdaptor->bus = &bus;
        QVERIFY(bus.registerObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                   &polkitHost,
                                   QDBusConnection::ExportAdaptors));
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.PolicyKit1")));

        nova::backup::BackupService service(bus, bus);
        QVERIFY(service.startService(QStringLiteral("org.novaos.Backup1")));

        QDBusInterface iface(QStringLiteral("org.novaos.Backup1"),
                             QStringLiteral("/org/novaos/Backup"),
                             QStringLiteral("org.novaos.Backup1"),
                             bus);

        // Invalid path / subpath / traversal / control char / restricted keyring lookup rejected
        QDBusReply<QString> badPath = iface.call(
            QStringLiteral("StartBackup"), QStringLiteral("/etc"), QStringList{srcDir}, QStringLiteral("Full"), QString());
        QVERIFY(!badPath.isValid());
        QCOMPARE(badPath.error().name(), QStringLiteral("org.novaos.Backup1.Error.InvalidArgument"));

        QDBusReply<QString> badSubpath = iface.call(
            QStringLiteral("StartBackup"), QStringLiteral("/etc/cron.d"), QStringList{srcDir}, QStringLiteral("Full"), QString());
        QVERIFY(!badSubpath.isValid());
        QCOMPARE(badSubpath.error().name(), QStringLiteral("org.novaos.Backup1.Error.InvalidArgument"));

        QDBusReply<QString> badTrav = iface.call(
            QStringLiteral("StartBackup"), destDir + QStringLiteral("/../escape"), QStringList{srcDir}, QStringLiteral("Full"), QString());
        QVERIFY(!badTrav.isValid());
        QCOMPARE(badTrav.error().name(), QStringLiteral("org.novaos.Backup1.Error.InvalidArgument"));

        QDBusReply<QString> badCtrl = iface.call(
            QStringLiteral("StartBackup"), destDir, QStringList{srcDir + QStringLiteral("\nrm")}, QStringLiteral("Full"), QString());
        QVERIFY(!badCtrl.isValid());
        QCOMPARE(badCtrl.error().name(), QStringLiteral("org.novaos.Backup1.Error.InvalidArgument"));

        QDBusReply<QString> badId = iface.call(
            QStringLiteral("VerifyBackup"), destDir, QStringLiteral("../evil"), QString());
        QVERIFY(!badId.isValid());
        QCOMPARE(badId.error().name(), QStringLiteral("org.novaos.Backup1.Error.InvalidArgument"));

        QDBusReply<QString> badKeyringLookup = iface.call(
            QStringLiteral("KeyringAction"), QStringLiteral("lookup"), QStringLiteral("default"), QString());
        QVERIFY(!badKeyringLookup.isValid());
        QCOMPARE(badKeyringLookup.error().name(), QStringLiteral("org.novaos.Backup1.Error.AccessDenied"));

        QDBusReply<QString> badSchedSrc = iface.call(
            QStringLiteral("SaveScheduleConfig"), QStringLiteral("Manual"), 24, 5, true, destDir, QStringList{QStringLiteral("/usr/local/bin")}, false);
        QVERIFY(!badSchedSrc.isValid());
        QCOMPARE(badSchedSrc.error().name(), QStringLiteral("org.novaos.Backup1.Error.InvalidArgument"));

        // Polkit permission denial enforced for privileged destination / restore target / symlink alias / schedule
        polkitAdaptor->denyAll = true;
        QDBusReply<QString> privDest = iface.call(
            QStringLiteral("StartBackup"), QStringLiteral("/var/nova-backup-test"), QStringList{srcDir}, QStringLiteral("Full"), QString());
        QVERIFY(!privDest.isValid());
        QCOMPARE(privDest.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));

        // Symlink inside /tmp pointing outside /tmp must NOT bypass Polkit check!
        const QString tmpPrivAlias = ws.filePath(QStringLiteral("priv_alias"));
        QVERIFY(QFile::link(QStringLiteral("/var/nova-backup-test"), tmpPrivAlias));
        QDBusReply<QString> privAliasRes = iface.call(
            QStringLiteral("ExecuteRestore"), tmpPrivAlias, QStringLiteral("bk-0001"), QString(), tmpPrivAlias, QString(), false);
        QVERIFY(!privAliasRes.isValid());
        QCOMPARE(privAliasRes.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));

        QDBusReply<QString> privVerify = iface.call(
            QStringLiteral("VerifyBackup"), QStringLiteral("/var/nova-backup-test"), QStringLiteral("bk-0001"), QString());
        QVERIFY(!privVerify.isValid());
        QCOMPARE(privVerify.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));

        QDBusReply<QString> privSched = iface.call(
            QStringLiteral("SaveScheduleConfig"), QStringLiteral("Daily"), 24, 5, true, destDir, QStringList{srcDir}, false);
        QVERIFY(!privSched.isValid());
        QCOMPARE(privSched.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));

        service.stopService();

        // Worker malformed JSON + timeout recovery
        const QString badBin = ws.filePath(QStringLiteral("bad-backupd.sh"));
        QFile bf(badBin);
        QVERIFY(bf.open(QIODevice::WriteOnly | QIODevice::Text));
        bf.write("#!/bin/sh\nwhile IFS= read -r cmd; do echo \"NOT_JSON\"; done\n");
        bf.close();
        QVERIFY(QFile::setPermissions(badBin, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

        nova::backup::BackupService badSvc(bus, bus, badBin);
        badSvc.setWorkerTimeoutMs(250);
        QVERIFY(badSvc.startService(QStringLiteral("org.novaos.Backup1")));
        QCOMPARE(badSvc.getDashboardJson(destDir), QStringLiteral("{}"));
        badSvc.stopService();

        QDBusConnection::disconnectFromBus(busName);
        stopDbusDaemon(dbusProc);
    }
};

QTEST_MAIN(BackupTest)
#include "tst_backup.moc"
