#include <QtTest>

#include <QDBusAbstractAdaptor>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QFile>
#include <QMetaObject>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>

#include "PerformanceClient.h"
#include "PerformanceService.h"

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

class PerfMockPolkitAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PolicyKit1.Authority")

public:
    QDBusConnection* bus = nullptr;
    bool denyProfile = false;
    bool challengeProfile = false;

    explicit PerfMockPolkitAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    void CheckAuthorization(const TestPolkitSubject&,
                            const QString& actionId,
                            const QMap<QString, QString>&,
                            uint,
                            const QString&,
                            const QDBusMessage& msg) {
        const bool isTarget = (actionId == QLatin1String("org.novaos.performance.set-profile"));
        const bool challenge = challengeProfile && isTarget;
        const bool authorized = !(challenge || (denyProfile && isTarget));
        QDBusArgument arg;
        arg.beginStructure();
        arg << authorized << challenge << QMap<QString, QString>{};
        arg.endStructure();
        msg.setDelayedReply(true);
        bus->send(msg.createReply(QVariant::fromValue(arg)));
    }
};

class PerfMockPpdPropsAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.DBus.Properties")

public:
    QString activeProfile{QStringLiteral("balanced")};

    explicit PerfMockPpdPropsAdaptor(QObject* parent) : QDBusAbstractAdaptor(parent) {}

public slots:
    QDBusVariant Get(const QString&, const QString& prop) {
        if (prop == QLatin1String("ActiveProfile")) return QDBusVariant(activeProfile);
        return QDBusVariant(QString());
    }
    void Set(const QString&, const QString& prop, const QDBusVariant& val) {
        if (prop == QLatin1String("ActiveProfile")) {
            activeProfile = val.variant().toString();
        }
    }
};

class MockSystemBusWorker : public QObject {
    Q_OBJECT

public:
    explicit MockSystemBusWorker(QString busAddr)
        : m_busAddr(std::move(busAddr)),
          m_bus(QDBusConnection::connectToBus(m_busAddr, QStringLiteral("perf-mock-sys"))) {}

    ~MockSystemBusWorker() override {
        QDBusConnection::disconnectFromBus(QStringLiteral("perf-mock-sys"));
    }

public slots:
    void init() {
        qDBusRegisterMetaType<TestPolkitSubject>();
        qDBusRegisterMetaType<QMap<QString, QString>>();

        auto* polObj = new QObject(this);
        m_polkit = new PerfMockPolkitAdaptor(polObj);
        m_polkit->bus = &m_bus;
        m_bus.registerObject(QStringLiteral("/org/freedesktop/PolicyKit1/Authority"),
                             polObj, QDBusConnection::ExportAdaptors);
        m_bus.registerService(QStringLiteral("org.freedesktop.PolicyKit1"));

        auto* ppdObj = new QObject(this);
        m_ppd = new PerfMockPpdPropsAdaptor(ppdObj);
        m_bus.registerObject(QStringLiteral("/org/freedesktop/UPower/PowerProfiles"),
                             ppdObj, QDBusConnection::ExportAdaptors);
        m_bus.registerService(QStringLiteral("org.freedesktop.UPower.PowerProfiles"));

        emit ready();
    }

    void setDenyProfile(bool deny) {
        if (m_polkit != nullptr) m_polkit->denyProfile = deny;
    }

    void setChallengeProfile(bool challenge) {
        if (m_polkit != nullptr) m_polkit->challengeProfile = challenge;
    }

    QString activePpdProfile() const {
        return m_ppd != nullptr ? m_ppd->activeProfile : QString();
    }

signals:
    void ready();

private:
    QString m_busAddr;
    QDBusConnection m_bus;
    PerfMockPolkitAdaptor* m_polkit = nullptr;
    PerfMockPpdPropsAdaptor* m_ppd = nullptr;
};

class ServiceHostWorker : public QObject {
    Q_OBJECT

public:
    explicit ServiceHostWorker(QString busAddr)
        : m_busAddr(std::move(busAddr)),
          m_svcBus(QDBusConnection::connectToBus(m_busAddr, QStringLiteral("perf-svc-bus"))),
          m_sysBus(QDBusConnection::connectToBus(m_busAddr, QStringLiteral("perf-svc-sys"))) {}

    ~ServiceHostWorker() override {
        delete m_service;
        QDBusConnection::disconnectFromBus(QStringLiteral("perf-svc-bus"));
        QDBusConnection::disconnectFromBus(QStringLiteral("perf-svc-sys"));
    }

public slots:
    void startService() {
        if (m_service == nullptr) {
            m_service = new nova::performance::PerformanceService(m_svcBus, m_sysBus);
        }
        QVERIFY(m_service->startService());
        emit started();
    }

    void stopService() {
        if (m_service != nullptr) m_service->stopService();
    }

signals:
    void started();

private:
    QString m_busAddr;
    QDBusConnection m_svcBus;
    QDBusConnection m_sysBus;
    nova::performance::PerformanceService* m_service = nullptr;
};

class PerformanceCenterTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        m_busAddr = startPrivateDbusDaemon(m_dbusDaemon);
        QVERIFY2(!m_busAddr.isEmpty(), "Isolated dbus-daemon failed to start");

        m_mockThread = new QThread(this);
        m_mockWorker = new MockSystemBusWorker(m_busAddr);
        m_mockWorker->moveToThread(m_mockThread);
        connect(m_mockThread, &QThread::finished, m_mockWorker, &QObject::deleteLater);
        QSignalSpy mockReady(m_mockWorker, &MockSystemBusWorker::ready);
        m_mockThread->start();
        QMetaObject::invokeMethod(m_mockWorker, &MockSystemBusWorker::init, Qt::QueuedConnection);
        QVERIFY(mockReady.wait(4000));

        m_svcThread = new QThread(this);
        m_svcWorker = new ServiceHostWorker(m_busAddr);
        m_svcWorker->moveToThread(m_svcThread);
        connect(m_svcThread, &QThread::finished, m_svcWorker, &QObject::deleteLater);
        QSignalSpy svcReady(m_svcWorker, &ServiceHostWorker::started);
        m_svcThread->start();
        QMetaObject::invokeMethod(m_svcWorker, &ServiceHostWorker::startService, Qt::QueuedConnection);
        QVERIFY(svcReady.wait(4000));
    }

    void cleanupTestCase() {
        m_svcThread->quit();
        m_svcThread->wait(3000);
        m_mockThread->quit();
        m_mockThread->wait(3000);
        if (m_dbusDaemon.state() != QProcess::NotRunning) {
            m_dbusDaemon.terminate();
            m_dbusDaemon.waitForFinished(2000);
        }
    }

    void dbusTelemetryProfilesPolkitAndDisconnect() {
        const QDBusConnection clientBus =
            QDBusConnection::connectToBus(m_busAddr, QStringLiteral("perf-client-bus"));
        QVERIFY(clientBus.isConnected());

        nova::performance::PerformanceClient client(clientBus, false);
        client.setAutoRefresh(false);
        QTRY_VERIFY_WITH_TIMEOUT(client.isServiceAvailable(), 4000);
        QVERIFY(!client.cpuModel().isEmpty());
        QVERIFY(client.logicalCores() >= 1);
        QCOMPARE(client.cores().size(), client.logicalCores());
        QVERIFY(!client.memorySummary().isEmpty());
        QVERIFY(client.cpuHistory().size() >= 1);
        QVERIFY(client.memHistory().size() >= 1);
        QCOMPARE(client.profileService(), QStringLiteral("org.freedesktop.UPower.PowerProfiles"));
        QCOMPARE(client.currentProfile(), QStringLiteral("Balanced"));

        // Duplicate daemon registration on the same bus must fail cleanly without spawning a duplicate worker.
        nova::performance::PerformanceService duplicate(clientBus, clientBus);
        QVERIFY(!duplicate.startService());

        // Bounded history memory cap (40 points) even across repeated async polls.
        for (int i = 0; i < 45; ++i) {
            client.refreshNow();
            QTRY_VERIFY_WITH_TIMEOUT(!client.isBusy(), 3000);
        }
        QVERIFY(client.cpuHistory().size() <= client.maxHistoryPoints());
        QVERIFY(client.memHistory().size() <= client.maxHistoryPoints());

        // Switch profile via async D-Bus + Polkit Authorized -> PowerProfiles
        QVERIFY(client.setProfile(QStringLiteral("Performance")));
        QTRY_COMPARE_WITH_TIMEOUT(client.currentProfile(), QStringLiteral("Performance"), 4000);

        QVERIFY(client.setProfile(QStringLiteral("Power Saver")));
        QTRY_COMPARE_WITH_TIMEOUT(client.currentProfile(), QStringLiteral("Power Saver"), 4000);

        // Unsupported / Custom profile rejection via async D-Bus error reply
        QVERIFY(client.setProfile(QStringLiteral("Custom")));
        QTRY_VERIFY_WITH_TIMEOUT(client.lastError().contains(QStringLiteral("unsupported")), 4000);

        QVERIFY(client.setProfile(QStringLiteral("overclock-max")));
        QTRY_VERIFY_WITH_TIMEOUT(client.lastError().contains(QStringLiteral("Invalid")), 4000);

        // Polkit authorization failure must block profile mutation cleanly
        QMetaObject::invokeMethod(m_mockWorker, "setDenyProfile", Qt::BlockingQueuedConnection, Q_ARG(bool, true));
        QVERIFY(client.setProfile(QStringLiteral("Balanced")));
        QTRY_VERIFY_WITH_TIMEOUT(client.lastError().contains(QStringLiteral("Polkit")), 4000);
        QCOMPARE(client.currentProfile(), QStringLiteral("Power Saver"));

        // NeedsAuthOrAuthorized (isAuthorized=false, isChallenge=true) MUST also fail closed!
        QMetaObject::invokeMethod(m_mockWorker, "setDenyProfile", Qt::BlockingQueuedConnection, Q_ARG(bool, false));
        QMetaObject::invokeMethod(m_mockWorker, "setChallengeProfile", Qt::BlockingQueuedConnection, Q_ARG(bool, true));
        QVERIFY(client.setProfile(QStringLiteral("Balanced")));
        QTRY_VERIFY_WITH_TIMEOUT(client.lastError().contains(QStringLiteral("Polkit")), 4000);
        QCOMPARE(client.currentProfile(), QStringLiteral("Power Saver"));
        QMetaObject::invokeMethod(m_mockWorker, "setChallengeProfile", Qt::BlockingQueuedConnection, Q_ARG(bool, false));

        // Direct service call without valid D-Bus caller identity must fail closed even when Polkit is active
        {
            nova::performance::PerformanceService idSvc(clientBus, clientBus, QStringLiteral("/nonexistent"));
            QString idErrName;
            QString idErrMsg;
            QVERIFY(idSvc.applyProfile(QStringLiteral("Balanced"), idErrName, idErrMsg, QString()).isEmpty());
            QCOMPARE(idErrName, QStringLiteral("org.novaos.Performance.Unauthorized"));
            idErrName.clear();
            QVERIFY(idSvc.applyProfile(QStringLiteral("Balanced"), idErrName, idErrMsg, QStringLiteral(":1.999999")).isEmpty());
            QCOMPARE(idErrName, QStringLiteral("org.novaos.Performance.Unauthorized"));
        }

        // Service disconnect & live reconnection recovery
        QMetaObject::invokeMethod(m_svcWorker, &ServiceHostWorker::stopService, Qt::BlockingQueuedConnection);
        QTRY_VERIFY_WITH_TIMEOUT(!client.isServiceAvailable(), 3000);

        QSignalSpy restartSpy(m_svcWorker, &ServiceHostWorker::started);
        QMetaObject::invokeMethod(m_svcWorker, &ServiceHostWorker::startService, Qt::QueuedConnection);
        QVERIFY(restartSpy.wait(4000));
        QTRY_VERIFY_WITH_TIMEOUT(client.isServiceAvailable(), 4000);

        // Malformed IPC output from worker must fallback cleanly without crashing
        QTemporaryDir badDir;
        QVERIFY(badDir.isValid());
        const QString badScript = badDir.filePath(QStringLiteral("bad-perfd.sh"));
        QFile f(badScript);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("#!/bin/sh\nwhile read -r line; do echo '{corrupt-json'; done\n");
        f.close();
        QVERIFY(f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

        nova::performance::PerformanceService badSvc(clientBus, clientBus, badScript);
        QCOMPARE(badSvc.collectSnapshotJson(), QStringLiteral("{}"));

        // Missing Polkit authority on system bus must fail closed when applying a profile
        nova::performance::PerformanceService noPolkitSvc(
            clientBus, QDBusConnection(QStringLiteral("perf_no_polkit_bus")), badScript);
        QString errName;
        QString errMsg;
        QVERIFY(noPolkitSvc.applyProfile(QStringLiteral("Balanced"), errName, errMsg).isEmpty());
        QCOMPARE(errName, QStringLiteral("org.novaos.Performance.PolkitUnavailable"));

        QDBusConnection::disconnectFromBus(QStringLiteral("perf-client-bus"));
    }

private:
    QProcess m_dbusDaemon;
    QString m_busAddr;
    QThread* m_mockThread = nullptr;
    MockSystemBusWorker* m_mockWorker = nullptr;
    QThread* m_svcThread = nullptr;
    ServiceHostWorker* m_svcWorker = nullptr;
};

QTEST_MAIN(PerformanceCenterTest)
#include "tst_performance_center.moc"
