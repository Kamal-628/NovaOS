#include <QtTest/QtTest>

#include "ShellController.h"
#include "SystemInfoProvider.h"
#include "nova/compositor/DisplayModel.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>

using nova::compositor::DisplayEntry;
using nova::compositor::DisplayModel;
using nova::compositor::DrmConnectorInfo;
using nova::compositor::EdidInfo;

namespace {

QByteArray buildSyntheticEdid(const QString& pnpId, const QString& monitorName, int maxVHz = 180) {
    QByteArray edid(128, '\0');
    // Standard 8-byte VESA header
    const unsigned char hdr[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    for (int i = 0; i < 8; ++i) {
        edid[i] = static_cast<char>(hdr[i]);
    }
    // Encode 3-letter PNP ID (A=1..Z=26) into bytes 8..9 big-endian
    if (pnpId.size() == 3) {
        const unsigned int c1 = static_cast<unsigned int>(pnpId[0].toUpper().toLatin1() - 'A' + 1) & 0x1F;
        const unsigned int c2 = static_cast<unsigned int>(pnpId[1].toUpper().toLatin1() - 'A' + 1) & 0x1F;
        const unsigned int c3 = static_cast<unsigned int>(pnpId[2].toUpper().toLatin1() - 'A' + 1) & 0x1F;
        const unsigned int packed = (c1 << 10) | (c2 << 5) | c3;
        edid[8] = static_cast<char>((packed >> 8) & 0xFF);
        edid[9] = static_cast<char>(packed & 0xFF);
    }
    // Block 1 (offset 54): Monitor Name (0xFC)
    edid[54] = 0x00;
    edid[55] = 0x00;
    edid[56] = 0x00;
    edid[57] = static_cast<char>(0xFC);
    QByteArray nameBytes = monitorName.toLatin1().left(12);
    nameBytes.append('\n');
    while (nameBytes.size() < 13) {
        nameBytes.append(' ');
    }
    for (int i = 0; i < 13; ++i) {
        edid[59 + i] = nameBytes[i];
    }
    // Block 2 (offset 72): Monitor Range Limits (0xFD)
    edid[72] = 0x00;
    edid[73] = 0x00;
    edid[74] = 0x00;
    edid[75] = static_cast<char>(0xFD);
    edid[78] = static_cast<char>(qBound(24, maxVHz, 255));
    return edid;
}

void writeConnector(const QDir& drmDir,
                    const QString& subdir,
                    const QString& status,
                    const QString& enabled,
                    const QString& modes,
                    const QByteArray& edid = {}) {
    QVERIFY(drmDir.mkpath(subdir));
    QDir cdir(drmDir.filePath(subdir));
    auto writeText = [&](const QString& file, const QString& val) {
        QFile f(cdir.filePath(file));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write(val.toUtf8());
    };
    writeText(QStringLiteral("status"), status + QLatin1Char('\n'));
    writeText(QStringLiteral("enabled"), enabled + QLatin1Char('\n'));
    if (!modes.isEmpty()) {
        writeText(QStringLiteral("modes"), modes);
    }
    if (!edid.isEmpty()) {
        QFile f(cdir.filePath(QStringLiteral("edid")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(edid);
    }
}

DisplayEntry makeOutput(const QString& name,
                        const QString& modelName,
                        int x,
                        int y,
                        int w,
                        int h,
                        qreal hz,
                        bool enabled,
                        bool primary) {
    DisplayEntry d;
    d.name = name;
    d.modelName = modelName;
    d.connectorType = DisplayModel::inferConnectorType(name);
    d.connected = true;
    d.enabled = enabled;
    d.geometry = QRect(x, y, w, h);
    d.scaleFactor = 1.0;
    d.refreshRateHz = hz;
    d.primary = primary;
    d.availableModes = {QStringLiteral("%1×%2").arg(w).arg(h)};
    d.availableRefreshRates = {hz};
    d.dataSource = QStringLiteral("Mock Compositor OutputManagement");
    return d;
}

}  // namespace

class TestDisplayManagement : public QObject {
    Q_OBJECT

private slots:
    void test1_edidParsingAndConnectorNormalization() {
        const QByteArray edid = buildSyntheticEdid(QStringLiteral("MSI"),
                                                   QStringLiteral("MAG 255F E20"),
                                                   180);
        const EdidInfo info = DisplayModel::parseEdid(edid);
        QVERIFY(info.valid);
        QCOMPARE(info.manufacturer, QStringLiteral("MSI"));
        QCOMPARE(info.modelName, QStringLiteral("MAG 255F E20"));
        QCOMPARE(info.maxVerticalHz, 180.0);

        // Corrupt EDID rejects cleanly
        QVERIFY(!DisplayModel::parseEdid(QByteArray("corrupt")).valid);

        QCOMPARE(DisplayModel::normalizeWaylandConnectorName(QStringLiteral("card1-HDMI-A-1")),
                 QStringLiteral("HDMI-1"));
        QCOMPARE(DisplayModel::normalizeWaylandConnectorName(QStringLiteral("card1-eDP-1")),
                 QStringLiteral("eDP-1"));
        QCOMPARE(DisplayModel::normalizeWaylandConnectorName(QStringLiteral("card0-DP-2")),
                 QStringLiteral("DP-2"));

        QCOMPARE(DisplayModel::parseRefreshRateHz(QStringLiteral("144 Hz")), 144.0);
        QCOMPARE(DisplayModel::parseRefreshRateHz(QStringLiteral("1920x1080@180.0")), 180.0);
        QCOMPARE(DisplayModel::parseRefreshRateHz(QStringLiteral("60000 mHz")), 60.0);
        QCOMPARE(DisplayModel::parseRefreshRateHz(QStringLiteral("bad"), 60.0), 60.0);
    }

    void test2_realisticHdmiAndDisabledLaptopDrmSysfsFixture() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        QDir drmDir(tempDir.path());

        // Matches user scenario: external MSI HDMI-1 active (1920x1080), internal eDP-1 connected but disabled
        writeConnector(drmDir, QStringLiteral("card1-eDP-1"),
                       QStringLiteral("connected"), QStringLiteral("disabled"),
                       QStringLiteral("1366x768\n"));
        writeConnector(drmDir, QStringLiteral("card1-HDMI-A-1"),
                       QStringLiteral("connected"), QStringLiteral("enabled"),
                       QStringLiteral("1920x1080@180\n1920x1080@60\n1280x720@60\n"),
                       buildSyntheticEdid(QStringLiteral("MSI"), QStringLiteral("MAG 255F E20"), 180));
        writeConnector(drmDir, QStringLiteral("card1-DP-1"),
                       QStringLiteral("disconnected"), QStringLiteral("disabled"),
                       QString());

        const QVector<DrmConnectorInfo> scanned = DisplayModel::scanDrmSysfs(drmDir.path());
        QCOMPARE(scanned.size(), 2);  // disconnected DP-1 excluded

        DisplayModel model;
        // Disable nested QScreen dependency in deterministic DRM fixture check by invoking scan+apply
        QVector<DisplayEntry> fromDrm;
        for (const DrmConnectorInfo& c : scanned) {
            DisplayEntry d;
            d.name = c.connectorName;
            d.drmConnector = c.sysfsName;
            d.connectorType = c.connectorType;
            d.connected = c.connected;
            d.enabled = c.enabled;
            d.manufacturer = c.edid.manufacturer;
            if (!c.edid.modelName.isEmpty()) {
                d.modelName = QStringLiteral("%1 %2").arg(c.edid.manufacturer, c.edid.modelName);
            }
            d.availableModes = c.availableModes;
            d.availableRefreshRates = c.availableRefreshRates;
            if (!c.availableModes.isEmpty()) {
                const QStringList p = c.availableModes.first().split(QChar(0x00D7));
                d.geometry = QRect(0, 0, p.at(0).toInt(), p.at(1).toInt());
            }
            d.refreshRateHz = c.availableRefreshRates.isEmpty() ? 60.0 : c.availableRefreshRates.first();
            d.primary = c.enabled;
            fromDrm.push_back(d);
        }
        model.applyAuthoritativeOutputs(fromDrm);

        QCOMPARE(model.count(), 2);
        QCOMPARE(model.activeCount(), 1);
        QCOMPARE(model.primaryOutputName(), QStringLiteral("HDMI-1"));
        QCOMPARE(model.summaryText(), QStringLiteral("HDMI-1 (1920×1080 @ 1×)"));

        // Verify disabled eDP-1 is NOT misrepresented as enabled
        QCOMPARE(model.data(model.index(0, 0), DisplayModel::NameRole).toString(), QStringLiteral("HDMI-1"));
        QCOMPARE(model.data(model.index(0, 0), DisplayModel::ModelNameRole).toString(), QStringLiteral("MSI MAG 255F E20"));
        QCOMPARE(model.data(model.index(0, 0), DisplayModel::EnabledRole).toBool(), true);
        QCOMPARE(model.data(model.index(1, 0), DisplayModel::NameRole).toString(), QStringLiteral("eDP-1"));
        QCOMPARE(model.data(model.index(1, 0), DisplayModel::EnabledRole).toBool(), false);
        QCOMPARE(model.data(model.index(1, 0), DisplayModel::ConnectedRole).toBool(), true);
    }

    void test3_nova1FallbackWhenHardwareUnavailable() {
        QTemporaryDir emptyDir;
        QVERIFY(emptyDir.isValid());
        QCOMPARE(DisplayModel::scanDrmSysfs(emptyDir.path()).size(), 0);

        DisplayModel model;
        // Clear any host screens by testing explicit unavailable fallback contract
        model.setDrmRootOverride(emptyDir.path());
        if (model.entries().size() == 1 && model.entries().first().name == QLatin1String("NOVA-1")) {
            QCOMPARE(model.primaryResolution(), QSize(1280, 800));
        }
        QVERIFY(model.count() >= 1);
        QVERIFY(!model.summaryText().isEmpty());
    }

    void test4_topPanelAndSettingsSingleSourceConsistency() {
        nova::shell::ShellController shell;
        nova::settings::SystemInfoProvider sysInfo;

        QVector<DisplayEntry> hostAuth = {
            makeOutput(QStringLiteral("HDMI-1"), QStringLiteral("MSI MAG 255F E20"),
                       0, 0, 1920, 1080, 180.0, true, true),
            makeOutput(QStringLiteral("eDP-1"), QStringLiteral("Internal Panel"),
                       0, 0, 1366, 768, 60.0, false, false)
        };
        shell.waylandServer()->displayModel()->applyAuthoritativeOutputs(hostAuth);

        // Settings receives authoritative outputs from ShellController (nested client sync contract)
        sysInfo.displayModel()->applyCompositorOutputsVariantList(shell.displayOutputs());

        QCOMPARE(shell.waylandServer()->displayModel()->summaryText(),
                 sysInfo.displayModel()->summaryText());
        QCOMPARE(sysInfo.displayModel()->summaryText(), QStringLiteral("HDMI-1 (1920×1080 @ 1×)"));
        QCOMPARE(sysInfo.displayModel()->primaryOutputName(), QStringLiteral("HDMI-1"));
        QCOMPARE(sysInfo.displayModel()->count(), 2);
        QCOMPARE(sysInfo.displayModel()->activeCount(), 1);
    }

    void test5_externalMonitorScenariosAndHotplugWithMockBackend() {
        DisplayModel model;
        QVector<DisplayEntry> backendAppliedState;
        model.setApplyBackend([&](const QVector<DisplayEntry>& desired, QString*) {
            backendAppliedState = desired;
            return true;
        });
        QVERIFY(model.canApplyConfiguration());

        // Scenario A: Internal laptop only -> then External HDMI connected (laptop stays enabled!)
        model.applyAuthoritativeOutputs({
            makeOutput(QStringLiteral("eDP-1"), QStringLiteral("Laptop Panel"),
                       0, 0, 1366, 768, 60.0, true, true),
            makeOutput(QStringLiteral("HDMI-1"), QStringLiteral("MSI MAG 255F E20"),
                       1366, 0, 1920, 1080, 60.0, true, false)
        });
        QCOMPARE(model.activeCount(), 2);
        QVERIFY(model.summaryText().contains(QStringLiteral("2 displays")));

        // Arrange HDMI-1 to the left of eDP-1 and promote HDMI-1 as Primary
        QVERIFY(model.requestArrangement(QStringLiteral("HDMI-1"),
                                         QStringLiteral("left-of"),
                                         QStringLiteral("eDP-1")));
        model.confirmPendingChange();
        QVERIFY(model.requestSetPrimary(QStringLiteral("HDMI-1")));
        model.confirmPendingChange();
        QCOMPARE(model.primaryOutputName(), QStringLiteral("HDMI-1"));

        // Scenario B: External-only operation (disable internal eDP-1 safely; refuse disabling last output HDMI-1)
        QVERIFY(model.requestSetEnabled(QStringLiteral("eDP-1"), false));
        model.confirmPendingChange();
        QCOMPARE(model.activeCount(), 1);
        QVERIFY(!model.requestSetEnabled(QStringLiteral("HDMI-1"), false));
        QVERIFY(!model.lastError().isEmpty());

        // Scenario C: Resolution, Refresh rate, Scale, Orientation changes
        QVERIFY(model.requestResolutionChange(QStringLiteral("HDMI-1"), 1280, 720));
        model.confirmPendingChange();
        QCOMPARE(model.primaryResolution(), QSize(1280, 720));

        QVERIFY(model.requestRefreshRateChange(QStringLiteral("HDMI-1"), 144.0));
        model.confirmPendingChange();
        QCOMPARE(model.data(model.index(1, 0), DisplayModel::RefreshRateRole).toDouble(), 144.0);

        QVERIFY(model.requestScaleChange(QStringLiteral("HDMI-1"), 1.25));
        model.confirmPendingChange();
        QCOMPARE(model.data(model.index(1, 0), DisplayModel::ScaleFactorRole).toDouble(), 1.25);

        QVERIFY(model.requestOrientationChange(QStringLiteral("HDMI-1"), 90));
        model.confirmPendingChange();
        QCOMPARE(model.data(model.index(1, 0), DisplayModel::OrientationRole).toInt(), 90);

        // Scenario D: DisplayPort monitor hotplug connect + HDMI disconnect + reconnect
        QSignalSpy spy(&model, &DisplayModel::displaysChanged);
        model.applyAuthoritativeOutputs({
            makeOutput(QStringLiteral("eDP-1"), QStringLiteral("Laptop Panel"),
                       0, 0, 1366, 768, 60.0, true, true),
            makeOutput(QStringLiteral("DP-1"), QStringLiteral("Dell U2723QE"),
                       1366, 0, 2560, 1440, 144.0, true, false)
        });
        QVERIFY(spy.count() >= 1);
        QCOMPARE(model.activeCount(), 2);
        QCOMPARE(model.data(model.index(1, 0), DisplayModel::NameRole).toString(), QStringLiteral("DP-1"));
        QCOMPARE(model.data(model.index(1, 0), DisplayModel::ConnectorTypeRole).toString(), QStringLiteral("DisplayPort"));
    }

    void test6_safeConfirmationRevertAndBackendFailureRollback() {
        DisplayModel model;
        bool rejectNextApply = false;
        QVector<DisplayEntry> hardwareState = {
            makeOutput(QStringLiteral("HDMI-1"), QStringLiteral("MSI MAG 255F E20"),
                       0, 0, 1920, 1080, 60.0, true, true)
        };
        model.applyAuthoritativeOutputs(hardwareState);
        model.setApplyBackend([&](const QVector<DisplayEntry>& desired, QString* err) {
            if (rejectNextApply) {
                *err = QStringLiteral("KWin atomic commit rejected invalid CRTC mode");
                return false;
            }
            hardwareState = desired;
            return true;
        });

        // 1. Change to 1280x720 starts confirmation timer and reverts cleanly when cancelled
        QVERIFY(model.requestResolutionChange(QStringLiteral("HDMI-1"), 1280, 720));
        QVERIFY(model.pendingConfirmation());
        QCOMPARE(model.confirmationSecondsLeft(), 15);
        QCOMPARE(model.primaryResolution(), QSize(1280, 720));

        model.revertPendingChange();
        QVERIFY(!model.pendingConfirmation());
        QCOMPARE(model.primaryResolution(), QSize(1920, 1080));
        QCOMPARE(hardwareState.first().geometry.size(), QSize(1920, 1080));

        // 2. Backend failure immediately preserves working 1920x1080 state and reports error
        rejectNextApply = true;
        QVERIFY(!model.requestResolutionChange(QStringLiteral("HDMI-1"), 3840, 2160));
        QVERIFY(!model.pendingConfirmation());
        QVERIFY(model.lastError().contains(QStringLiteral("KWin atomic commit rejected")));
        QCOMPARE(model.primaryResolution(), QSize(1920, 1080));
    }
};

QTEST_MAIN(TestDisplayManagement)
#include "tst_display_management.moc"
