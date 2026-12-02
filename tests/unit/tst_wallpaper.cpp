#include <QtTest/QtTest>

#include "ShellController.h"
#include "nova/appkit/NovaWallpaperController.h"
#include "nova/designsystem/NovaTheme.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QTemporaryDir>
#include <QVariantList>
#include <QVariantMap>

using nova::appkit::NovaWallpaperController;
using nova::appkit::WallpaperGalleryModel;

namespace {

QString createTestImage(const QDir& dir, const QString& filename, const char* fmt, const QColor& fill) {
    QImage img(64, 48, QImage::Format_RGBA8888);
    img.fill(fill);
    const QString path = dir.filePath(filename);
    const bool ok = img.save(path, fmt);
    return ok ? path : QString();
}

QVariantMap makeDisplayVariant(const QString& name,
                               const QString& manufacturer,
                               const QString& model,
                               const QString& connectorType,
                               bool primary) {
    QVariantMap m;
    m.insert(QStringLiteral("name"), name);
    m.insert(QStringLiteral("manufacturer"), manufacturer);
    m.insert(QStringLiteral("modelName"), model);
    m.insert(QStringLiteral("connectorType"), connectorType);
    m.insert(QStringLiteral("connected"), true);
    m.insert(QStringLiteral("enabled"), true);
    m.insert(QStringLiteral("width"), 1920);
    m.insert(QStringLiteral("height"), 1080);
    m.insert(QStringLiteral("primary"), primary);
    return m;
}

}  // namespace

class TestWallpaper : public QObject {
    Q_OBJECT

private:
    QTemporaryDir m_xdgDir;

    void resetXdgDir() {
        QVERIFY(m_xdgDir.isValid());
        QDir dir(m_xdgDir.path());
        const QStringList entries = dir.entryList(QDir::NoDotAndDotDot | QDir::AllEntries);
        for (const QString& e : entries) {
            QDir(dir.filePath(e)).removeRecursively();
        }
        const QString cfg = m_xdgDir.filePath(QStringLiteral("config"));
        const QString data = m_xdgDir.filePath(QStringLiteral("data"));
        QVERIFY(QDir().mkpath(cfg));
        QVERIFY(QDir().mkpath(data));
        qputenv("XDG_CONFIG_HOME", cfg.toUtf8());
        qputenv("XDG_DATA_HOME", data.toUtf8());
    }

private slots:
    void init() {
        resetXdgDir();
    }

    void test1_wallpaperDiscoveryAndEmptyState() {
        NovaWallpaperController ctrl(false);
        // Should discover built-in branding wallpapers + Dynamic Aurora
        QVERIFY(ctrl.galleryModel()->count() >= 3);

        QStringList titles;
        for (int i = 0; i < ctrl.galleryModel()->count(); ++i) {
            titles << ctrl.galleryModel()
                          ->data(ctrl.galleryModel()->index(i, 0), WallpaperGalleryModel::TitleRole)
                          .toString();
        }
        QVERIFY(titles.contains(QStringLiteral("Nova Aurora (Dynamic Day/Night)")));

        // Empty directories without QRC fallback produce clean empty gallery
        QTemporaryDir emptyDir;
        QVERIFY(emptyDir.isValid());
        ctrl.setBuiltInDirectoriesOverride({emptyDir.path()}, false);
        QCOMPARE(ctrl.galleryModel()->count(), 0);
    }

    void test2_thumbnailLoadingAndFormats() {
        QTemporaryDir imgDir;
        QVERIFY(imgDir.isValid());
        QDir d(imgDir.path());

        const QString pngPath = createTestImage(d, QStringLiteral("sample.png"), "PNG", QColor("#0EA5E9"));
        const QString jpgPath = createTestImage(d, QStringLiteral("sample.jpg"), "JPG", QColor("#A855F7"));
        QVERIFY(!pngPath.isEmpty());
        QVERIFY(!jpgPath.isEmpty());

        QString webpPath;
        if (QImageReader::supportedImageFormats().contains("webp")) {
            webpPath = createTestImage(d, QStringLiteral("sample.webp"), "WEBP", QColor("#10B981"));
            QVERIFY(!webpPath.isEmpty());
        }

        NovaWallpaperController ctrl(false);
        ctrl.setBuiltInDirectoriesOverride({imgDir.path()}, false);
        const int expected = webpPath.isEmpty() ? 3 : 4;  // Dynamic + discovered valid images
        QCOMPARE(ctrl.galleryModel()->count(), expected);

        for (int i = 0; i < ctrl.galleryModel()->count(); ++i) {
            const QString src = ctrl.galleryModel()
                                    ->data(ctrl.galleryModel()->index(i, 0), WallpaperGalleryModel::SourceRole)
                                    .toString();
            const QString kind = ctrl.galleryModel()
                                     ->data(ctrl.galleryModel()->index(i, 0), WallpaperGalleryModel::KindRole)
                                     .toString();
            if (kind == QLatin1String("image")) {
                QImage img(src);
                QVERIFY(!img.isNull());
                QCOMPARE(img.size(), QSize(64, 48));
            }
        }
    }

    void test3_customImageSelectionPreservesOriginalAndRejectsInvalid() {
        QTemporaryDir userDir;
        QVERIFY(userDir.isValid());
        QDir d(userDir.path());

        const QString customPng = createTestImage(d, QStringLiteral("user-sunset.png"), "PNG", QColor("#F59E0B"));
        QVERIFY(!customPng.isEmpty());
        QFile origFile(customPng);
        QVERIFY(origFile.open(QIODevice::ReadOnly));
        const QByteArray origBytes = origFile.readAll();
        origFile.close();

        NovaWallpaperController ctrl(false);
        QVERIFY(ctrl.addCustomWallpaper(customPng));
        QCOMPARE(ctrl.activeKind(), QStringLiteral("image"));
        QCOMPARE(ctrl.activeSource(), QFileInfo(customPng).absoluteFilePath());
        QVERIFY(ctrl.errorMessage().isEmpty());

        // Original user file must remain completely untouched
        QFile verifyFile(customPng);
        QVERIFY(verifyFile.open(QIODevice::ReadOnly));
        QCOMPARE(verifyFile.readAll(), origBytes);

        // Corrupt image rejected safely
        const QString corruptPath = d.filePath(QStringLiteral("corrupt.png"));
        {
            QFile cf(corruptPath);
            QVERIFY(cf.open(QIODevice::WriteOnly));
            cf.write("this is not a PNG image at all");
        }
        QVERIFY(!ctrl.addCustomWallpaper(corruptPath));
        QVERIFY(!ctrl.errorMessage().isEmpty());
        QCOMPARE(ctrl.activeSource(), QFileInfo(customPng).absoluteFilePath());

        // Nonexistent image rejected safely
        QVERIFY(!ctrl.addCustomWallpaper(d.filePath(QStringLiteral("missing.jpg"))));
        QVERIFY(!ctrl.errorMessage().isEmpty());
    }

    void test4_and_5_persistenceAcrossSettingsAndShellRestarts() {
        QTemporaryDir userDir;
        QVERIFY(userDir.isValid());
        const QString customPng = createTestImage(QDir(userDir.path()), QStringLiteral("lake.png"), "PNG", QColor("#10B981"));
        QVERIFY(!customPng.isEmpty());

        {
            NovaWallpaperController settingsCtrl(false);
            QVERIFY(settingsCtrl.addCustomWallpaper(customPng));
            settingsCtrl.setActiveLayoutMode(QStringLiteral("tile"));
            settingsCtrl.sync();
        }

        // Settings restart restores selection, custom gallery item, and layout
        {
            NovaWallpaperController restoredSettings(false);
            QCOMPARE(restoredSettings.activeKind(), QStringLiteral("image"));
            QCOMPARE(restoredSettings.activeSource(), QFileInfo(customPng).absoluteFilePath());
            QCOMPARE(restoredSettings.activeLayoutMode(), QStringLiteral("tile"));
        }

        // Nova Shell startup / restart reads the exact same wallpaper & layout
        {
            nova::shell::ShellController shell;
            QCOMPARE(shell.wallpaperController()->activeKind(), QStringLiteral("image"));
            QCOMPARE(shell.wallpaperController()->activeSource(), QFileInfo(customPng).absoluteFilePath());
            QCOMPARE(shell.wallpaperController()->activeLayoutMode(), QStringLiteral("tile"));
        }
    }

    void test6_layoutsSolidGradientAndDynamicDayNight() {
        NovaWallpaperController ctrl(false);

        for (const QString& mode : {QStringLiteral("fill"), QStringLiteral("fit"),
                                    QStringLiteral("stretch"), QStringLiteral("center"),
                                    QStringLiteral("tile")}) {
            ctrl.setActiveLayoutMode(mode);
            QCOMPARE(ctrl.activeLayoutMode(), mode);
            QVERIFY(!NovaWallpaperController::layoutModeExplanation(mode).isEmpty());
        }

        ctrl.selectSolidColorHex(QStringLiteral("#064E3B"));
        QCOMPARE(ctrl.activeKind(), QStringLiteral("solid"));
        QCOMPARE(ctrl.activeSolidColor().name(QColor::HexRgb).toUpper(), QStringLiteral("#064E3B"));

        ctrl.selectGradientHex(QStringLiteral("#1E1B4B"), QStringLiteral("#A855F7"));
        QCOMPARE(ctrl.activeKind(), QStringLiteral("gradient"));
        QCOMPARE(ctrl.activeGradientStart().name(QColor::HexRgb).toUpper(), QStringLiteral("#1E1B4B"));
        QCOMPARE(ctrl.activeGradientEnd().name(QColor::HexRgb).toUpper(), QStringLiteral("#A855F7"));

        ctrl.selectDynamicWallpaper();
        QCOMPARE(ctrl.activeKind(), QStringLiteral("dynamic"));
        ctrl.setDynamicHourOverride(12);  // Daytime -> Light Aurora
        QCOMPARE(ctrl.activeResolvedSource(), NovaWallpaperController::defaultLightWallpaperSource());
        ctrl.setDynamicHourOverride(23);  // Nighttime -> Dark Aurora
        QCOMPARE(ctrl.activeResolvedSource(), NovaWallpaperController::defaultDarkWallpaperSource());
    }

    void test7_multipleMonitorsAndDisconnectReconnect() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString wallA = createTestImage(QDir(dir.path()), QStringLiteral("a.png"), "PNG", QColor("#0EA5E9"));
        const QString wallB = createTestImage(QDir(dir.path()), QStringLiteral("b.png"), "PNG", QColor("#A855F7"));

        NovaWallpaperController ctrl(false);
        const QVariantMap edp = makeDisplayVariant(QStringLiteral("eDP-1"), QStringLiteral("BOE"),
                                                   QStringLiteral("Internal Panel"), QStringLiteral("Internal Panel (eDP)"), true);
        const QVariantMap hdmi = makeDisplayVariant(QStringLiteral("HDMI-1"), QStringLiteral("MSI"),
                                                    QStringLiteral("MAG 255F E20"), QStringLiteral("HDMI"), false);
        ctrl.updateKnownMonitors({edp, hdmi});

        ctrl.setAssignmentMode(QStringLiteral("per-display"));
        const QString edpKey = NovaWallpaperController::stableMonitorKey(
            QStringLiteral("eDP-1"), QStringLiteral("BOE"), QStringLiteral("Internal Panel"), QStringLiteral("Internal Panel (eDP)"));
        const QString hdmiKey = NovaWallpaperController::stableMonitorKey(
            QStringLiteral("HDMI-1"), QStringLiteral("MSI"), QStringLiteral("MAG 255F E20"), QStringLiteral("HDMI"));

        ctrl.setSelectedMonitorKey(edpKey);
        ctrl.selectImageWallpaper(wallA);

        ctrl.setSelectedMonitorKey(hdmiKey);
        ctrl.selectImageWallpaper(wallB);
        ctrl.setActiveLayoutMode(QStringLiteral("fit"));

        QCOMPARE(ctrl.effectiveWallpaperForMonitor(edpKey).value(QStringLiteral("source")).toString(), wallA);
        QCOMPARE(ctrl.effectiveWallpaperForMonitor(hdmiKey).value(QStringLiteral("source")).toString(), wallB);
        QCOMPARE(ctrl.effectiveWallpaperForMonitor(hdmiKey).value(QStringLiteral("layoutMode")).toString(), QStringLiteral("fit"));

        // Disconnect external monitor -> selected monitor shifts safely to eDP-1 without crash
        ctrl.updateKnownMonitors({edp});
        QCOMPARE(ctrl.monitors().size(), 1);
        QCOMPARE(ctrl.selectedMonitorKey(), edpKey);

        // Reconnect external MSI monitor on HDMI-2 connector -> stable EDID key restores wallB & fit!
        const QVariantMap hdmiOnPort2 = makeDisplayVariant(QStringLiteral("HDMI-2"), QStringLiteral("MSI"),
                                                           QStringLiteral("MAG 255F E20"), QStringLiteral("HDMI"), false);
        ctrl.updateKnownMonitors({edp, hdmiOnPort2});
        QCOMPARE(ctrl.effectiveWallpaperForMonitor(hdmiKey).value(QStringLiteral("source")).toString(), wallB);
        QCOMPARE(ctrl.effectiveWallpaperForMonitor(hdmiKey).value(QStringLiteral("layoutMode")).toString(), QStringLiteral("fit"));
    }

    void test8_slideshowSchedulingAndCancellation() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        createTestImage(QDir(dir.path()), QStringLiteral("1.png"), "PNG", QColor("#0EA5E9"));
        createTestImage(QDir(dir.path()), QStringLiteral("2.png"), "PNG", QColor("#10B981"));
        createTestImage(QDir(dir.path()), QStringLiteral("3.png"), "PNG", QColor("#F59E0B"));

        NovaWallpaperController ctrl(true);
        ctrl.setBuiltInDirectoriesOverride({dir.path()}, false);

        QCOMPARE(NovaWallpaperController::intervalKeyToMs(QStringLiteral("5m")), 5 * 60 * 1000);
        QCOMPARE(NovaWallpaperController::intervalKeyToMs(QStringLiteral("15m")), 15 * 60 * 1000);
        QCOMPARE(NovaWallpaperController::intervalKeyToMs(QStringLiteral("30m")), 30 * 60 * 1000);
        QCOMPARE(NovaWallpaperController::intervalKeyToMs(QStringLiteral("1h")), 60 * 60 * 1000);
        QCOMPARE(NovaWallpaperController::intervalKeyToMs(QStringLiteral("daily")), 24 * 60 * 60 * 1000);

        ctrl.setSlideshowInterval(QStringLiteral("5m"));
        ctrl.setSlideshowEnabled(true);
        QVERIFY(ctrl.slideshowEnabled());
        QCOMPARE(ctrl.slideshowIntervalMs(), 5 * 60 * 1000);

        ctrl.advanceSlideNow();
        const QString firstSlide = ctrl.activeSource();
        ctrl.advanceSlideNow();
        const QString secondSlide = ctrl.activeSource();
        QVERIFY(!firstSlide.isEmpty() && !secondSlide.isEmpty());
        QVERIFY(firstSlide != secondSlide);

        // Cancel slideshow cleanly and confirm persistence
        ctrl.setSlideshowEnabled(false);
        ctrl.sync();

        NovaWallpaperController reloaded(false);
        QCOMPARE(reloaded.slideshowEnabled(), false);
        QCOMPARE(reloaded.slideshowInterval(), QStringLiteral("5m"));
    }

    void test9_missingWallpaperFileRecovery() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString tmpPng = createTestImage(QDir(dir.path()), QStringLiteral("vanish.png"), "PNG", QColor("#EF4444"));
        {
            NovaWallpaperController ctrl(false);
            QVERIFY(ctrl.addCustomWallpaper(tmpPng));
            ctrl.sync();
        }

        // Delete the user's wallpaper file behind the app's back
        QVERIFY(QFile::remove(tmpPng));

        NovaWallpaperController recovered(false);
        QVERIFY(!recovered.errorMessage().isEmpty());
        const QString safeSrc = recovered.activeResolvedSource();
        QVERIFY(safeSrc.startsWith(QLatin1String("qrc:/nova/branding/wallpapers/")));
    }
};

QTEST_MAIN(TestWallpaper)
#include "tst_wallpaper.moc"
