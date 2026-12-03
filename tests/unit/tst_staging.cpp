#include "nova/appkit/NovaRuntimePaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSet>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

class TestStaging : public QObject {
    Q_OBJECT

private slots:
    void resolveExecutablePrefersOverrideAndPathAndSkipsNonExecutable();
    void resolveDataDirsIncludesRelocatableAndStandardPaths();
    void desktopEntriesMatchBuiltAppsAndIcons();
    void cmakeDestdirInstallStagesRuntimeLayoutCleanly();
};

namespace {

QString createDummyExecutable(const QDir& dir, const QString& name, bool makeExecutable = true) {
    const QString filePath = dir.filePath(name);
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return {};
    }
    file.write("#!/bin/sh\nexit 0\n");
    file.close();
    QFile::Permissions perms =
        QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther;
    if (makeExecutable) {
        perms |= QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther;
    }
    QFile::setPermissions(filePath, perms);
    return filePath;
}

}  // namespace

void TestStaging::resolveExecutablePrefersOverrideAndPathAndSkipsNonExecutable() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QDir dir(tempDir.path());

    const QString pathBinDir = dir.filePath(QStringLiteral("path-bin"));
    QVERIFY(QDir().mkpath(pathBinDir));
    const QString pathBin = createDummyExecutable(QDir(pathBinDir), QStringLiteral("nova-test-tool"), true);
    QVERIFY(!pathBin.isEmpty());

    const QString overrideBin = createDummyExecutable(dir, QStringLiteral("override-tool"), true);
    const QString nonExecBin = createDummyExecutable(dir, QStringLiteral("non-exec-tool"), false);
    QVERIFY(!overrideBin.isEmpty());
    QVERIFY(!nonExecBin.isEmpty());

    const QByteArray oldPath = qgetenv("PATH");
    qputenv("PATH", pathBinDir.toUtf8() + ":" + oldPath);

    // Explicit executable override takes highest priority.
    const QString fromOverride = nova::appkit::resolveNovaExecutable(
        QStringLiteral("nova-test-tool"), overrideBin, nonExecBin);
    QCOMPARE(fromOverride, QFileInfo(overrideBin).absoluteFilePath());

    // Non-executable override is ignored in favor of $PATH resolution.
    const QString fromPath = nova::appkit::resolveNovaExecutable(
        QStringLiteral("nova-test-tool"), nonExecBin, QString());
    QCOMPARE(fromPath, QFileInfo(pathBin).absoluteFilePath());

    // Dev fallback works only when executable, while missing binaries return empty.
    const QString missing = nova::appkit::resolveNovaExecutable(
        QStringLiteral("nova-definitely-missing-tool"), QString(), nonExecBin);
    QVERIFY(missing.isEmpty());

    const QString fallback = nova::appkit::resolveNovaExecutable(
        QStringLiteral("nova-definitely-missing-tool"), QString(), overrideBin);
    QCOMPARE(fallback, QFileInfo(overrideBin).absoluteFilePath());

    // Rejects empty, traversal, path-containing names, and directory targets.
    QVERIFY(nova::appkit::resolveNovaExecutable(QString(), overrideBin, overrideBin).isEmpty());
    QVERIFY(nova::appkit::resolveNovaExecutable(QStringLiteral(".."), overrideBin, overrideBin).isEmpty());
    QVERIFY(nova::appkit::resolveNovaExecutable(QStringLiteral("bad/name"), overrideBin, overrideBin).isEmpty());
    QVERIFY(nova::appkit::resolveNovaExecutable(QStringLiteral("path-bin"), pathBinDir, QString()).isEmpty());
    QVERIFY(nova::appkit::resolveNovaDataDirs(QStringLiteral("../etc")).isEmpty());

    qputenv("PATH", oldPath);
}

void TestStaging::resolveDataDirsIncludesRelocatableAndStandardPaths() {
    const QString devFallback = QStringLiteral("/tmp/nova-dev-wallpapers");
    const QStringList dirs =
        nova::appkit::resolveNovaDataDirs(QStringLiteral("wallpapers"), devFallback);

    QVERIFY(dirs.size() >= 3);
    const QString expectedReloc = QDir::cleanPath(
        QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("../share/novaos/wallpapers")));
    QCOMPARE(dirs.first(), expectedReloc);
    QVERIFY(dirs.contains(QStringLiteral("/usr/share/novaos/wallpapers")));
    QCOMPARE(dirs.last(), devFallback);

    // Ensure duplicates are suppressed.
    const QSet<QString> unique(dirs.cbegin(), dirs.cend());
    QCOMPARE(unique.size(), dirs.size());
}

void TestStaging::desktopEntriesMatchBuiltAppsAndIcons() {
    const QString sourceDir = QStringLiteral(NOVA_SOURCE_DIR);
    const QStringList apps = {
        QStringLiteral("nova-backup"),
        QStringLiteral("nova-finder"),
        QStringLiteral("nova-performance"),
        QStringLiteral("nova-preview"),
        QStringLiteral("nova-security"),
        QStringLiteral("nova-settings"),
        QStringLiteral("nova-terminal"),
        QStringLiteral("nova-updater"),
    };

    for (const QString& app : apps) {
        const QString desktopPath =
            QStringLiteral("%1/applications/%2/%2.desktop").arg(sourceDir, app);
        QVERIFY2(QFileInfo::exists(desktopPath), qPrintable(desktopPath));

        QSettings entry(desktopPath, QSettings::IniFormat);
        entry.beginGroup(QStringLiteral("Desktop Entry"));
        const QString execLine = entry.value(QStringLiteral("Exec")).toString();
        const QString iconName = entry.value(QStringLiteral("Icon")).toString();
        entry.endGroup();

        QCOMPARE(execLine, app);
        QVERIFY(!iconName.isEmpty());
        const QString iconPath =
            QStringLiteral("%1/branding/icons/%2.svg").arg(sourceDir, iconName);
        QVERIFY2(QFileInfo::exists(iconPath), qPrintable(iconPath));
    }
}

void TestStaging::cmakeDestdirInstallStagesRuntimeLayoutCleanly() {
    const QString cmakeBin = QStandardPaths::findExecutable(QStringLiteral("cmake"));
    QVERIFY(!cmakeBin.isEmpty());

    QTemporaryDir stagingDir;
    QVERIFY(stagingDir.isValid());

    QProcess installProc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("DESTDIR"), stagingDir.path());
    installProc.setProcessEnvironment(env);
    installProc.start(cmakeBin, {QStringLiteral("--install"), QStringLiteral(NOVA_BINARY_DIR)});
    QVERIFY(installProc.waitForFinished(30000));
    QCOMPARE(installProc.exitStatus(), QProcess::NormalExit);
    QVERIFY2(installProc.exitCode() == 0,
             installProc.readAllStandardError().constData());

    QString prefixRel = QStringLiteral(NOVA_INSTALL_PREFIX_VAL);
    while (prefixRel.startsWith(QLatin1Char('/'))) {
        prefixRel.remove(0, 1);
    }
    const QDir stageRoot(
        prefixRel.isEmpty() ? stagingDir.path()
                            : QDir(stagingDir.path()).filePath(prefixRel));

    const QStringList expectedBins = {
        QStringLiteral("nova-shell"),
        QStringLiteral("nova-settings"),
        QStringLiteral("nova-finder"),
        QStringLiteral("nova-terminal"),
        QStringLiteral("nova-preview"),
        QStringLiteral("nova-backup"),
        QStringLiteral("nova-backup-daemon"),
        QStringLiteral("nova-performance"),
        QStringLiteral("nova-performance-daemon"),
        QStringLiteral("nova-security"),
        QStringLiteral("nova-security-daemon"),
        QStringLiteral("nova-updater"),
        QStringLiteral("nova-updater-daemon"),
    };
    for (const QString& bin : expectedBins) {
        const QFileInfo fi(stageRoot.filePath(QStringLiteral("bin/") + bin));
        QVERIFY2(fi.exists() && fi.isExecutable(), qPrintable(fi.filePath()));
    }

    const QStringList expectedQmlModules = {
        QStringLiteral("Nova/DesignSystem"),
        QStringLiteral("Nova/AppKit"),
        QStringLiteral("Nova/Dock"),
        QStringLiteral("Nova/Launchpad"),
        QStringLiteral("Nova/Shell"),
        QStringLiteral("Nova/Settings"),
        QStringLiteral("Nova/Finder"),
        QStringLiteral("Nova/Terminal"),
        QStringLiteral("Nova/Preview"),
        QStringLiteral("Nova/Performance"),
        QStringLiteral("Nova/Security"),
        QStringLiteral("Nova/Updater"),
        QStringLiteral("Nova/Backup"),
    };
    for (const QString& mod : expectedQmlModules) {
        const QDir modDir(
            stageRoot.filePath(QStringLiteral("%1/%2").arg(QStringLiteral(NOVA_INSTALL_QMLDIR_REL), mod)));
        QVERIFY2(modDir.exists(), qPrintable(modDir.path()));
        QVERIFY2(QFileInfo::exists(modDir.filePath(QStringLiteral("qmldir"))),
                 qPrintable(modDir.path()));
        QVERIFY2(modDir.entryList({QStringLiteral("*.a"), QStringLiteral("*.qrc")}, QDir::Files).isEmpty(),
                 qPrintable(modDir.path()));
    }

    QVERIFY(!QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/applications/nova-shell.desktop"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/applications/nova-settings.desktop"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/novaos/wallpapers/nova-aurora-dark.svg"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/novaos/wallpapers/nova-aurora-light.svg"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/novaos/brand-tokens.json"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/icons/hicolor/scalable/apps/nova-logo.svg"))));
    QVERIFY(QFileInfo(stageRoot.filePath(QStringLiteral("bin/nova-wayland-session"))).isExecutable());
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/wayland-sessions/nova-wayland.desktop"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("lib/systemd/user/nova-session.target"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("lib/systemd/user/nova-backup-daemon.service"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/dbus-1/services/org.novaos.Backup1.service"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/polkit-1/actions/org.novaos.backup.policy"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("lib/tmpfiles.d/novaos.conf"))));
    const QString stagedSddmConf =
        stageRoot.filePath(QStringLiteral("lib/sddm/sddm.conf.d/90-nova-wayland.conf"));
    QVERIFY(QFileInfo::exists(stagedSddmConf));
    {
        QFile sddmFile(stagedSddmConf);
        QVERIFY(sddmFile.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString sddmText = QString::fromUtf8(sddmFile.readAll());
        QVERIFY(sddmText.contains(QStringLiteral("DisplayServer=wayland")));
        QVERIFY(!sddmText.contains(QStringLiteral("[Autologin]")));
        QVERIFY(!sddmText.contains(QStringLiteral("User=")));
    }
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/selinux/packages/nova/nova_os.te"))));
    QVERIFY(QFileInfo::exists(stageRoot.filePath(QStringLiteral("share/selinux/packages/nova/nova_os.fc"))));
    QVERIFY(QFileInfo(stageRoot.filePath(QStringLiteral("libexec/anaconda/nova-webui-opener"))).isExecutable());
    QVERIFY(!QDir(stageRoot.filePath(QStringLiteral("include"))).exists());
}

QTEST_MAIN(TestStaging)
#include "tst_staging.moc"
