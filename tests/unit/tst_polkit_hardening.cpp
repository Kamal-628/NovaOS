#include "nova/appkit/NovaPolkitHelper.h"
#include "nova/appkit/NovaRuntimePaths.h"

#include <QCoreApplication>
#include <QDBusAbstractAdaptor>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <iostream>
#include <string>

namespace {

struct ProbePolkitSubject {
    QString kind;
    QVariantMap details;
};

}  // namespace

Q_DECLARE_METATYPE(ProbePolkitSubject)

inline QDBusArgument& operator<<(QDBusArgument& arg, const ProbePolkitSubject& s) {
    arg.beginStructure();
    arg << s.kind << s.details;
    arg.endStructure();
    return arg;
}

inline const QDBusArgument& operator>>(const QDBusArgument& arg, ProbePolkitSubject& s) {
    arg.beginStructure();
    arg >> s.kind >> s.details;
    arg.endStructure();
    return arg;
}

class RecordingPolkitAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PolicyKit1.Authority")

public:
    QDBusConnection* bus = nullptr;
    bool returnAuthorized = true;
    bool returnChallenge = false;
    int callCount = 0;
    QString lastSubjectKind;
    QVariantMap lastSubjectDetails;

    explicit RecordingPolkitAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void CheckAuthorization(const ProbePolkitSubject& subject,
                            const QString&,
                            const QMap<QString, QString>&,
                            uint,
                            const QString&,
                            const QDBusMessage& msg) {
        ++callCount;
        lastSubjectKind = subject.kind;
        lastSubjectDetails = subject.details;
        QDBusArgument arg;
        arg.beginStructure();
        arg << returnAuthorized << returnChallenge << QMap<QString, QString>{};
        arg.endStructure();
        msg.setDelayedReply(true);
        bus->send(msg.createReply(QVariant::fromValue(arg)));
    }
};

namespace {

QString startPrivateDbusDaemon(QProcess& proc) {
    proc.start(QStringLiteral("dbus-daemon"),
               {QStringLiteral("--session"), QStringLiteral("--nofork"), QStringLiteral("--print-address=1")});
    if (!proc.waitForStarted(3000) || !proc.waitForReadyRead(3000)) {
        return {};
    }
    return QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
}

void stopDbusDaemon(QProcess& proc) {
    proc.terminate();
    if (!proc.waitForFinished(1500)) {
        proc.kill();
        proc.waitForFinished(500);
    }
}

}  // namespace

class TestPolkitHardening : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        qRegisterMetaType<ProbePolkitSubject>();
        qDBusRegisterMetaType<ProbePolkitSubject>();
    }

    void verifiesCrossBusSubjectAndRejectsMissingOrMismatchedIdentity() {
        QProcess dbusProc;
        const QString busAddr = startPrivateDbusDaemon(dbusProc);
        if (busAddr.isEmpty()) {
            QSKIP("dbus-daemon unavailable in test environment");
        }

        const QString authBusName = QStringLiteral("nova_hardening_auth");
        const QString sessBusName = QStringLiteral("nova_hardening_sess");
        QDBusConnection authBus = QDBusConnection::connectToBus(busAddr, authBusName);
        // Simulate a distinct session-bus connection carrying caller unique names.
        QDBusConnection sessBus = QDBusConnection::connectToBus(busAddr, sessBusName);
        QVERIFY(authBus.isConnected());
        QVERIFY(sessBus.isConnected());

        QObject authHost;
        auto* adaptor = new RecordingPolkitAdaptor(&authHost);
        adaptor->bus = &authBus;
        QVERIFY(authBus.registerObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                                       &authHost,
                                       QDBusConnection::ExportAdaptors));
        QVERIFY(authBus.registerService(QStringLiteral("org.freedesktop.PolicyKit1")));

        nova::appkit::PolkitHelper helper(authBus);
        QVERIFY(helper.isPolkitAvailable());

        // 1. Valid session caller resolves via org.freedesktop.DBus + /proc/<pid> to unix-process (NEVER system-bus-name).
        const QString validCaller = sessBus.baseService();
        QVERIFY(!validCaller.isEmpty());
        QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), sessBus, validCaller, true),
                 nova::appkit::PolkitHelper::AuthResult::Authorized);
        QCOMPARE(adaptor->callCount, 1);
        QCOMPARE(adaptor->lastSubjectKind, QStringLiteral("unix-process"));
        QCOMPARE(adaptor->lastSubjectDetails.value(QStringLiteral("pid")).toUInt(),
                 static_cast<uint>(QCoreApplication::applicationPid()));
        QCOMPARE(adaptor->lastSubjectDetails.value(QStringLiteral("uid")).toInt(),
                 static_cast<int>(::geteuid()));
        QVERIFY(adaptor->lastSubjectDetails.value(QStringLiteral("start-time")).toULongLong() > 0);
        QVERIFY(!adaptor->lastSubjectDetails.contains(QStringLiteral("name")));

        // 2. NeedsAuthOrAuthorized (isAuthorized=false, isChallenge=true) must return NeedsAuthOrAuthorized cleanly.
        adaptor->returnAuthorized = false;
        adaptor->returnChallenge = true;
        QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), sessBus, validCaller, true),
                 nova::appkit::PolkitHelper::AuthResult::NeedsAuthOrAuthorized);

        // 3. Denied returns Denied.
        adaptor->returnAuthorized = false;
        adaptor->returnChallenge = false;
        QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), sessBus, validCaller, true),
                 nova::appkit::PolkitHelper::AuthResult::Denied);

        adaptor->returnAuthorized = true;
        adaptor->returnChallenge = false;
        const int callsBeforeNeg = adaptor->callCount;

        // 4. Empty, malformed, unknown, or disconnected caller identity fails closed without calling Polkit.
        QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), sessBus, QString(), true),
                 nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid);
        QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), sessBus, QStringLiteral("bad\nid"), true),
                 nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid);
        QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), sessBus, QStringLiteral(":1.999999"), true),
                 nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid);
        QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), QDBusConnection(QStringLiteral("disconnected_test_bus")), validCaller, true),
                 nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid);
        QCOMPARE(adaptor->callCount, callsBeforeNeg);

        // 5. PID/UID mismatch (D-Bus UID != /proc/<pid> UID) fails closed.
        helper.setProcessInfoResolver([](quint32, quint32& realUid, quint64& startTime, QString&) {
            realUid = static_cast<quint32>(::geteuid()) + 1u;
            startTime = 12345ULL;
            return true;
        });
        QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), sessBus, validCaller, true),
                 nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid);
        QCOMPARE(adaptor->callCount, callsBeforeNeg);

        // 6. Zero start-time (PID reuse / unreadable stat) fails closed.
        helper.setProcessInfoResolver([](quint32, quint32& realUid, quint64& startTime, QString&) {
            realUid = static_cast<quint32>(::geteuid());
            startTime = 0ULL;
            return true;
        });
        QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), sessBus, validCaller, true),
                 nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid);
        QCOMPARE(adaptor->callCount, callsBeforeNeg);

        // 7. Cross-UID caller on non-root unprivileged service fails closed even if /proc UID matches D-Bus UID.
        if (::geteuid() != 0) {
            const quint32 otherUid = static_cast<quint32>(::geteuid()) + 1u;
            helper.setBusPeerResolver([otherUid](const QDBusConnection&, const QString&, quint32& pid, quint32& uid, QString&) {
                pid = static_cast<quint32>(QCoreApplication::applicationPid());
                uid = otherUid;
                return true;
            });
            helper.setProcessInfoResolver([otherUid](quint32, quint32& realUid, quint64& startTime, QString&) {
                realUid = otherUid;
                startTime = 99999ULL;
                return true;
            });
            QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), sessBus, validCaller, true),
                     nova::appkit::PolkitHelper::AuthResult::CallerIdentityInvalid);
            QCOMPARE(adaptor->callCount, callsBeforeNeg);
        }

        // 8. Missing Polkit Authority returns ServiceUnavailable cleanly.
        authBus.unregisterService(QStringLiteral("org.freedesktop.PolicyKit1"));
        QCOMPARE(helper.checkCallerAction(QStringLiteral("org.novaos.backup.privileged-target"), sessBus, validCaller, true),
                 nova::appkit::PolkitHelper::AuthResult::ServiceUnavailable);

        QDBusConnection::disconnectFromBus(sessBusName);
        QDBusConnection::disconnectFromBus(authBusName);
        stopDbusDaemon(dbusProc);
    }

    void enforcesPrivateXdgRuntimeLockWithoutTmpFallback() {
        const QByteArray oldXdg = qgetenv("XDG_RUNTIME_DIR");
        std::unique_ptr<nova::appkit::PrivateRuntimeLock> lock;
        bool alreadyRunning = false;
        QString err;

        // 1. Empty XDG_RUNTIME_DIR must fail without falling back to /tmp.
        qunsetenv("XDG_RUNTIME_DIR");
        QVERIFY(!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), lock, alreadyRunning, err));
        QVERIFY(!alreadyRunning);
        QVERIFY(!err.isEmpty());
        QVERIFY(!QFile::exists(QStringLiteral("/tmp/nova-test-daemon.lock")));

        // 2. Shared /tmp itself must be rejected.
        qputenv("XDG_RUNTIME_DIR", QByteArray("/tmp"));
        QVERIFY(!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), lock, alreadyRunning, err));
        QVERIFY(!alreadyRunning);

        // 3. Symlinked XDG_RUNTIME_DIR must be rejected.
        QTemporaryDir ws;
        QVERIFY(ws.isValid());
        const QString realRt = ws.filePath(QStringLiteral("rt-real"));
        QVERIFY(QDir().mkpath(realRt));
        QCOMPARE(::chmod(QFile::encodeName(realRt).constData(), 0700), 0);
        const QString linkRt = ws.filePath(QStringLiteral("rt-link"));
        QVERIFY(QFile::link(realRt, linkRt));
        qputenv("XDG_RUNTIME_DIR", linkRt.toUtf8());
        QVERIFY(!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), lock, alreadyRunning, err));
        QVERIFY(!alreadyRunning);

        // 4. Over-permissive group/world mode (0755) must be rejected.
        QCOMPARE(::chmod(QFile::encodeName(realRt).constData(), 0755), 0);
        qputenv("XDG_RUNTIME_DIR", realRt.toUtf8());
        QVERIFY(!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), lock, alreadyRunning, err));
        QVERIFY(!alreadyRunning);

        // 5. Private 0700 XDG_RUNTIME_DIR succeeds, enforces exclusive contention, and releases on reset.
        QCOMPARE(::chmod(QFile::encodeName(realRt).constData(), 0700), 0);
        QVERIFY(nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), lock, alreadyRunning, err));
        QVERIFY(lock != nullptr);
        QVERIFY(!alreadyRunning);

        std::unique_ptr<nova::appkit::PrivateRuntimeLock> secondLock;
        QVERIFY(!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), secondLock, alreadyRunning, err));
        QVERIFY(alreadyRunning);

        lock.reset();
        QVERIFY(nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), secondLock, alreadyRunning, err));
        QVERIFY(secondLock != nullptr);
        secondLock.reset();

        // 6. Symlinked lock file target inside private novaos dir must be rejected (O_NOFOLLOW).
        const QString symLockPath = realRt + QStringLiteral("/novaos/nova-sym-daemon.lock");
        QVERIFY(QFile::link(QStringLiteral("/tmp/outside-lock-target"), symLockPath));
        QVERIFY(!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-sym-daemon"), lock, alreadyRunning, err));
        QVERIFY(!alreadyRunning);
        QFile::remove(symLockPath);

        // 6b. Unsafe or symlinked novaos runtime subdir itself must also be rejected.
        const QString subRt = ws.filePath(QStringLiteral("rt-subcheck"));
        QVERIFY(QDir().mkpath(subRt));
        QCOMPARE(::chmod(QFile::encodeName(subRt).constData(), 0700), 0);
        const QString decoySubTarget = ws.filePath(QStringLiteral("decoy-sub"));
        QVERIFY(QDir().mkpath(decoySubTarget));
        QVERIFY(QFile::link(decoySubTarget, subRt + QStringLiteral("/novaos")));
        qputenv("XDG_RUNTIME_DIR", subRt.toUtf8());
        QVERIFY(!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), lock, alreadyRunning, err));
        QVERIFY(!alreadyRunning);
        QFile::remove(subRt + QStringLiteral("/novaos"));
        QVERIFY(QDir().mkpath(subRt + QStringLiteral("/novaos")));
        QCOMPARE(::chmod(QFile::encodeName(subRt + QStringLiteral("/novaos")).constData(), 0755), 0);
        QVERIFY(!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), lock, alreadyRunning, err));
        QVERIFY(!alreadyRunning);
        qputenv("XDG_RUNTIME_DIR", realRt.toUtf8());

        // 7. Corrupt / truncated lock file must NOT cause permanent lockout (recovers cleanly).
        const QString corruptLockPath = realRt + QStringLiteral("/novaos/nova-test-daemon.lock");
        {
            QFile f(corruptLockPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("corrupt\0garbage");
        }
        QVERIFY(nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), lock, alreadyRunning, err));
        QVERIFY(lock != nullptr);
        lock.reset();

        // 8. Simulated PID reuse: pre-existing lock file containing a live unrelated PID (PID 1)
        //    without an active flock must recover cleanly without unsafe stale-lock breakage.
        {
            QFile f(corruptLockPath);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("1\n");
        }
        QVERIFY(nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), lock, alreadyRunning, err));
        QVERIFY(lock != nullptr);
        lock.reset();

        // 9. Multi-process live contention and immediate recovery after SIGKILL crash.
        QProcess holder;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("XDG_RUNTIME_DIR"), realRt);
        env.insert(QStringLiteral("NOVA_TEST_HOLD_LOCK"), QStringLiteral("nova-test-daemon"));
        holder.setProcessEnvironment(env);
        holder.start(QCoreApplication::applicationFilePath(), {});
        QVERIFY2(holder.waitForStarted(3000), qPrintable(holder.errorString()));
        QVERIFY2(holder.waitForReadyRead(3000), "Lock holder child did not signal readiness");
        QVERIFY(holder.readAllStandardOutput().contains("LOCKED"));

        // While live child holds flock, another process/caller fails closed with alreadyRunning=true.
        std::unique_ptr<nova::appkit::PrivateRuntimeLock> contender;
        QVERIFY(!nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), contender, alreadyRunning, err));
        QVERIFY(alreadyRunning);

        // Simulate abrupt crash (SIGKILL) -> kernel releases flock immediately with zero stale lockout.
        holder.kill();
        QVERIFY(holder.waitForFinished(3000));

        QVERIFY(nova::appkit::acquirePrivateRuntimeLock(
            QStringLiteral("nova-test-daemon"), contender, alreadyRunning, err));
        QVERIFY(contender != nullptr);
        QVERIFY(!alreadyRunning);
        contender.reset();

        if (oldXdg.isEmpty()) {
            qunsetenv("XDG_RUNTIME_DIR");
        } else {
            qputenv("XDG_RUNTIME_DIR", oldXdg);
        }
    }
};

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    if (qEnvironmentVariableIsSet("NOVA_TEST_HOLD_LOCK")) {
        const QString lockName = qEnvironmentVariable("NOVA_TEST_HOLD_LOCK");
        std::unique_ptr<nova::appkit::PrivateRuntimeLock> held;
        bool alreadyRunning = false;
        QString err;
        if (!nova::appkit::acquirePrivateRuntimeLock(lockName, held, alreadyRunning, err)) {
            std::fprintf(stderr, "lock holder failed: %s\n", qPrintable(err));
            return 2;
        }
        std::printf("LOCKED\n");
        std::fflush(stdout);
        std::string line;
        std::getline(std::cin, line);
        return 0;
    }
    TestPolkitHardening tc;
    return QTest::qExec(&tc, argc, argv);
}
#include "tst_polkit_hardening.moc"
