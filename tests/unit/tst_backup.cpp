#include <QtTest>

#include <QDBusAbstractAdaptor>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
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
    bool returnChallenge = false;

    explicit BackupMockPolkitAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void CheckAuthorization(const BackupPolkitSubject&,
                            const QString&,
                            const QMap<QString, QString>&,
                            uint,
                            const QString&,
                            const QDBusMessage& msg) {
        const bool authorized = !denyAll && !returnChallenge;
        const bool challenge = returnChallenge;
        QDBusArgument arg;
        arg.beginStructure();
        arg << authorized << challenge << QMap<QString, QString>{};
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
        QDBusReply<QString> dashReply = iface.call(QStringLiteral("GetDashboardJson"), destDir);
        QVERIFY2(dashReply.isValid(), qPrintable(dashReply.error().message()));
        const QString dash = dashReply.value();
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

        // Calling ExecuteRestore(confirmOverwrite=true) without PreviewRestore MUST fail with Conflict!
        QDBusReply<QString> noPreviewOverwrite = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY(!noPreviewOverwrite.isValid());
        QCOMPARE(noPreviewOverwrite.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));

        // Normal PreviewRestore -> ExecuteRestore(confirmOverwrite=true) succeeds, and consumes token.
        QDBusReply<QString> prevConfirmed = iface.call(
            QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore, pass);
        QVERIFY2(prevConfirmed.isValid(), qPrintable(prevConfirmed.error().message()));
        QDBusReply<QString> restOverwrite = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY2(restOverwrite.isValid(), qPrintable(restOverwrite.error().message()));

        // Replaying ExecuteRestore(confirmOverwrite=true) without a new PreviewRestore MUST fail with Conflict!
        QDBusReply<QString> replayOverwrite = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY(!replayOverwrite.isValid());
        QCOMPARE(replayOverwrite.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));

        // Expired preview token MUST fail with Conflict.
        service.setRestorePreviewTtlMs(25);
        QDBusReply<QString> prevExp = iface.call(
            QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore, pass);
        QVERIFY2(prevExp.isValid(), qPrintable(prevExp.error().message()));
        QTest::qWait(60);
        QDBusReply<QString> expExec = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY(!expExec.isValid());
        QCOMPARE(expExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));
        service.setRestorePreviewTtlMs(300000);

        // Token bound to another restore request (different parameters or different caller) MUST fail with Conflict.
        const QString altRestore2 = ws.filePath(QStringLiteral("restored2"));
        const QString altRestore3 = ws.filePath(QStringLiteral("restored3"));
        QVERIFY(QDir().mkpath(altRestore2));
        QVERIFY(QDir().mkpath(altRestore3));
        QDBusReply<QString> prevBound = iface.call(
            QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore, pass);
        QVERIFY2(prevBound.isValid(), qPrintable(prevBound.error().message()));

        QDBusReply<QString> wrongTargetExec = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore2, pass, true);
        QVERIFY(!wrongTargetExec.isValid());
        QCOMPARE(wrongTargetExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));

        QDBusReply<QString> wrongFilterExec = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, QString(), altRestore, pass, true);
        QVERIFY(!wrongFilterExec.isValid());
        QCOMPARE(wrongFilterExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));

        const QString otherCallerBusName = QStringLiteral("nova_backup_other_caller");
        QDBusConnection otherBus = QDBusConnection::connectToBus(busAddr, otherCallerBusName);
        QVERIFY(otherBus.isConnected());
        QDBusMessage otherMsg = QDBusMessage::createMethodCall(
            QStringLiteral("org.novaos.Backup1"),
            QStringLiteral("/org/novaos/Backup"),
            QStringLiteral("org.novaos.Backup1"),
            QStringLiteral("ExecuteRestore"));
        otherMsg << destDir << id1 << keepRel << altRestore << pass << true;
        QDBusPendingCallWatcher otherWatcher(otherBus.asyncCall(otherMsg));
        QTRY_VERIFY_WITH_TIMEOUT(otherWatcher.isFinished(), 5000);
        QDBusReply<QString> wrongCallerExec(otherWatcher);
        QVERIFY(!wrongCallerExec.isValid());
        QCOMPARE(wrongCallerExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));
        QDBusConnection::disconnectFromBus(otherCallerBusName);

        // Token eviction MUST fail closed (never silently generate a new baseline).
        service.setRestorePreviewMaxEntries(2);
        QVERIFY(QDBusReply<QString>(iface.call(QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore, pass)).isValid());
        QVERIFY(QDBusReply<QString>(iface.call(QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore2, pass)).isValid());
        QVERIFY(QDBusReply<QString>(iface.call(QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore3, pass)).isValid());
        QDBusReply<QString> evictedExec = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY(!evictedExec.isValid());
        QCOMPARE(evictedExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));
        service.setRestorePreviewMaxEntries(64);

        // Daemon restart MUST invalidate all previously issued preview tokens.
        QVERIFY(QDBusReply<QString>(iface.call(QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore, pass)).isValid());
        service.stopService();
        {
            nova::backup::BackupService restartedService(bus, bus);
            QVERIFY(restartedService.startService(QStringLiteral("org.novaos.Backup1")));
            QDBusReply<QString> afterRestartExec = iface.call(
                QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
            QVERIFY(!afterRestartExec.isValid());
            QCOMPARE(afterRestartExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));
            restartedService.stopService();
        }
        QVERIFY(service.startService(QStringLiteral("org.novaos.Backup1")));

        // 4b. PreviewRestore -> mutate target between preview and ExecuteRestore -> must return Conflict even if confirmOverwrite=true!
        QDBusReply<QString> prevOk = iface.call(
            QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore, pass);
        QVERIFY2(prevOk.isValid(), qPrintable(prevOk.error().message()));
        QVERIFY(!QJsonDocument::fromJson(prevOk.value().toUtf8())
                     .object()
                     .value(QStringLiteral("previewToken"))
                     .toString()
                     .isEmpty());

        {
            QFile mutated(altRestore + QStringLiteral("/keep.txt"));
            QVERIFY(mutated.open(QIODevice::WriteOnly | QIODevice::Truncate));
            mutated.write("modified after preview!\n");
        }
        QDBusReply<QString> staleExec = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY(!staleExec.isValid());
        QCOMPARE(staleExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));

        // Retrying ExecuteRestore without a fresh PreviewRestore MUST STILL fail with Conflict!
        QDBusReply<QString> retryWithoutPreview = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY(!retryWithoutPreview.isValid());
        QCOMPARE(retryWithoutPreview.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));

        // Symlink substitution after PreviewRestore -> Conflict, external target untouched.
        const QString outsideSecret = ws.filePath(QStringLiteral("outside_secret.txt"));
        {
            QFile outF(outsideSecret);
            QVERIFY(outF.open(QIODevice::WriteOnly));
            outF.write("DO_NOT_OVERWRITE\n");
        }
        QDBusReply<QString> prevSym = iface.call(
            QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore, pass);
        QVERIFY(prevSym.isValid());
        QVERIFY(QFile::remove(altRestore + QStringLiteral("/keep.txt")));
        QVERIFY(QFile::link(outsideSecret, altRestore + QStringLiteral("/keep.txt")));
        QDBusReply<QString> symExec = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY(!symExec.isValid());
        QCOMPARE(symExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));
        {
            QFile checkOut(outsideSecret);
            QVERIFY(checkOut.open(QIODevice::ReadOnly));
            QCOMPARE(checkOut.readAll(), QByteArray("DO_NOT_OVERWRITE\n"));
        }

        // Directory substitution after PreviewRestore -> Conflict, directory preserved.
        QVERIFY(QFile::remove(altRestore + QStringLiteral("/keep.txt")));
        {
            QFile f(altRestore + QStringLiteral("/keep.txt"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("before dir sub\n");
        }
        QDBusReply<QString> prevDirSub = iface.call(
            QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore, pass);
        QVERIFY(prevDirSub.isValid());
        QVERIFY(QFile::remove(altRestore + QStringLiteral("/keep.txt")));
        QVERIFY(QDir().mkpath(altRestore + QStringLiteral("/keep.txt")));
        QDBusReply<QString> dirSubExec = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY(!dirSubExec.isValid());
        QCOMPARE(dirSubExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));
        QVERIFY(QFileInfo(altRestore + QStringLiteral("/keep.txt")).isDir());
        QVERIFY(QDir(altRestore).rmdir(QStringLiteral("keep.txt")));

        // Concurrent creation of missing file after PreviewRestore -> Conflict even with confirmOverwrite=true.
        QDBusReply<QString> prevMissing = iface.call(
            QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore, pass);
        QVERIFY(prevMissing.isValid());
        {
            QFile created(altRestore + QStringLiteral("/keep.txt"));
            QVERIFY(created.open(QIODevice::WriteOnly));
            created.write("created concurrently\n");
        }
        QDBusReply<QString> createdExec = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY(!createdExec.isValid());
        QCOMPARE(createdExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));

        QDBusReply<QString> prevFresh = iface.call(
            QStringLiteral("PreviewRestore"), destDir, id1, keepRel, altRestore, pass);
        QVERIFY(prevFresh.isValid());
        QDBusReply<QString> freshExec = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, id1, keepRel, altRestore, pass, true);
        QVERIFY2(freshExec.isValid(), qPrintable(freshExec.error().message()));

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

        // Passing /tmp directly must not bypass Polkit ownership checks
        QDBusReply<QString> directTmpRes = iface.call(
            QStringLiteral("VerifyBackup"), QStringLiteral("/tmp"), QStringLiteral("bk-0001"), QString());
        QVERIFY(!directTmpRes.isValid());
        QCOMPARE(directTmpRes.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));

        // NeedsAuthOrAuthorized (isAuthorized=false, isChallenge=true) MUST fail closed!
        polkitAdaptor->denyAll = false;
        polkitAdaptor->returnChallenge = true;
        QDBusReply<QString> chalStart = iface.call(
            QStringLiteral("StartBackup"), QStringLiteral("/var/nova-backup-test"), QStringList{srcDir}, QStringLiteral("Full"), QString());
        QVERIFY(!chalStart.isValid());
        QCOMPARE(chalStart.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));

        QDBusReply<QString> chalSched = iface.call(
            QStringLiteral("SaveScheduleConfig"), QStringLiteral("Daily"), 24, 5, true, destDir, QStringList{srcDir}, false);
        QVERIFY(!chalSched.isValid());
        QCOMPARE(chalSched.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));

        // ServiceUnavailable MUST fail closed on privileged operations and SaveScheduleConfig("Daily")!
        polkitAdaptor->returnChallenge = false;
        bus.unregisterService(QStringLiteral("org.freedesktop.PolicyKit1"));
        QDBusReply<QString> unavailSched = iface.call(
            QStringLiteral("SaveScheduleConfig"), QStringLiteral("Daily"), 24, 5, true, destDir, QStringList{srcDir}, false);
        QVERIFY(!unavailSched.isValid());
        QCOMPARE(unavailSched.error().name(), QStringLiteral("org.novaos.Backup1.Error.PolkitUnavailable"));

        QDBusReply<QString> unavailManualPriv = iface.call(
            QStringLiteral("SaveScheduleConfig"), QStringLiteral("Manual"), 24, 5, true, QStringLiteral("/var/nova-backup-test"), QStringList{srcDir}, false);
        QVERIFY(!unavailManualPriv.isValid());
        QCOMPARE(unavailManualPriv.error().name(), QStringLiteral("org.novaos.Backup1.Error.PolkitUnavailable"));

        // Keyring store validates passphrase bounds and rejects empty/missing caller identity
        QDBusReply<QString> emptyPassStore = iface.call(
            QStringLiteral("KeyringAction"), QStringLiteral("store"), QStringLiteral("default"), QString());
        QVERIFY(!emptyPassStore.isValid());
        QCOMPARE(emptyPassStore.error().name(), QStringLiteral("org.novaos.Backup1.Error.InvalidArgument"));

        QString errName;
        QString errMsg;
        QVERIFY(service.keyringActionOp(QStringLiteral("store"), QStringLiteral("default"), QStringLiteral("pw"), errName, errMsg, QString()).isEmpty());
        QCOMPARE(errName, QStringLiteral("org.novaos.Backup1.Error.InvalidCaller"));

        QVERIFY(service.runBackupOp(destDir, {srcDir}, QStringLiteral("Full"), QString(), errName, errMsg, QStringLiteral(":1.999999")).isEmpty());
        QCOMPARE(errName, QStringLiteral("org.novaos.Backup1.Error.InvalidCaller"));

        // Dashboard D-Bus authorization: empty/unprivileged dest works for valid D-Bus caller;
        // invalid caller identity, PolkitUnavailable, and Polkit-denied privileged target are rejected.
        QDBusReply<QString> emptyDash = iface.call(QStringLiteral("GetDashboardJson"), QString());
        QVERIFY2(emptyDash.isValid(), qPrintable(emptyDash.error().message()));
        QDBusReply<QString> privDashUnavail = iface.call(QStringLiteral("GetDashboardJson"), QStringLiteral("/var/nova-backup-test"));
        QVERIFY(!privDashUnavail.isValid());
        QCOMPARE(privDashUnavail.error().name(), QStringLiteral("org.novaos.Backup1.Error.PolkitUnavailable"));
        QVERIFY(bus.registerService(QStringLiteral("org.freedesktop.PolicyKit1")));
        polkitAdaptor->denyAll = true;
        QDBusReply<QString> privDashDenied = iface.call(QStringLiteral("GetDashboardJson"), QStringLiteral("/var/nova-backup-test"));
        QVERIFY(!privDashDenied.isValid());
        QCOMPARE(privDashDenied.error().name(), QStringLiteral("org.freedesktop.PolicyKit1.Error.Failed"));
        polkitAdaptor->denyAll = false;
        QVERIFY(service.getDashboardJson(destDir, errName, errMsg, QStringLiteral(":1.999999")).isEmpty());
        QCOMPARE(errName, QStringLiteral("org.novaos.Backup1.Error.InvalidCaller"));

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
        QDBusReply<QString> badDash = iface.call(QStringLiteral("GetDashboardJson"), destDir);
        QVERIFY(badDash.isValid());
        QCOMPARE(badDash.value(), QStringLiteral("{}"));
        badSvc.stopService();

        // Worker returning malformed previewToken must fail PreviewRestore and block ExecuteRestore(confirmOverwrite=true).
        const QString invalidTokBin = ws.filePath(QStringLiteral("bad-token-backupd.sh"));
        QFile itf(invalidTokBin);
        QVERIFY(itf.open(QIODevice::WriteOnly | QIODevice::Text));
        itf.write("#!/bin/sh\nwhile IFS= read -r cmd; do echo '{\"ok\":true,\"previewToken\":\"bad-token\"}'; done\n");
        itf.close();
        QVERIFY(QFile::setPermissions(invalidTokBin, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

        nova::backup::BackupService badTokSvc(bus, bus, invalidTokBin);
        QVERIFY(badTokSvc.startService(QStringLiteral("org.novaos.Backup1")));
        QDBusReply<QString> badTokPrev = iface.call(
            QStringLiteral("PreviewRestore"), destDir, QStringLiteral("bk-0001"), QString(), QString(), QString());
        QVERIFY(!badTokPrev.isValid());
        QCOMPARE(badTokPrev.error().name(), QStringLiteral("org.novaos.Backup1.Error.WorkerFailed"));
        QDBusReply<QString> badTokExec = iface.call(
            QStringLiteral("ExecuteRestore"), destDir, QStringLiteral("bk-0001"), QString(), QString(), QString(), true);
        QVERIFY(!badTokExec.isValid());
        QCOMPARE(badTokExec.error().name(), QStringLiteral("org.novaos.Backup1.Error.Conflict"));
        badTokSvc.stopService();

        QDBusConnection::disconnectFromBus(busName);
        stopDbusDaemon(dbusProc);
    }
};

QTEST_MAIN(BackupTest)
#include "tst_backup.moc"
