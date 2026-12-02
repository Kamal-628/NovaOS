#include <QtTest/QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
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

QTEST_MAIN(TestInstaller)
#include "tst_installer.moc"
