#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>

namespace {

QString sourcePath(const QString& relative) {
    return QDir(QStringLiteral(NOVA_SOURCE_DIR)).filePath(relative);
}

QString readTextFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

QJsonDocument readJsonFile(const QString& path) {
    const QByteArray bytes = readTextFile(path).toUtf8();
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError) {
        return {};
    }
    return doc;
}

struct PlanValidationResult {
    bool valid = false;
    QString reason;
};

bool isKnownProfile(const QJsonArray& profiles, const QString& id, QJsonObject* matched = nullptr) {
    for (const QJsonValue& val : profiles) {
        const QJsonObject obj = val.toObject();
        if (obj.value(QStringLiteral("id")).toString() == id) {
            if (matched) {
                *matched = obj;
            }
            return true;
        }
    }
    return false;
}

PlanValidationResult validateProfileObject(const QJsonObject& profile) {
    const QString id = profile.value(QStringLiteral("id")).toString().trimmed();
    if (id.isEmpty()) {
        return {false, QStringLiteral("empty_profile_id")};
    }
    if (profile.value(QStringLiteral("allow_automatic_wipe")).toBool(true)) {
        return {false, QStringLiteral("automatic_wipe_forbidden")};
    }
    if (!profile.value(QStringLiteral("requires_explicit_confirmation")).toBool(false)) {
        return {false, QStringLiteral("missing_confirmation_policy")};
    }
    return {true, QStringLiteral("ok")};
}

PlanValidationResult validateSyntheticStorageCase(const QJsonObject& scenario,
                                                  const QJsonObject& registry) {
    const QJsonArray profiles = registry.value(QStringLiteral("profiles")).toArray();
    const QJsonObject floors = registry.value(QStringLiteral("storage_floors")).toObject();

    const QString profileId = scenario.value(QStringLiteral("profile_id")).toString();
    QJsonObject profile;
    if (!isKnownProfile(profiles, profileId, &profile)) {
        return {false, QStringLiteral("unknown_profile")};
    }

    const QJsonObject disk = scenario.value(QStringLiteral("target_disk")).toObject();
    const QJsonObject plan = scenario.value(QStringLiteral("proposed_plan")).toObject();

    const QString diskId = disk.value(QStringLiteral("synthetic_id")).toString();
    if (diskId.startsWith(QStringLiteral("/dev/"))) {
        return {false, QStringLiteral("host_block_device_forbidden")};
    }
    if (plan.value(QStringLiteral("clearpart_all")).toBool(false)) {
        return {false, QStringLiteral("clearpart_all_forbidden")};
    }
    if (!disk.value(QStringLiteral("mounted_partitions")).toArray().isEmpty()) {
        return {false, QStringLiteral("mounted_target_partitions")};
    }
    if (profile.value(QStringLiteral("destructive")).toBool(true) &&
        !plan.value(QStringLiteral("erase_confirmed")).toBool(false)) {
        return {false, QStringLiteral("missing_explicit_confirmation")};
    }
    if (plan.value(QStringLiteral("efi_encrypted")).toBool(false)) {
        return {false, QStringLiteral("encrypted_efi_forbidden")};
    }

    const bool hasForeignEfi = !disk.value(QStringLiteral("existing_efi_bootloaders")).toArray().isEmpty();
    if (hasForeignEfi && plan.value(QStringLiteral("format_existing_efi")).toBool(false)) {
        return {false, QStringLiteral("foreign_efi_reformat_blocked")};
    }

    const int efiMin = floors.value(QStringLiteral("efi_min_mib")).toInt(500);
    const int bootMin = floors.value(QStringLiteral("boot_min_mib")).toInt(1024);
    const int rootMin = floors.value(QStringLiteral("root_min_gib")).toInt(20);

    if (scenario.value(QStringLiteral("firmware")).toString() == QStringLiteral("UEFI") &&
        plan.value(QStringLiteral("efi_size_mib")).toInt() < efiMin) {
        return {false, QStringLiteral("insufficient_efi_space")};
    }
    if (plan.value(QStringLiteral("boot_size_mib")).toInt() < bootMin) {
        return {false, QStringLiteral("insufficient_boot_space")};
    }
    if (plan.value(QStringLiteral("root_size_gib")).toInt() < rootMin ||
        disk.value(QStringLiteral("size_gib")).toInt() < rootMin) {
        return {false, QStringLiteral("insufficient_root_space")};
    }

    if (profile.value(QStringLiteral("luks_required")).toBool(false) &&
        (!plan.value(QStringLiteral("encrypt_root")).toBool(false) ||
         plan.value(QStringLiteral("luks_version")).toString() != QStringLiteral("luks2"))) {
        return {false, QStringLiteral("luks2_required")};
    }

    const QJsonArray subvols = plan.value(QStringLiteral("subvolumes")).toArray();
    for (const QString& req : {QStringLiteral("@root"), QStringLiteral("@home"),
                               QStringLiteral("@var_log"), QStringLiteral("@snapshots")}) {
        if (!subvols.contains(req)) {
            return {false, QStringLiteral("missing_required_subvolume")};
        }
    }

    return {true, QStringLiteral("ok")};
}

}  // namespace

class TestInstaller : public QObject {
    Q_OBJECT

private slots:
    void testDocumentationAndAssetsPresent();
    void testKickstartValidationAndSafetyRules();
    void testDependencyAuditHonesty();
    void testAnacondaConfigAndBranding();
    void testWebUiOpenerLoopbackBoundary();
    void testInstallProfilesAndInvalidRejection();
    void testSyntheticStorageFixtures();
    void testLiveDracutConfigAndInitramfsVerifier();
    void testLiveUserSddmAndSessionIntegration();
    void testSpiceClipboardAndQemuIntegration();
};

void TestInstaller::testDocumentationAndAssetsPresent() {
    for (const QString& rel : {
             QStringLiteral("docs/INSTALLER_ARCHITECTURE.md"),
             QStringLiteral("docs/INSTALLER_SECURITY.md"),
             QStringLiteral("docs/ARCHITECTURE.md"),
             QStringLiteral("docs/SECURITY.md"),
             QStringLiteral("installer/README.md"),
             QStringLiteral("installer/ARCHITECTURE.md"),
             QStringLiteral("branding/icons/nova-logo.svg"),
         }) {
        QVERIFY2(QFile::exists(sourcePath(rel)), qPrintable(rel));
    }

    const QString archDoc = readTextFile(sourcePath(QStringLiteral("docs/INSTALLER_ARCHITECTURE.md")));
    QVERIFY(archDoc.contains(QStringLiteral("mermaid")));
    QVERIFY(archDoc.contains(QStringLiteral("anaconda-webui")));
    QVERIFY(archDoc.contains(QStringLiteral("@snapshots")));

    const QString secDoc = readTextFile(sourcePath(QStringLiteral("docs/INSTALLER_SECURITY.md")));
    QVERIFY(secDoc.contains(QStringLiteral("clearpart --all")));
    QVERIFY(secDoc.contains(QStringLiteral("LUKS2")));
}

void TestInstaller::testKickstartValidationAndSafetyRules() {
    const QString validator = sourcePath(QStringLiteral("installer/scripts/validate-kickstart.sh"));
    QVERIFY(QFileInfo(validator).isExecutable());

    // Run real pykickstart / ksvalidator on repository Kickstarts.
    QProcess proc;
    proc.setWorkingDirectory(sourcePath(QStringLiteral(".")));
    proc.start(validator);
    QVERIFY2(proc.waitForFinished(15000), "validate-kickstart.sh timed out");
    const QByteArray out = proc.readAllStandardOutput() + proc.readAllStandardError();
    QVERIFY2(proc.exitCode() == 0, out.constData());
    QVERIFY(out.contains("nova-live.ks"));
    QVERIFY(out.contains("nova-install.ks"));

    // Static double-check: no clearpart --all or hardcoded block device targets.
    const QRegularExpression forbiddenClearpart(QStringLiteral("^\\s*clearpart\\b.*--all\\b"),
                                               QRegularExpression::MultilineOption);
    const QRegularExpression forbiddenDisk(QStringLiteral("/dev/(sd[a-z]|nvme[0-9]+n[0-9]+|vd[a-z])"));
    for (const QString& ksRel : {QStringLiteral("installer/kickstart/nova-live.ks"),
                                 QStringLiteral("installer/kickstart/nova-install.ks")}) {
        const QString content = readTextFile(sourcePath(ksRel));
        QVERIFY2(!forbiddenClearpart.match(content).hasMatch(), qPrintable(ksRel));
        for (const QString& line : content.split('\n')) {
            if (line.trimmed().startsWith('#')) {
                continue;
            }
            QVERIFY2(!forbiddenDisk.match(line).hasMatch(), qPrintable(line));
        }
    }

    // Confirm invalid Kickstart syntax and unsafe clearpart --all are rejected.
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString badSyntaxKs = tempDir.filePath(QStringLiteral("bad-syntax.ks"));
    {
        QFile f(badSyntaxKs);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("lang en_US.UTF-8\ninvalid_nova_ks_directive --bogus\n");
    }
    QProcess badProc;
    badProc.start(validator, {badSyntaxKs});
    QVERIFY(badProc.waitForFinished(15000));
    QVERIFY(badProc.exitCode() != 0);

    const QString unsafeKs = tempDir.filePath(QStringLiteral("unsafe-wipe.ks"));
    {
        QFile f(unsafeKs);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("lang en_US.UTF-8\nclearpart --all --initlabel\n");
    }
    QProcess unsafeProc;
    unsafeProc.start(validator, {unsafeKs});
    QVERIFY(unsafeProc.waitForFinished(15000));
    QVERIFY(unsafeProc.exitCode() != 0);

    // Live Kickstart missing shutdown/reboot must fail (prevents Anaconda ProgressSpoke hang).
    const QString hangLiveKs = tempDir.filePath(QStringLiteral("bad-live-no-shutdown.ks"));
    {
        QFile f(hangLiveKs);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("lang en_US.UTF-8\n%packages\nkernel\ndracut-live\n%end\n");
    }
    QProcess hangProc;
    hangProc.start(validator, {hangLiveKs});
    QVERIFY(hangProc.waitForFinished(15000));
    QVERIFY(hangProc.exitCode() != 0);

    // Live Kickstart missing dracut-live must fail.
    const QString noDracutLiveKs = tempDir.filePath(QStringLiteral("bad-live-no-dracut.ks"));
    {
        QFile f(noDracutLiveKs);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("lang en_US.UTF-8\nshutdown\n%packages\nkernel\n%end\n");
    }
    QProcess noDracutProc;
    noDracutProc.start(validator, {noDracutLiveKs});
    QVERIFY(noDracutProc.waitForFinished(15000));
    QVERIFY(noDracutProc.exitCode() != 0);
}

void TestInstaller::testDependencyAuditHonesty() {
    const QString checker = sourcePath(QStringLiteral("installer/scripts/check-installer-dependencies.sh"));
    QVERIFY(QFileInfo(checker).isExecutable());

    QProcess proc;
    proc.start(checker, {QStringLiteral("--json")});
    QVERIFY(proc.waitForFinished(15000));
    QCOMPARE(proc.exitCode(), 0);

    const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
    QVERIFY(doc.isObject());
    const QJsonObject root = doc.object();
    QVERIFY(root.contains(QStringLiteral("validation")));
    QVERIFY(root.contains(QStringLiteral("installer_runtime")));
    QVERIFY(root.contains(QStringLiteral("iso_media_build")));
    QVERIFY(root.contains(QStringLiteral("storage_and_vm")));

    const bool isoReady = root.value(QStringLiteral("iso_media_build"))
                              .toObject()
                              .value(QStringLiteral("iso_build_ready"))
                              .toBool(false);

    // If ISO build tools (lorax/livemedia-creator/mock) are missing, --strict-iso MUST fail honestly.
    QProcess strictProc;
    strictProc.start(checker, {QStringLiteral("--strict-iso")});
    QVERIFY(strictProc.waitForFinished(15000));
    if (!isoReady) {
        QVERIFY(strictProc.exitCode() != 0);
    } else {
        QCOMPARE(strictProc.exitCode(), 0);
    }
}

void TestInstaller::testAnacondaConfigAndBranding() {
    const QSettings conf(sourcePath(QStringLiteral("installer/config/nova-installer.conf")),
                         QSettings::IniFormat);
    QCOMPARE(conf.value(QStringLiteral("Storage/default_scheme")).toString(), QStringLiteral("BTRFS"));
    QCOMPARE(conf.value(QStringLiteral("Storage/btrfs_compression")).toString(), QStringLiteral("zstd:1"));
    QCOMPARE(conf.value(QStringLiteral("Storage/luks_version")).toString(), QStringLiteral("luks2"));
    QCOMPARE(conf.value(QStringLiteral("Bootloader/efi_dir")).toString(), QStringLiteral("nova"));

    const QSettings prof(sourcePath(QStringLiteral("installer/profiles/nova-default.conf")),
                         QSettings::IniFormat);
    QCOMPARE(prof.value(QStringLiteral("Profile/profile_id")).toString(), QStringLiteral("nova"));
    QCOMPARE(prof.value(QStringLiteral("Profile/base_profile")).toString(), QStringLiteral("fedora"));
    QCOMPARE(prof.value(QStringLiteral("Profile Detection/os_id")).toString(), QStringLiteral("nova"));
    QCOMPARE(prof.value(QStringLiteral("User Interface/webui_web_engine")).toString(),
             QStringLiteral("nova-webui-opener"));

    const QString css = readTextFile(sourcePath(QStringLiteral("installer/branding/nova-branding.css")));
    QVERIFY(css.contains(QStringLiteral(".anaconda")));
    QVERIFY(css.contains(QStringLiteral(".pf-v6-theme-dark")));
    QVERIFY(css.contains(QStringLiteral("#badge")));
    QVERIFY(css.contains(QStringLiteral("#brand::before")));
}

void TestInstaller::testWebUiOpenerLoopbackBoundary() {
    const QString opener = sourcePath(QStringLiteral("installer/anaconda/nova-webui-opener"));
    QVERIFY(QFileInfo(opener).isExecutable());

    QProcess noArg;
    noArg.start(opener, {});
    QVERIFY(noArg.waitForFinished(5000));
    QCOMPARE(noArg.exitCode(), 2);

    QProcess remoteUrl;
    remoteUrl.start(opener, {QStringLiteral("https://evil.example.com/cockpit")});
    QVERIFY(remoteUrl.waitForFinished(5000));
    QCOMPARE(remoteUrl.exitCode(), 1);
    QVERIFY(remoteUrl.readAllStandardError().contains("non-loopback"));

    for (const QString& tricky : {QStringLiteral("http://localhost:9090@evil.example.com/"),
                                  QStringLiteral("http://127.0.0.1:9090.evil.example.com/")}) {
        QProcess trickyProc;
        trickyProc.start(opener, {tricky});
        QVERIFY(trickyProc.waitForFinished(5000));
        QCOMPARE(trickyProc.exitCode(), 1);
        QVERIFY(trickyProc.readAllStandardError().contains("non-loopback"));
    }
}

void TestInstaller::testInstallProfilesAndInvalidRejection() {
    const QJsonDocument doc = readJsonFile(sourcePath(QStringLiteral("installer/profiles/install-profiles.json")));
    QVERIFY(doc.isObject());
    const QJsonObject root = doc.object();

    const QJsonObject invariants = root.value(QStringLiteral("safety_invariants")).toObject();
    QVERIFY(invariants.value(QStringLiteral("forbid_clearpart_all")).toBool());
    QVERIFY(invariants.value(QStringLiteral("forbid_hardcoded_block_devices")).toBool());
    QVERIFY(invariants.value(QStringLiteral("require_explicit_confirmation")).toBool());

    const QJsonArray profiles = root.value(QStringLiteral("profiles")).toArray();
    QCOMPARE(profiles.size(), 5);
    for (const QString& requiredId : {QStringLiteral("standard"), QStringLiteral("encrypted"),
                                      QStringLiteral("manual"), QStringLiteral("vm-test"),
                                      QStringLiteral("recovery")}) {
        QJsonObject matched;
        QVERIFY2(isKnownProfile(profiles, requiredId, &matched), qPrintable(requiredId));
        const PlanValidationResult res = validateProfileObject(matched);
        QVERIFY2(res.valid, qPrintable(res.reason));
    }

    // Invalid profile checks
    const QJsonObject badWipeProfile{{QStringLiteral("id"), QStringLiteral("danger")},
                                     {QStringLiteral("allow_automatic_wipe"), true},
                                     {QStringLiteral("requires_explicit_confirmation"), true}};
    QVERIFY(!validateProfileObject(badWipeProfile).valid);

    const QJsonObject badConfirmProfile{{QStringLiteral("id"), QStringLiteral("silent")},
                                        {QStringLiteral("allow_automatic_wipe"), false},
                                        {QStringLiteral("requires_explicit_confirmation"), false}};
    QVERIFY(!validateProfileObject(badConfirmProfile).valid);
}

void TestInstaller::testSyntheticStorageFixtures() {
    const QJsonObject registry =
        readJsonFile(sourcePath(QStringLiteral("installer/profiles/install-profiles.json"))).object();
    QVERIFY(!registry.isEmpty());

    const QJsonObject cleanFixture =
        readJsonFile(sourcePath(QStringLiteral("installer/tests/fixture-uefi-clean.json"))).object();
    QVERIFY(cleanFixture.value(QStringLiteral("synthetic_only")).toBool());
    const PlanValidationResult cleanRes = validateSyntheticStorageCase(cleanFixture, registry);
    QVERIFY2(cleanRes.valid, qPrintable(cleanRes.reason));

    const QJsonObject dualFixture =
        readJsonFile(sourcePath(QStringLiteral("installer/tests/fixture-dualboot-efi.json"))).object();
    QVERIFY(dualFixture.value(QStringLiteral("synthetic_only")).toBool());
    const PlanValidationResult dualRes = validateSyntheticStorageCase(dualFixture, registry);
    QVERIFY2(dualRes.valid, qPrintable(dualRes.reason));

    const QJsonObject unsafeDoc =
        readJsonFile(sourcePath(QStringLiteral("installer/tests/fixture-unsafe-insufficient.json"))).object();
    QVERIFY(unsafeDoc.value(QStringLiteral("synthetic_only")).toBool());
    const QJsonArray cases = unsafeDoc.value(QStringLiteral("cases")).toArray();
    QCOMPARE(cases.size(), 4);

    for (const QJsonValue& val : cases) {
        const QJsonObject c = val.toObject();
        const PlanValidationResult res = validateSyntheticStorageCase(c, registry);
        QVERIFY2(!res.valid, qPrintable(c.value(QStringLiteral("case_id")).toString()));
        QCOMPARE(res.reason, c.value(QStringLiteral("expected_reason")).toString());
    }

    // Host device string guard test (synthetic only)
    QJsonObject hostPathCase = cleanFixture;
    QJsonObject disk = hostPathCase.value(QStringLiteral("target_disk")).toObject();
    disk.insert(QStringLiteral("synthetic_id"), QStringLiteral("/dev/nvme0n1"));
    hostPathCase.insert(QStringLiteral("target_disk"), disk);
    const PlanValidationResult hostRes = validateSyntheticStorageCase(hostPathCase, registry);
    QVERIFY(!hostRes.valid);
    QCOMPARE(hostRes.reason, QStringLiteral("host_block_device_forbidden"));
}

void TestInstaller::testLiveDracutConfigAndInitramfsVerifier() {
    const QString dracutConf = readTextFile(sourcePath(QStringLiteral("iso/dracut/90-nova-live.conf")));
    QVERIFY(dracutConf.contains(QStringLiteral("hostonly=\"no\"")));
    for (const QString& reqMod : {QStringLiteral("dmsquash-live"), QStringLiteral("livenet"),
                                  QStringLiteral("pollcdrom"), QStringLiteral("qemu"),
                                  QStringLiteral("qemu-net"), QStringLiteral("crypt"),
                                  QStringLiteral("btrfs"), QStringLiteral("systemd-initrd")}) {
        QVERIFY2(dracutConf.contains(reqMod), qPrintable(reqMod));
    }
    for (const QString& reqDrv : {QStringLiteral("squashfs"), QStringLiteral("isofs"),
                                  QStringLiteral("loop"), QStringLiteral("overlay")}) {
        QVERIFY2(dracutConf.contains(reqDrv), qPrintable(reqDrv));
    }

    const QString buildScript = readTextFile(sourcePath(QStringLiteral("iso/scripts/build-live-iso.sh")));
    for (const QString& line : buildScript.split('\n')) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1Char('#'))) {
            continue;
        }
        QVERIFY2(!trimmed.contains(QStringLiteral("--dracut-conf")),
                 "build-live-iso.sh must not pass --dracut-conf to livemedia-creator (replaces DRACUT_DEFAULT)");
        QVERIFY2(!trimmed.contains(QStringLiteral("--dracut-arg")),
                 "build-live-iso.sh must not override DRACUT_DEFAULT with --dracut-arg");
    }
    QVERIFY(buildScript.contains(QStringLiteral("verify-live-iso.sh")));

    const QString liveKs = readTextFile(sourcePath(QStringLiteral("installer/kickstart/nova-live.ks")));
    QVERIFY(liveKs.contains(QStringLiteral("/etc/dracut.conf.d/90-nova-live.conf")));
    QVERIFY(liveKs.contains(QStringLiteral("dmsquash-live")));

    const QString grubCfg = readTextFile(sourcePath(QStringLiteral("iso/grub/nova-grub.cfg")));
    QVERIFY(grubCfg.contains(QStringLiteral("root=live:CDLABEL=NOVAOS_LIVE")));
    QVERIFY(grubCfg.contains(QStringLiteral("rd.live.image")));

    const QString verifier = sourcePath(QStringLiteral("iso/scripts/verify-live-iso.sh"));
    QVERIFY(QFileInfo(verifier).isExecutable());

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    auto buildSyntheticInitramfs = [&](const QString& subDir, bool complete, const QString& outPath) {
        const QString root = tempDir.filePath(subDir);
        QVERIFY(QDir().mkpath(root + QStringLiteral("/usr/lib/dracut")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/var/lib/dracut/hooks/cmdline")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/usr/sbin")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/usr/lib/systemd/system-generators")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/usr/lib/modules/7.2.11-300.fc45.x86_64/kernel/fs/squashfs")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/usr/lib/modules/7.2.11-300.fc45.x86_64/kernel/fs/isofs")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/usr/lib/modules/7.2.11-300.fc45.x86_64/kernel/fs/overlayfs")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/usr/lib/modules/7.2.11-300.fc45.x86_64/kernel/drivers/block")));

        auto writeEmpty = [&](const QString& rel, const QByteArray& body = {}) {
            QFile f(root + QLatin1Char('/') + rel);
            QVERIFY(f.open(QIODevice::WriteOnly));
            if (!body.isEmpty()) {
                f.write(body);
            }
        };

        if (complete) {
            writeEmpty(QStringLiteral("usr/lib/dracut/modules.txt"),
                       "dmsquash-live\nlivenet\npollcdrom\nqemu\nqemu-net\ncrypt\nbtrfs\nsystemd-initrd\ndm\noverlayfs\n");
            writeEmpty(QStringLiteral("var/lib/dracut/hooks/cmdline/30-parse-dmsquash-live.sh"), "#!/bin/sh\n");
            writeEmpty(QStringLiteral("usr/sbin/dmsquash-live-root"), "#!/bin/sh\n");
            writeEmpty(QStringLiteral("usr/lib/systemd/system-generators/dracut-dmsquash-generator"), "#!/bin/sh\n");
            writeEmpty(QStringLiteral("usr/lib/modules/7.2.11-300.fc45.x86_64/kernel/fs/squashfs/squashfs.ko.xz"));
            writeEmpty(QStringLiteral("usr/lib/modules/7.2.11-300.fc45.x86_64/kernel/fs/isofs/isofs.ko.xz"));
            writeEmpty(QStringLiteral("usr/lib/modules/7.2.11-300.fc45.x86_64/kernel/fs/overlayfs/overlay.ko.xz"));
            writeEmpty(QStringLiteral("usr/lib/modules/7.2.11-300.fc45.x86_64/kernel/drivers/block/loop.ko.xz"));
            writeEmpty(QStringLiteral("usr/lib/modules/7.2.11-300.fc45.x86_64/modules.builtin"),
                       "kernel/drivers/block/virtio_blk.ko\nkernel/drivers/scsi/sr_mod.ko\nkernel/drivers/cdrom/cdrom.ko\nkernel/drivers/md/dm-snapshot.ko\n");
        } else {
            writeEmpty(QStringLiteral("usr/lib/dracut/modules.txt"), "crypt\nbtrfs\nsystemd-initrd\ndm\n");
            writeEmpty(QStringLiteral("var/lib/dracut/hooks/cmdline/00-parse-root.sh"), "#!/bin/sh\n");
        }

        QProcess pack;
        pack.setWorkingDirectory(root);
        pack.start(QStringLiteral("sh"),
                   {QStringLiteral("-c"),
                    QStringLiteral("find . | cpio -o -H newc --quiet > \"$1\""),
                    QStringLiteral("sh"),
                    outPath});
        QVERIFY2(pack.waitForFinished(15000), "cpio initramfs archive creation timed out");
        const QByteArray packErr = pack.readAllStandardError();
        QVERIFY2(pack.exitCode() == 0,
                 qPrintable(QStringLiteral("cpio initramfs archive creation failed (exit %1): %2")
                                .arg(pack.exitCode())
                                .arg(QString::fromUtf8(packErr))));
    };

    const QString badInitrd = tempDir.filePath(QStringLiteral("bad-initrd.img"));
    const QString goodInitrd = tempDir.filePath(QStringLiteral("good-initrd.img"));
    buildSyntheticInitramfs(QStringLiteral("bad_tree"), false, badInitrd);
    if (QTest::currentTestFailed()) {
        return;
    }
    buildSyntheticInitramfs(QStringLiteral("good_tree"), true, goodInitrd);
    if (QTest::currentTestFailed()) {
        return;
    }

    QProcess failProc;
    failProc.start(verifier, {QStringLiteral("--initramfs"), badInitrd});
    QVERIFY(failProc.waitForFinished(15000));
    QVERIFY(failProc.exitCode() != 0);
    const QByteArray failErr = failProc.readAllStandardError();
    QVERIFY(failErr.contains("dmsquash-live"));
    QVERIFY(failErr.contains("squashfs"));

    QProcess passProc;
    passProc.start(verifier, {QStringLiteral("--initramfs"), goodInitrd});
    QVERIFY(passProc.waitForFinished(15000));
    const QByteArray passOut = passProc.readAllStandardOutput() + passProc.readAllStandardError();
    QVERIFY2(passProc.exitCode() == 0, passOut.constData());
    QVERIFY(passOut.contains("PASS:"));
}

void TestInstaller::testLiveUserSddmAndSessionIntegration() {
    // 1. Installed-system SDDM config MUST NOT enable automatic login.
    const QString sddmConf = readTextFile(sourcePath(QStringLiteral("integration/sddm/90-nova-wayland.conf")));
    QVERIFY(sddmConf.contains(QStringLiteral("DisplayServer=wayland")));
    QVERIFY(sddmConf.contains(QStringLiteral("SessionDir=/usr/share/wayland-sessions")));
    QVERIFY(!sddmConf.contains(QStringLiteral("[Autologin]")));
    QVERIFY(!sddmConf.contains(QRegularExpression(QStringLiteral("^\\s*User\\s*="),
                                                 QRegularExpression::MultilineOption)));

    // 2. Installed-system Kickstarts must not configure liveuser or SDDM autologin.
    for (const QString& installKsRel : {QStringLiteral("installer/kickstart/nova-install.ks"),
                                        QStringLiteral("installer/kickstart/nova-install-luks2.ks")}) {
        const QString ks = readTextFile(sourcePath(installKsRel));
        QVERIFY2(!ks.contains(QStringLiteral("liveuser")), qPrintable(installKsRel));
        QVERIFY2(!ks.contains(QStringLiteral("livesys-session-extra")), qPrintable(installKsRel));
        QVERIFY2(!ks.contains(QStringLiteral("99-nova-live-autologin.conf")), qPrintable(installKsRel));
    }

    // 3. Live Kickstart must configure Live-only autologin dynamically via livesys-session-extra
    // (executed by livesys.service strictly Before=display-manager.service on rd.live.image boots).
    const QString liveKs = readTextFile(sourcePath(QStringLiteral("installer/kickstart/nova-live.ks")));
    QVERIFY(liveKs.contains(QStringLiteral("livesys,livesys-late")));
    QVERIFY(liveKs.contains(QStringLiteral("livesys-scripts")));
    QVERIFY(liveKs.contains(QStringLiteral("sddm-wayland-generic")));
    QVERIFY(liveKs.contains(QStringLiteral("kwin-wayland")));
    QVERIFY(liveKs.contains(QStringLiteral("nova-shell")));
    QVERIFY(liveKs.contains(QStringLiteral("/var/lib/livesys/livesys-session-extra")));
    QVERIFY(liveKs.contains(QStringLiteral("rd\\.live\\.image")));
    QVERIFY(liveKs.contains(QStringLiteral("id liveuser")));
    QVERIFY(liveKs.contains(QStringLiteral("99-nova-live-autologin.conf")));
    QVERIFY(liveKs.contains(QStringLiteral("User=liveuser")));
    QVERIFY(liveKs.contains(QStringLiteral("Session=nova-wayland.desktop")));
    QVERIFY(liveKs.contains(QStringLiteral("Relogin=false")));
    QVERIFY(!liveKs.contains(QStringLiteral("NOPASSWD")));

    // Static double-check: 99-nova-live-autologin.conf is written inside the livesys-session-extra heredoc,
    // not executed unconditionally in %post.
    const int extraMarker = liveKs.indexOf(QStringLiteral("/var/lib/livesys/livesys-session-extra"));
    const int autologinDropin = liveKs.indexOf(QStringLiteral("99-nova-live-autologin.conf"));
    QVERIFY(extraMarker > 0 && autologinDropin > extraMarker);

    // 4. Wayland session desktop & wrapper wiring + execution against controlled binaries.
    const QString desktop = readTextFile(sourcePath(QStringLiteral("integration/session/nova-wayland.desktop")));
    QVERIFY(desktop.contains(QStringLiteral("Exec=/usr/bin/nova-wayland-session")));
    QVERIFY(desktop.contains(QStringLiteral("TryExec=/usr/bin/nova-shell")));

    const QString launcher = sourcePath(QStringLiteral("integration/session/nova-wayland-session"));
    QVERIFY(QFileInfo(launcher).isExecutable());

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString binDir = tempDir.filePath(QStringLiteral("bin"));
    QVERIFY(QDir().mkpath(binDir));

    const QString fakeShell = binDir + QStringLiteral("/nova-shell");
    {
        QFile f(fakeShell);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("#!/bin/sh\nexit 0\n");
        QVERIFY(f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                 QFileDevice::ReadGroup | QFileDevice::ExeGroup));
    }
    const QString fakeKwin = binDir + QStringLiteral("/kwin_wayland");
    {
        QFile f(fakeKwin);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("#!/bin/sh\nprintf 'KWIN:%s:%s:%s\\n' \"$1\" \"$XDG_SESSION_TYPE\" \"$XDG_CURRENT_DESKTOP\"\n");
        QVERIFY(f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                 QFileDevice::ReadGroup | QFileDevice::ExeGroup));
    }

    QProcess sessProc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("XDG_CURRENT_DESKTOP"));
    env.insert(QStringLiteral("PATH"), binDir + QStringLiteral(":/usr/bin:/bin"));
    env.insert(QStringLiteral("NOVA_SHELL_BIN"), fakeShell);
    env.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), QStringLiteral("unix:path=/tmp/nova-test-dbus"));
    sessProc.setProcessEnvironment(env);
    sessProc.start(launcher);
    QVERIFY2(sessProc.waitForFinished(5000), "nova-wayland-session timed out");
    const QByteArray sessOut = sessProc.readAllStandardOutput() + sessProc.readAllStandardError();
    QVERIFY2(sessProc.exitCode() == 0, sessOut.constData());
    QCOMPARE(QString::fromUtf8(sessOut).trimmed(),
             QStringLiteral("KWIN:--exit-with-session=%1:wayland:Nova").arg(fakeShell));

    // 5. build-live-iso.sh preserves GRUB media-check while setting Start entry default=0.
    const QString buildScript = readTextFile(sourcePath(QStringLiteral("iso/scripts/build-live-iso.sh")));
    QVERIFY(buildScript.contains(QStringLiteral("--lorax-templates")));
    QVERIFY(buildScript.contains(QStringLiteral("set default=\"0\"")));
    QVERIFY(buildScript.contains(QStringLiteral("--expect-default-entry 0")));
}

void TestInstaller::testSpiceClipboardAndQemuIntegration() {
    // 1. Live Kickstart must include spice-vdagent and Xwayland for SPICE/X11/Wayland clipboard sync.
    const QString liveKs = readTextFile(sourcePath(QStringLiteral("installer/kickstart/nova-live.ks")));
    QVERIFY(liveKs.contains(QRegularExpression(QStringLiteral("^\\s*spice-vdagent\\b"),
                                             QRegularExpression::MultilineOption)));
    QVERIFY(liveKs.contains(QRegularExpression(QStringLiteral("^\\s*xorg-x11-server-Xwayland\\b"),
                                             QRegularExpression::MultilineOption)));

    // 2. Wayland session wrapper must enable KWin --xwayland support and compositor retained selection.
    const QString sessionLauncher = readTextFile(sourcePath(QStringLiteral("integration/session/nova-wayland-session")));
    QVERIFY(sessionLauncher.contains(QStringLiteral("--xwayland")));

    const QString waylandServer = readTextFile(sourcePath(QStringLiteral("desktop/nova-kwin-bridge/src/NovaWaylandServer.cpp")));
    QVERIFY(waylandServer.contains(QStringLiteral("setRetainedSelectionEnabled(true)")));

    // 3. QEMU test runner configures virtio-serial com.redhat.spice.0 + vdagent in gtk and spice modes.
    const QString qemuRunner = sourcePath(QStringLiteral("iso/scripts/test-iso-qemu.sh"));
    QVERIFY(QFileInfo(qemuRunner).isExecutable());

    QProcess gtkProc;
    gtkProc.start(qemuRunner, {QStringLiteral("--dry-run"), QStringLiteral("--print-cmd"),
                               QStringLiteral("--display"), QStringLiteral("gtk")});
    QVERIFY(gtkProc.waitForFinished(10000));
    QVERIFY2(gtkProc.exitCode() == 0, gtkProc.readAllStandardError().constData());
    const QByteArray gtkOut = gtkProc.readAllStandardOutput();
    QVERIFY(gtkOut.contains("qemu-vdagent"));
    QVERIFY(gtkOut.contains("clipboard=on"));
    QVERIFY(gtkOut.contains("virtio-serial-pci"));
    QVERIFY(gtkOut.contains("com.redhat.spice.0"));

    QProcess spiceProc;
    spiceProc.start(qemuRunner, {QStringLiteral("--dry-run"), QStringLiteral("--print-cmd"),
                                 QStringLiteral("--display"), QStringLiteral("spice"),
                                 QStringLiteral("--spice-port"), QStringLiteral("5900")});
    QVERIFY(spiceProc.waitForFinished(10000));
    QVERIFY2(spiceProc.exitCode() == 0, spiceProc.readAllStandardError().constData());
    const QByteArray spiceOut = spiceProc.readAllStandardOutput();
    QVERIFY(spiceOut.contains("spicevmc"));
    QVERIFY(spiceOut.contains("port=5900"));
    QVERIFY(spiceOut.contains("com.redhat.spice.0"));
    QVERIFY(spiceOut.contains("remote-viewer spice://127.0.0.1:5900"));

    QProcess noneProc;
    noneProc.start(qemuRunner, {QStringLiteral("--dry-run"), QStringLiteral("--print-cmd"),
                                QStringLiteral("--display"), QStringLiteral("none")});
    QVERIFY(noneProc.waitForFinished(10000));
    QVERIFY2(noneProc.exitCode() == 0, noneProc.readAllStandardError().constData());
    const QByteArray noneOut = noneProc.readAllStandardOutput();
    QVERIFY(noneOut.contains("Clipboard   : disabled"));

    // 4. Verify composed ISO v2 contents and initramfs if present on disk.
    const QString isoV2 = sourcePath(QStringLiteral("build/iso-v2/NovaOS-Live-x86_64.iso"));
    if (QFileInfo::exists(isoV2)) {
        const QString verifier = sourcePath(QStringLiteral("iso/scripts/verify-live-iso.sh"));
        QProcess isoProc;
        isoProc.start(verifier, {QStringLiteral("--iso"), isoV2,
                                 QStringLiteral("--expect-default-entry"), QStringLiteral("0")});
        QVERIFY2(isoProc.waitForFinished(30000), "verify-live-iso.sh timed out on iso-v2");
        const QByteArray isoOut = isoProc.readAllStandardOutput() + isoProc.readAllStandardError();
        QVERIFY2(isoProc.exitCode() == 0, isoOut.constData());
        QVERIFY(isoOut.contains("PASS:"));
    }
}

QTEST_MAIN(TestInstaller)
#include "tst_installer.moc"
