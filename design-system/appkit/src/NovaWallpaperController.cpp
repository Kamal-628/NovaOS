#include "nova/appkit/NovaWallpaperController.h"

#include "nova/appkit/NovaRuntimePaths.h"
#include "nova/designsystem/NovaTheme.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSignalBlocker>
#include <QTime>
#include <QUrl>

namespace nova::appkit {

namespace {

const QLatin1String kKeyAssignmentMode("wallpaper/assignmentMode");
const QLatin1String kKeyKind("wallpaper/kind");
const QLatin1String kKeySource("wallpaper/source");
const QLatin1String kKeyLayoutMode("wallpaper/layoutMode");
const QLatin1String kKeySolidColor("wallpaper/solidColor");
const QLatin1String kKeyGradStart("wallpaper/gradientStart");
const QLatin1String kKeyGradEnd("wallpaper/gradientEnd");
const QLatin1String kKeyPerDisplayJson("wallpaper/perDisplayJson");
const QLatin1String kKeyCustomList("wallpaper/customWallpapers");
const QLatin1String kKeySlideEnabled("wallpaper/slideshowEnabled");
const QLatin1String kKeySlideInterval("wallpaper/slideshowInterval");
const QLatin1String kKeySlideIndex("wallpaper/slideshowIndex");

const QString kWallpaperDBusPath = QStringLiteral("/Wallpaper");
const QString kWallpaperDBusInterface = QStringLiteral("org.novaos.Wallpaper1");
const QString kWallpaperDBusSignal = QStringLiteral("wallpaperPreferencesChanged");

constexpr qint64 kMaxWallpaperBytes = 128LL * 1024LL * 1024LL;

QStringList allowedExtensionsForQt() {
    QStringList exts = {QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("png")};
    const QList<QByteArray> qtFormats = QImageReader::supportedImageFormats();
    if (qtFormats.contains("webp")) {
        exts << QStringLiteral("webp");
    }
    if (qtFormats.contains("svg")) {
        exts << QStringLiteral("svg");
    }
    return exts;
}

QColor safeColor(const QVariant& v, const QColor& fallback) {
    if (!v.isValid() || v.isNull()) {
        return fallback;
    }
    const QColor c(v.toString().trimmed());
    if (!c.isValid() || c.alpha() == 0) {
        return fallback;
    }
    return c;
}

}  // namespace

QVariantMap WallpaperConfig::toVariantMap() const {
    QVariantMap m;
    m.insert(QStringLiteral("kind"), kind);
    m.insert(QStringLiteral("source"), source);
    m.insert(QStringLiteral("layoutMode"), layoutMode);
    m.insert(QStringLiteral("solidColor"), solidColor.name(QColor::HexRgb));
    m.insert(QStringLiteral("gradientStart"), gradientStart.name(QColor::HexRgb));
    m.insert(QStringLiteral("gradientEnd"), gradientEnd.name(QColor::HexRgb));
    return m;
}

WallpaperConfig WallpaperConfig::fromVariantMap(const QVariantMap& map, const WallpaperConfig& fallback) {
    WallpaperConfig c = fallback;
    const QString k = map.value(QStringLiteral("kind")).toString().trimmed().toLower();
    if (k == QLatin1String("image") || k == QLatin1String("dynamic") ||
        k == QLatin1String("solid") || k == QLatin1String("gradient")) {
        c.kind = k;
    }
    if (map.contains(QStringLiteral("source"))) {
        c.source = map.value(QStringLiteral("source")).toString().trimmed();
    }
    c.layoutMode = NovaWallpaperController::normalizeLayoutMode(
        map.value(QStringLiteral("layoutMode"), c.layoutMode).toString());
    c.solidColor = safeColor(map.value(QStringLiteral("solidColor")), c.solidColor);
    c.gradientStart = safeColor(map.value(QStringLiteral("gradientStart")), c.gradientStart);
    c.gradientEnd = safeColor(map.value(QStringLiteral("gradientEnd")), c.gradientEnd);
    return c;
}

bool WallpaperConfig::operator==(const WallpaperConfig& other) const {
    return kind == other.kind && source == other.source && layoutMode == other.layoutMode &&
           solidColor == other.solidColor && gradientStart == other.gradientStart &&
           gradientEnd == other.gradientEnd;
}

WallpaperGalleryModel::WallpaperGalleryModel(QObject* parent) : QAbstractListModel(parent) {}

int WallpaperGalleryModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : m_items.size();
}

QVariant WallpaperGalleryModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) {
        return {};
    }
    const WallpaperGalleryItem& it = m_items.at(index.row());
    switch (role) {
    case IdRole:
        return it.id;
    case TitleRole:
        return it.title;
    case SourceRole:
        return it.source;
    case PreviewSourceRole:
        return NovaWallpaperController::toQmlImageSource(it.source);
    case KindRole:
        return it.kind;
    case FormatLabelRole:
        return it.formatLabel;
    case BuiltInRole:
        return it.builtIn;
    case CustomRole:
        return it.custom;
    default:
        return {};
    }
}

QHash<int, QByteArray> WallpaperGalleryModel::roleNames() const {
    return {
        {IdRole, "wallpaperId"},
        {TitleRole, "title"},
        {SourceRole, "sourcePath"},
        {PreviewSourceRole, "previewSource"},
        {KindRole, "kind"},
        {FormatLabelRole, "formatLabel"},
        {BuiltInRole, "builtIn"},
        {CustomRole, "custom"},
    };
}

int WallpaperGalleryModel::count() const noexcept {
    return m_items.size();
}

void WallpaperGalleryModel::setItems(const QVector<WallpaperGalleryItem>& items) {
    beginResetModel();
    m_items = items;
    endResetModel();
    emit galleryChanged();
}

const QVector<WallpaperGalleryItem>& WallpaperGalleryModel::items() const noexcept {
    return m_items;
}

NovaWallpaperController::NovaWallpaperController(bool runTimers, QObject* parent)
    : QObject(parent),
      m_runTimers(runTimers),
      m_sharedPreferences(QStringLiteral("novaos")) {
    m_darkAppearanceActive = nova::designsystem::NovaTheme::instance()->darkMode();
    connect(nova::designsystem::NovaTheme::instance(),
            &nova::designsystem::NovaTheme::themeChanged,
            this,
            [this]() {
                const bool dark = nova::designsystem::NovaTheme::instance()->darkMode();
                if (m_darkAppearanceActive != dark) {
                    m_darkAppearanceActive = dark;
                    emit wallpaperChanged();
                }
            });

    m_globalConfig.kind = QStringLiteral("dynamic");
    m_globalConfig.source = m_darkAppearanceActive ? defaultDarkWallpaperSource() : defaultLightWallpaperSource();
    m_globalConfig.layoutMode = QStringLiteral("fill");

    if (m_runTimers) {
        m_slideshowTimer.setSingleShot(false);
        connect(&m_slideshowTimer, &QTimer::timeout, this, &NovaWallpaperController::onSlideshowTimeout);

        m_dynamicClockTimer.setInterval(60 * 1000);
        connect(&m_dynamicClockTimer, &QTimer::timeout, this, &NovaWallpaperController::onDynamicClockTick);
        m_dynamicClockTimer.start();
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.connect(QString(),
                    kWallpaperDBusPath,
                    kWallpaperDBusInterface,
                    kWallpaperDBusSignal,
                    this,
                    SLOT(onExternalUpdated()));
    }

    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &NovaWallpaperController::onWatchedPathChanged);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &NovaWallpaperController::onWatchedPathChanged);
    ensureWatcherPaths();

    loadFromPreferences();
    refreshGallery();
}

QString NovaWallpaperController::defaultDarkWallpaperSource() {
    return QStringLiteral("qrc:/nova/branding/wallpapers/nova-aurora-dark.svg");
}

QString NovaWallpaperController::defaultLightWallpaperSource() {
    return QStringLiteral("qrc:/nova/branding/wallpapers/nova-aurora-light.svg");
}

QString NovaWallpaperController::stableMonitorKey(const QString& connectorName,
                                                  const QString& manufacturer,
                                                  const QString& modelName,
                                                  const QString& connectorType) {
    const QString mfg = manufacturer.trimmed();
    const QString mdl = modelName.trimmed();
    if (!mdl.isEmpty()) {
        return QStringLiteral("edid:%1:%2|%3")
            .arg(mfg.isEmpty() ? QStringLiteral("UNKNOWN") : mfg,
                 mdl,
                 connectorType.isEmpty() ? QStringLiteral("Display") : connectorType);
    }
    return QStringLiteral("conn:%1").arg(connectorName.trimmed().isEmpty() ? QStringLiteral("primary")
                                                                           : connectorName.trimmed());
}

QString NovaWallpaperController::normalizeIntervalKey(const QString& intervalKey) {
    const QString k = intervalKey.trimmed().toLower();
    if (k == QLatin1String("5m") || k == QLatin1String("15m") ||
        k == QLatin1String("30m") || k == QLatin1String("1h") ||
        k == QLatin1String("daily")) {
        return k;
    }
    return QStringLiteral("15m");
}

int NovaWallpaperController::intervalKeyToMs(const QString& intervalKey) {
    const QString norm = normalizeIntervalKey(intervalKey);
    if (norm == QLatin1String("5m")) return 5 * 60 * 1000;
    if (norm == QLatin1String("15m")) return 15 * 60 * 1000;
    if (norm == QLatin1String("30m")) return 30 * 60 * 1000;
    if (norm == QLatin1String("1h")) return 60 * 60 * 1000;
    return 24 * 60 * 60 * 1000;
}

QString NovaWallpaperController::normalizeLayoutMode(const QString& mode) {
    const QString m = mode.trimmed().toLower();
    if (m == QLatin1String("fill") || m == QLatin1String("fit") ||
        m == QLatin1String("stretch") || m == QLatin1String("center") ||
        m == QLatin1String("tile")) {
        return m;
    }
    return QStringLiteral("fill");
}

QString NovaWallpaperController::layoutModeExplanation(const QString& mode) {
    const QString norm = normalizeLayoutMode(mode);
    if (norm == QLatin1String("fill")) {
        return QStringLiteral("Fill / Crop — scales image proportionally to cover the screen, cropping overflow edges.");
    }
    if (norm == QLatin1String("fit")) {
        return QStringLiteral("Fit — displays the complete image scaled within screen bounds over background color.");
    }
    if (norm == QLatin1String("stretch")) {
        return QStringLiteral("Stretch — stretches width and height independently to fill exact screen dimensions.");
    }
    if (norm == QLatin1String("center")) {
        return QStringLiteral("Center — renders image centered at native pixel size with surrounding background fill.");
    }
    return QStringLiteral("Tile — repeats the image seamlessly across the entire display.");
}

bool NovaWallpaperController::validateImageFile(const QString& localPath,
                                                QString* formatOut,
                                                QString* errorOut) {
    const QFileInfo fi(localPath);
    if (localPath.isEmpty() || !fi.exists() || !fi.isFile() || !fi.isReadable()) {
        if (errorOut) *errorOut = QStringLiteral("Wallpaper file does not exist or is unreadable.");
        return false;
    }
    if (fi.size() <= 0 || fi.size() > kMaxWallpaperBytes) {
        if (errorOut) *errorOut = QStringLiteral("Wallpaper file size is empty or exceeds 128 MiB limit.");
        return false;
    }

    QImageReader reader(fi.absoluteFilePath());
    reader.setAutoTransform(true);
    const QByteArray fmt = reader.format().toLower();
    if (fmt.isEmpty() || !QImageReader::supportedImageFormats().contains(fmt)) {
        if (errorOut) *errorOut = QStringLiteral("Unsupported or unrecognized image format.");
        return false;
    }
    if (!reader.canRead()) {
        if (errorOut) *errorOut = QStringLiteral("Corrupt or unreadable image header: %1").arg(reader.errorString());
        return false;
    }
    if (fmt == "svg" || fmt == "svgz") {
        // Verify SVG parses cleanly without requiring huge raster allocation
        const QSize sz = reader.size();
        if (sz.width() <= 0 || sz.height() <= 0) {
            if (errorOut) *errorOut = QStringLiteral("Invalid SVG dimensions.");
            return false;
        }
    } else {
        const QImage img = reader.read();
        if (img.isNull()) {
            if (errorOut) *errorOut = QStringLiteral("Image failed decode validation: %1").arg(reader.errorString());
            return false;
        }
    }
    if (formatOut) {
        *formatOut = QString::fromLatin1(fmt).toUpper();
    }
    return true;
}

QString NovaWallpaperController::toQmlImageSource(const QString& pathOrUrl) {
    if (pathOrUrl.isEmpty()) {
        return {};
    }
    if (pathOrUrl.startsWith(QLatin1String("qrc:/")) ||
        pathOrUrl.startsWith(QLatin1String("file://"))) {
        return pathOrUrl;
    }
    return QUrl::fromLocalFile(pathOrUrl).toString();
}

WallpaperGalleryModel* NovaWallpaperController::galleryModel() noexcept {
    return &m_galleryModel;
}

QString NovaWallpaperController::storagePath() const {
    return m_sharedPreferences.storagePath();
}

QString NovaWallpaperController::assignmentMode() const noexcept {
    return m_assignmentMode;
}

void NovaWallpaperController::setAssignmentMode(const QString& mode) {
    const QString norm = (mode.trimmed().toLower() == QLatin1String("per-display"))
                             ? QStringLiteral("per-display")
                             : QStringLiteral("all");
    if (m_assignmentMode == norm) {
        return;
    }
    m_assignmentMode = norm;
    if (norm == QLatin1String("per-display") && !m_selectedMonitorKey.isEmpty() &&
        !m_perDisplayConfigs.contains(m_selectedMonitorKey)) {
        m_perDisplayConfigs.insert(m_selectedMonitorKey, m_globalConfig);
    }
    saveAndBroadcast(norm == QLatin1String("per-display")
                         ? QStringLiteral("Per-display wallpaper assignment active")
                         : QStringLiteral("Same wallpaper across all displays"));
}

QString NovaWallpaperController::selectedMonitorKey() const noexcept {
    return m_selectedMonitorKey;
}

void NovaWallpaperController::setSelectedMonitorKey(const QString& key) {
    if (m_selectedMonitorKey == key) {
        return;
    }
    m_selectedMonitorKey = key;
    emit selectedMonitorChanged();
    emit wallpaperChanged();
}

QVariantList NovaWallpaperController::monitors() const noexcept {
    return m_monitors;
}

const WallpaperConfig& NovaWallpaperController::targetConfigForKey(const QString& monitorKey) const {
    if (m_assignmentMode == QLatin1String("per-display")) {
        const QString lookup = monitorKey.isEmpty() ? m_selectedMonitorKey : monitorKey;
        if (!lookup.isEmpty()) {
            const auto it = m_perDisplayConfigs.constFind(lookup);
            if (it != m_perDisplayConfigs.constEnd()) {
                return it.value();
            }
        }
    }
    return m_globalConfig;
}

WallpaperConfig& NovaWallpaperController::editableTargetConfig() {
    if (m_assignmentMode == QLatin1String("per-display") && !m_selectedMonitorKey.isEmpty()) {
        if (!m_perDisplayConfigs.contains(m_selectedMonitorKey)) {
            m_perDisplayConfigs.insert(m_selectedMonitorKey, m_globalConfig);
        }
        return m_perDisplayConfigs[m_selectedMonitorKey];
    }
    return m_globalConfig;
}

QString NovaWallpaperController::resolveRenderableSource(const WallpaperConfig& cfg, QString* warningOut) const {
    if (cfg.kind == QLatin1String("dynamic")) {
        const int hour = (m_dynamicHourOverride >= 0 && m_dynamicHourOverride <= 23)
                             ? m_dynamicHourOverride
                             : QTime::currentTime().hour();
        const bool isDaytime = (hour >= 6 && hour < 18);
        return isDaytime ? defaultLightWallpaperSource() : defaultDarkWallpaperSource();
    }
    if (cfg.kind != QLatin1String("image")) {
        return {};
    }
    if (cfg.source.startsWith(QLatin1String("qrc:/"))) {
        return cfg.source;
    }
    if (!cfg.source.isEmpty()) {
        QString err;
        if (validateImageFile(cfg.source, nullptr, &err)) {
            return toQmlImageSource(cfg.source);
        }
        if (warningOut) {
            *warningOut = QStringLiteral("Missing or invalid wallpaper '%1' — using safe default.").arg(cfg.source);
        }
    }
    return m_darkAppearanceActive ? defaultDarkWallpaperSource() : defaultLightWallpaperSource();
}

QString NovaWallpaperController::activeKind() const {
    return targetConfigForKey(m_selectedMonitorKey).kind;
}

QString NovaWallpaperController::activeSource() const {
    return targetConfigForKey(m_selectedMonitorKey).source;
}

QString NovaWallpaperController::activeResolvedSource() const {
    return resolveRenderableSource(targetConfigForKey(m_selectedMonitorKey));
}

QString NovaWallpaperController::activeLayoutMode() const {
    return targetConfigForKey(m_selectedMonitorKey).layoutMode;
}

QString NovaWallpaperController::layoutDescription() const {
    return layoutModeExplanation(activeLayoutMode());
}

QColor NovaWallpaperController::activeSolidColor() const {
    return targetConfigForKey(m_selectedMonitorKey).solidColor;
}

QColor NovaWallpaperController::activeGradientStart() const {
    return targetConfigForKey(m_selectedMonitorKey).gradientStart;
}

QColor NovaWallpaperController::activeGradientEnd() const {
    return targetConfigForKey(m_selectedMonitorKey).gradientEnd;
}

bool NovaWallpaperController::slideshowEnabled() const noexcept {
    return m_slideshowEnabled;
}

QString NovaWallpaperController::slideshowInterval() const noexcept {
    return m_slideshowInterval;
}

int NovaWallpaperController::slideshowIntervalMs() const noexcept {
    return intervalKeyToMs(m_slideshowInterval);
}

QStringList NovaWallpaperController::supportedFormats() const {
    return allowedExtensionsForQt();
}

QString NovaWallpaperController::statusMessage() const noexcept {
    return m_statusMessage;
}

QString NovaWallpaperController::errorMessage() const noexcept {
    return m_errorMessage;
}

void NovaWallpaperController::selectImageWallpaper(const QString& source) {
    if (source.isEmpty()) {
        return;
    }
    if (!source.startsWith(QLatin1String("qrc:/"))) {
        QString err;
        if (!validateImageFile(source, nullptr, &err)) {
            setFeedback(QString(), err);
            return;
        }
    }
    WallpaperConfig& cfg = editableTargetConfig();
    cfg.kind = QStringLiteral("image");
    cfg.source = source;
    saveAndBroadcast(QStringLiteral("Wallpaper updated"));
}

void NovaWallpaperController::selectDynamicWallpaper() {
    WallpaperConfig& cfg = editableTargetConfig();
    cfg.kind = QStringLiteral("dynamic");
    saveAndBroadcast(QStringLiteral("Dynamic day/night wallpaper selected"));
}

void NovaWallpaperController::setActiveLayoutMode(const QString& mode) {
    const QString norm = normalizeLayoutMode(mode);
    WallpaperConfig& cfg = editableTargetConfig();
    if (cfg.layoutMode == norm) {
        return;
    }
    cfg.layoutMode = norm;
    saveAndBroadcast(QStringLiteral("Wallpaper layout: %1").arg(norm));
}

void NovaWallpaperController::setActiveSolidColor(const QColor& color) {
    if (!color.isValid()) {
        setFeedback(QString(), QStringLiteral("Invalid background color."));
        return;
    }
    WallpaperConfig& cfg = editableTargetConfig();
    cfg.kind = QStringLiteral("solid");
    cfg.solidColor = color;
    saveAndBroadcast(QStringLiteral("Solid background color: %1").arg(color.name(QColor::HexRgb).toUpper()));
}

void NovaWallpaperController::selectSolidColorHex(const QString& hexColor) {
    setActiveSolidColor(QColor(hexColor.trimmed()));
}

void NovaWallpaperController::setGradient(const QColor& startColor, const QColor& endColor) {
    if (!startColor.isValid() || !endColor.isValid()) {
        setFeedback(QString(), QStringLiteral("Invalid gradient colors."));
        return;
    }
    WallpaperConfig& cfg = editableTargetConfig();
    cfg.kind = QStringLiteral("gradient");
    cfg.gradientStart = startColor;
    cfg.gradientEnd = endColor;
    saveAndBroadcast(QStringLiteral("Gradient background updated"));
}

void NovaWallpaperController::setActiveGradientStart(const QColor& color) {
    setGradient(color, activeGradientEnd());
}

void NovaWallpaperController::setActiveGradientEnd(const QColor& color) {
    setGradient(activeGradientStart(), color);
}

void NovaWallpaperController::selectGradientHex(const QString& startHex, const QString& endHex) {
    setGradient(QColor(startHex.trimmed()), QColor(endHex.trimmed()));
}

bool NovaWallpaperController::addCustomWallpaper(const QString& localPath) {
    QString err;
    if (!validateImageFile(localPath, nullptr, &err)) {
        setFeedback(QString(), err);
        return false;
    }
    const QString canonical = QFileInfo(localPath).absoluteFilePath();
    if (!m_customWallpapers.contains(canonical)) {
        m_customWallpapers.push_back(canonical);
    }
    refreshGallery();

    WallpaperConfig& cfg = editableTargetConfig();
    cfg.kind = QStringLiteral("image");
    cfg.source = canonical;
    saveAndBroadcast(QStringLiteral("Added custom wallpaper: %1").arg(QFileInfo(canonical).fileName()));
    return true;
}

void NovaWallpaperController::removeCustomWallpaper(const QString& localPath) {
    const QString canonical = QFileInfo(localPath).absoluteFilePath();
    if (!m_customWallpapers.removeAll(canonical) && !m_customWallpapers.removeAll(localPath)) {
        return;
    }
    refreshGallery();
    saveAndBroadcast(QStringLiteral("Removed custom wallpaper reference"));
}

void NovaWallpaperController::setSlideshowEnabled(bool enabled) {
    if (m_slideshowEnabled == enabled) {
        return;
    }
    m_slideshowEnabled = enabled;
    updateSlideshowTimer();
    saveAndBroadcast(enabled ? QStringLiteral("Wallpaper slideshow enabled (%1)").arg(m_slideshowInterval)
                             : QStringLiteral("Wallpaper slideshow disabled"));
}

void NovaWallpaperController::setSlideshowInterval(const QString& intervalKey) {
    const QString norm = normalizeIntervalKey(intervalKey);
    if (m_slideshowInterval == norm) {
        return;
    }
    m_slideshowInterval = norm;
    updateSlideshowTimer();
    saveAndBroadcast(QStringLiteral("Slideshow interval set to %1").arg(norm));
}

void NovaWallpaperController::advanceSlideNow() {
    QVector<WallpaperGalleryItem> imageItems;
    for (const WallpaperGalleryItem& it : m_galleryModel.items()) {
        if (it.kind == QLatin1String("image")) {
            imageItems.push_back(it);
        }
    }
    if (imageItems.isEmpty()) {
        return;
    }
    m_slideshowIndex = (m_slideshowIndex + 1) % imageItems.size();
    const WallpaperGalleryItem& next = imageItems.at(m_slideshowIndex);

    WallpaperConfig& cfg = editableTargetConfig();
    cfg.kind = QStringLiteral("image");
    cfg.source = next.source;
    saveAndBroadcast(QStringLiteral("Slideshow advanced to %1").arg(next.title));
}

void NovaWallpaperController::updateSlideshowTimer() {
    if (!m_runTimers) {
        return;
    }
    if (m_slideshowEnabled && m_galleryModel.count() > 1) {
        m_slideshowTimer.start(intervalKeyToMs(m_slideshowInterval));
    } else {
        m_slideshowTimer.stop();
    }
}

void NovaWallpaperController::onSlideshowTimeout() {
    if (m_slideshowEnabled) {
        advanceSlideNow();
    }
}

void NovaWallpaperController::onDynamicClockTick() {
    if (m_globalConfig.kind == QLatin1String("dynamic")) {
        emit wallpaperChanged();
    } else {
        for (const auto& cfg : m_perDisplayConfigs) {
            if (cfg.kind == QLatin1String("dynamic")) {
                emit wallpaperChanged();
                return;
            }
        }
    }
}

void NovaWallpaperController::updateKnownMonitors(const QVariantList& displayOutputs) {
    QVariantList nextList;
    QString primaryKey;

    for (const QVariant& v : displayOutputs) {
        const QVariantMap m = v.toMap();
        const bool connected = m.value(QStringLiteral("connected"), true).toBool();
        const bool enabled = m.value(QStringLiteral("enabled"), true).toBool();
        if (!connected || !enabled) {
            continue;
        }
        const QString name = m.value(QStringLiteral("name")).toString();
        const QString mfg = m.value(QStringLiteral("manufacturer")).toString();
        const QString model = m.value(QStringLiteral("modelName")).toString();
        const QString type = m.value(QStringLiteral("connectorType")).toString();
        const bool primary = m.value(QStringLiteral("primary"), false).toBool();

        const QString key = stableMonitorKey(name, mfg, model, type);
        QVariantMap row;
        row.insert(QStringLiteral("monitorKey"), key);
        row.insert(QStringLiteral("name"), name);
        row.insert(QStringLiteral("label"),
                   model.isEmpty() ? name : QStringLiteral("%1 (%2)").arg(name, model));
        row.insert(QStringLiteral("primary"), primary);
        row.insert(QStringLiteral("width"), m.value(QStringLiteral("width"), 1920));
        row.insert(QStringLiteral("height"), m.value(QStringLiteral("height"), 1080));
        nextList.push_back(row);

        if (primary || primaryKey.isEmpty()) {
            primaryKey = key;
        }
    }

    if (m_monitors == nextList && !m_selectedMonitorKey.isEmpty()) {
        return;
    }

    m_monitors = nextList;
    bool selectedStillPresent = false;
    for (const QVariant& item : m_monitors) {
        if (item.toMap().value(QStringLiteral("monitorKey")).toString() == m_selectedMonitorKey) {
            selectedStillPresent = true;
            break;
        }
    }
    if (!selectedStillPresent) {
        m_selectedMonitorKey = primaryKey;
        emit selectedMonitorChanged();
    }
    emit monitorsChanged();
    emit wallpaperChanged();
}

QString NovaWallpaperController::primaryMonitorKey() const {
    for (const QVariant& item : m_monitors) {
        const QVariantMap m = item.toMap();
        if (m.value(QStringLiteral("primary")).toBool()) {
            return m.value(QStringLiteral("monitorKey")).toString();
        }
    }
    return m_monitors.isEmpty() ? QString() : m_monitors.first().toMap().value(QStringLiteral("monitorKey")).toString();
}

QVariantMap NovaWallpaperController::effectiveWallpaperForMonitor(const QString& monitorKey) const {
    const WallpaperConfig& cfg = targetConfigForKey(monitorKey);
    QString warning;
    const QString resolvedSource = resolveRenderableSource(cfg, &warning);

    QVariantMap out = cfg.toVariantMap();
    out.insert(QStringLiteral("resolvedSource"), resolvedSource);
    out.insert(QStringLiteral("warning"), warning);
    return out;
}

void NovaWallpaperController::setBuiltInDirectoriesOverride(const QStringList& dirs, bool allowQrcFallback) {
    m_hasBuiltInOverride = true;
    m_builtInDirOverrides = dirs;
    m_allowQrcBuiltInFallback = allowQrcFallback;
    refreshGallery();
}

void NovaWallpaperController::setDynamicHourOverride(int hour0to23) {
    m_dynamicHourOverride = hour0to23;
    emit wallpaperChanged();
}

void NovaWallpaperController::setDarkAppearanceActive(bool dark) {
    m_darkAppearanceActive = dark;
    emit wallpaperChanged();
}

void NovaWallpaperController::refreshGallery() {
    QVector<WallpaperGalleryItem> items;
    QSet<QString> seenSources;

    QStringList searchDirs;
    if (m_hasBuiltInOverride) {
        searchDirs = m_builtInDirOverrides;
    } else {
        QString devDir;
#ifdef NOVA_BRANDING_WALLPAPERS_DIR
        devDir = QStringLiteral(NOVA_BRANDING_WALLPAPERS_DIR);
#endif
        searchDirs = nova::appkit::resolveNovaDataDirs(QStringLiteral("wallpapers"), devDir);
        const QString legacySystemDir = QStringLiteral("/usr/share/backgrounds/nova");
        if (!searchDirs.contains(legacySystemDir)) {
            searchDirs.append(legacySystemDir);
        }
    }

    const QStringList allowed = allowedExtensionsForQt();

    // Dynamic Time-of-Day item available when Nova Aurora QRC built-in fallback or repo SVGs exist
    bool hasAnyBuiltIn = false;
    for (const QString& dirPath : searchDirs) {
        QDir dir(dirPath);
        if (!dir.exists()) {
            continue;
        }
        const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
        for (const QFileInfo& fi : entries) {
            const QString ext = fi.suffix().toLower();
            if (!allowed.contains(ext)) {
                continue;
            }
            const QString path = fi.absoluteFilePath();
            if (seenSources.contains(path)) {
                continue;
            }
            QString fmtLabel;
            if (!validateImageFile(path, &fmtLabel)) {
                continue;
            }
            seenSources.insert(path);
            hasAnyBuiltIn = true;

            WallpaperGalleryItem it;
            it.id = QStringLiteral("builtin:%1").arg(fi.fileName());
            it.title = fi.completeBaseName().replace(QLatin1Char('-'), QLatin1Char(' ')).replace(QLatin1Char('_'), QLatin1Char(' '));
            it.source = path;
            it.kind = QStringLiteral("image");
            it.formatLabel = fmtLabel;
            it.builtIn = true;
            items.push_back(it);
        }
    }

    if (!hasAnyBuiltIn && m_allowQrcBuiltInFallback) {
        for (const QPair<QString, QString>& pair : {
                 QPair<QString, QString>{QStringLiteral("Nova Aurora Dark"), defaultDarkWallpaperSource()},
                 QPair<QString, QString>{QStringLiteral("Nova Aurora Light"), defaultLightWallpaperSource()}}) {
            seenSources.insert(pair.second);
            WallpaperGalleryItem it;
            it.id = pair.second;
            it.title = pair.first;
            it.source = pair.second;
            it.kind = QStringLiteral("image");
            it.formatLabel = QStringLiteral("SVG");
            it.builtIn = true;
            items.push_back(it);
        }
        hasAnyBuiltIn = true;
    }

    if (hasAnyBuiltIn) {
        WallpaperGalleryItem dyn;
        dyn.id = QStringLiteral("nova-aurora-dynamic");
        dyn.title = QStringLiteral("Nova Aurora (Dynamic Day/Night)");
        dyn.source = resolveRenderableSource(WallpaperConfig{QStringLiteral("dynamic"), {}, QStringLiteral("fill")});
        dyn.kind = QStringLiteral("dynamic");
        dyn.formatLabel = QStringLiteral("Dynamic");
        dyn.builtIn = true;
        items.prepend(dyn);
    }

    // Custom user wallpapers (validated cleanly; stale corrupt/missing entries flagged cleanly & skipped in gallery)
    for (const QString& customPath : m_customWallpapers) {
        const QString canon = QFileInfo(customPath).absoluteFilePath();
        if (seenSources.contains(canon)) {
            continue;
        }
        QString fmtLabel;
        if (!validateImageFile(canon, &fmtLabel)) {
            continue;
        }
        seenSources.insert(canon);
        WallpaperGalleryItem it;
        it.id = QStringLiteral("custom:%1").arg(canon);
        it.title = QFileInfo(canon).completeBaseName();
        it.source = canon;
        it.kind = QStringLiteral("image");
        it.formatLabel = fmtLabel;
        it.custom = true;
        items.push_back(it);
    }

    m_galleryModel.setItems(items);
    updateSlideshowTimer();
}

void NovaWallpaperController::loadFromPreferences() {
    m_loadingFromStore = true;
    m_sharedPreferences.sync();

    const QString mode = m_sharedPreferences.value(kKeyAssignmentMode, QStringLiteral("all")).toString().trimmed().toLower();
    m_assignmentMode = (mode == QLatin1String("per-display")) ? QStringLiteral("per-display") : QStringLiteral("all");

    WallpaperConfig fallback;
    fallback.kind = QStringLiteral("dynamic");
    fallback.source = m_darkAppearanceActive ? defaultDarkWallpaperSource() : defaultLightWallpaperSource();
    fallback.layoutMode = QStringLiteral("fill");

    QVariantMap globalMap;
    if (m_sharedPreferences.contains(kKeyKind)) {
        globalMap.insert(QStringLiteral("kind"), m_sharedPreferences.value(kKeyKind));
    }
    if (m_sharedPreferences.contains(kKeySource)) {
        globalMap.insert(QStringLiteral("source"), m_sharedPreferences.value(kKeySource));
    }
    if (m_sharedPreferences.contains(kKeyLayoutMode)) {
        globalMap.insert(QStringLiteral("layoutMode"), m_sharedPreferences.value(kKeyLayoutMode));
    }
    if (m_sharedPreferences.contains(kKeySolidColor)) {
        globalMap.insert(QStringLiteral("solidColor"), m_sharedPreferences.value(kKeySolidColor));
    }
    if (m_sharedPreferences.contains(kKeyGradStart)) {
        globalMap.insert(QStringLiteral("gradientStart"), m_sharedPreferences.value(kKeyGradStart));
    }
    if (m_sharedPreferences.contains(kKeyGradEnd)) {
        globalMap.insert(QStringLiteral("gradientEnd"), m_sharedPreferences.value(kKeyGradEnd));
    }
    m_globalConfig = WallpaperConfig::fromVariantMap(globalMap, fallback);

    // Recover gracefully if active image path was deleted or corrupted on disk
    QString recoveryWarning;
    if (m_globalConfig.kind == QLatin1String("image") &&
        !m_globalConfig.source.startsWith(QLatin1String("qrc:/"))) {
        resolveRenderableSource(m_globalConfig, &recoveryWarning);
    }

    m_perDisplayConfigs.clear();
    const QByteArray perDispRaw = m_sharedPreferences.value(kKeyPerDisplayJson).toString().toUtf8();
    if (!perDispRaw.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(perDispRaw);
        if (doc.isObject()) {
            const QJsonObject obj = doc.object();
            for (auto it = obj.begin(); it != obj.end(); ++it) {
                if (it.value().isObject()) {
                    m_perDisplayConfigs.insert(
                        it.key(),
                        WallpaperConfig::fromVariantMap(it.value().toObject().toVariantMap(), m_globalConfig));
                }
            }
        }
    }

    m_customWallpapers = m_sharedPreferences.value(kKeyCustomList).toStringList();
    m_slideshowEnabled = m_sharedPreferences.value(kKeySlideEnabled, false).toBool();
    m_slideshowInterval = normalizeIntervalKey(m_sharedPreferences.value(kKeySlideInterval, QStringLiteral("15m")).toString());
    m_slideshowIndex = qMax(0, m_sharedPreferences.value(kKeySlideIndex, 0).toInt());

    m_loadingFromStore = false;
    updateSlideshowTimer();
    if (!recoveryWarning.isEmpty()) {
        setFeedback(QString(), recoveryWarning);
    }
    emit wallpaperChanged();
}

void NovaWallpaperController::reloadFromDisk() {
    if (m_writingToStore) {
        return;
    }
    loadFromPreferences();
    refreshGallery();
}

void NovaWallpaperController::sync() {
    m_sharedPreferences.sync();
}

void NovaWallpaperController::saveAndBroadcast(const QString& feedbackMsg) {
    if (m_loadingFromStore) {
        return;
    }

    m_writingToStore = true;
    {
        QSignalBlocker blocker(&m_watcher);

        m_sharedPreferences.setValue(kKeyAssignmentMode, m_assignmentMode);
        m_sharedPreferences.setValue(kKeyKind, m_globalConfig.kind);
        m_sharedPreferences.setValue(kKeySource, m_globalConfig.source);
        m_sharedPreferences.setValue(kKeyLayoutMode, m_globalConfig.layoutMode);
        m_sharedPreferences.setValue(kKeySolidColor, m_globalConfig.solidColor.name(QColor::HexRgb));
        m_sharedPreferences.setValue(kKeyGradStart, m_globalConfig.gradientStart.name(QColor::HexRgb));
        m_sharedPreferences.setValue(kKeyGradEnd, m_globalConfig.gradientEnd.name(QColor::HexRgb));
        m_sharedPreferences.setValue(kKeyCustomList, m_customWallpapers);
        m_sharedPreferences.setValue(kKeySlideEnabled, m_slideshowEnabled);
        m_sharedPreferences.setValue(kKeySlideInterval, m_slideshowInterval);
        m_sharedPreferences.setValue(kKeySlideIndex, m_slideshowIndex);

        QJsonObject perDispObj;
        for (auto it = m_perDisplayConfigs.begin(); it != m_perDisplayConfigs.end(); ++it) {
            perDispObj.insert(it.key(), QJsonObject::fromVariantMap(it.value().toVariantMap()));
        }
        m_sharedPreferences.setValue(
            kKeyPerDisplayJson,
            QString::fromUtf8(QJsonDocument(perDispObj).toJson(QJsonDocument::Compact)));
        m_sharedPreferences.sync();
    }
    m_writingToStore = false;

    ensureWatcherPaths();

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.send(QDBusMessage::createSignal(kWallpaperDBusPath, kWallpaperDBusInterface, kWallpaperDBusSignal));
    }

    setFeedback(feedbackMsg);
    emit wallpaperChanged();
}

void NovaWallpaperController::onExternalUpdated() {
    reloadFromDisk();
}

void NovaWallpaperController::onWatchedPathChanged(const QString& path) {
    Q_UNUSED(path);
    ensureWatcherPaths();
    reloadFromDisk();
}

void NovaWallpaperController::ensureWatcherPaths() {
    const QString path = m_sharedPreferences.storagePath();
    if (path.isEmpty()) {
        return;
    }
    const QFileInfo fi(path);
    const QString dirPath = fi.absolutePath();
    if (!dirPath.isEmpty()) {
        if (QDir(dirPath).exists()) {
            if (!m_watcher.directories().contains(dirPath)) {
                m_watcher.addPath(dirPath);
            }
        } else {
            const QString parentDir = QFileInfo(dirPath).absolutePath();
            if (!parentDir.isEmpty() && QDir(parentDir).exists() &&
                !m_watcher.directories().contains(parentDir)) {
                m_watcher.addPath(parentDir);
            }
        }
    }
    if (fi.exists() && !m_watcher.files().contains(path)) {
        m_watcher.addPath(path);
    }
}

void NovaWallpaperController::setFeedback(const QString& status, const QString& error) {
    if (m_statusMessage == status && m_errorMessage == error) {
        return;
    }
    m_statusMessage = status;
    m_errorMessage = error;
    emit feedbackChanged();
}

}  // namespace nova::appkit
