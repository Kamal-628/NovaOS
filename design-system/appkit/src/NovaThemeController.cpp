#include "nova/appkit/NovaThemeController.h"

#include "nova/designsystem/NovaTheme.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QSettings>
#include <QSignalBlocker>

#include <algorithm>
#include <cmath>

namespace nova::appkit {

namespace {

const QLatin1String kKeyDarkMode("appearance/darkMode");
const QLatin1String kKeyAccentColor("appearance/accentColor");
const QLatin1String kKeyGlassOpacity("appearance/glassOpacity");
const QLatin1String kKeyDockMagnification("appearance/dockMagnification");
const QLatin1String kKeyReducedMotion("appearance/reducedMotion");
const QLatin1String kKeyUiScale("appearance/uiScale");

const QString kThemeDBusPath = QStringLiteral("/Theme");
const QString kThemeDBusInterface = QStringLiteral("org.novaos.Theme1");
const QString kThemeDBusSignal = QStringLiteral("themePreferencesChanged");

bool parseBoolSafe(const QVariant& val, bool fallback) {
    if (!val.isValid() || val.isNull()) {
        return fallback;
    }
    if (val.metaType().id() == QMetaType::Bool) {
        return val.toBool();
    }
    if (val.metaType().id() == QMetaType::Int || val.metaType().id() == QMetaType::LongLong ||
        val.metaType().id() == QMetaType::UInt || val.metaType().id() == QMetaType::ULongLong) {
        const qlonglong n = val.toLongLong();
        if (n == 0) {
            return false;
        }
        if (n == 1) {
            return true;
        }
        return fallback;
    }
    const QString str = val.toString().trimmed().toLower();
    if (str == QLatin1String("true") || str == QLatin1String("1") || str == QLatin1String("yes")) {
        return true;
    }
    if (str == QLatin1String("false") || str == QLatin1String("0") || str == QLatin1String("no")) {
        return false;
    }
    return fallback;
}

QColor parseColorSafe(const QVariant& val, const QColor& fallback) {
    if (!val.isValid() || val.isNull()) {
        return fallback;
    }
    const QString raw = val.toString().trimmed();
    if (raw.isEmpty()) {
        return fallback;
    }
    const QColor parsed(raw);
    if (!parsed.isValid() || parsed.alpha() == 0) {
        return fallback;
    }
    QColor opaque = parsed;
    opaque.setAlpha(255);
    return opaque;
}

qreal parseRangeRealSafe(const QVariant& val, qreal minVal, qreal maxVal, qreal fallback) {
    if (!val.isValid() || val.isNull()) {
        return fallback;
    }
    bool ok = false;
    const qreal parsed = val.toReal(&ok);
    if (!ok || !std::isfinite(parsed) || parsed < minVal || parsed > maxVal) {
        return fallback;
    }
    return parsed;
}

QVariant readWithLegacyFallback(const NovaPreferences& shared,
                                const QSettings* legacySettings,
                                const QString& key) {
    if (shared.contains(key)) {
        return shared.value(key);
    }
    if (legacySettings != nullptr && legacySettings->contains(key)) {
        return legacySettings->value(key);
    }
    return {};
}

}  // namespace

NovaThemeController::NovaThemeController(nova::designsystem::NovaTheme* theme,
                                         bool autoPersistThemeChanges,
                                         QObject* parent)
    : QObject(parent),
      m_theme(theme != nullptr ? theme : nova::designsystem::NovaTheme::instance()),
      m_autoPersist(autoPersistThemeChanges),
      m_sharedPreferences(QStringLiteral("novaos")) {
    loadFromPreferences();

    QObject::connect(m_theme,
                     &nova::designsystem::NovaTheme::themeChanged,
                     this,
                     &NovaThemeController::onThemeObjectChanged);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        bus.connect(QString(),
                    kThemeDBusPath,
                    kThemeDBusInterface,
                    kThemeDBusSignal,
                    this,
                    SLOT(onExternalPreferencesUpdated()));
    }

    QObject::connect(&m_watcher,
                     &QFileSystemWatcher::fileChanged,
                     this,
                     &NovaThemeController::onWatchedPathChanged);
    QObject::connect(&m_watcher,
                     &QFileSystemWatcher::directoryChanged,
                     this,
                     &NovaThemeController::onWatchedPathChanged);
    ensureWatcherPaths();
}

QString NovaThemeController::defaultAccentHex() {
    return QStringLiteral("#0EA5E9");
}

QString NovaThemeController::canonicalAccentHex(const QColor& color) {
    if (!color.isValid()) {
        return defaultAccentHex();
    }
    return color.name(QColor::HexRgb).toUpper();
}

QString NovaThemeController::storagePath() const {
    return m_sharedPreferences.storagePath();
}

QString NovaThemeController::lastSavedMessage() const noexcept {
    return m_lastSavedMessage;
}

bool NovaThemeController::darkMode() const noexcept {
    return m_theme->darkMode();
}

QColor NovaThemeController::accentColor() const noexcept {
    return m_theme->accentColor();
}

qreal NovaThemeController::glassOpacity() const noexcept {
    return m_theme->glassOpacity();
}

bool NovaThemeController::dockMagnification() const noexcept {
    return m_theme->dockMagnification();
}

bool NovaThemeController::reducedMotion() const noexcept {
    return m_theme->reducedMotion();
}

qreal NovaThemeController::uiScale() const noexcept {
    return m_theme->uiScale();
}

void NovaThemeController::setDarkMode(bool dark) {
    m_theme->setDarkMode(dark);
    if (m_autoPersist) {
        onThemeObjectChanged();
    }
}

void NovaThemeController::setAccentColor(const QString& hexColor) {
    const QColor parsed(hexColor.trimmed());
    if (!parsed.isValid()) {
        return;
    }
    setAccentColor(parsed);
}

void NovaThemeController::setAccentColor(const QColor& color) {
    if (!color.isValid()) {
        return;
    }
    m_theme->setAccentColor(color);
    if (m_autoPersist) {
        onThemeObjectChanged();
    }
}

void NovaThemeController::setGlassOpacity(qreal opacity) {
    m_theme->setGlassOpacity(opacity);
    if (m_autoPersist) {
        onThemeObjectChanged();
    }
}

void NovaThemeController::setDockMagnification(bool enabled) {
    m_theme->setDockMagnification(enabled);
    if (m_autoPersist) {
        onThemeObjectChanged();
    }
}

void NovaThemeController::setReducedMotion(bool reduced) {
    m_theme->setReducedMotion(reduced);
    if (m_autoPersist) {
        onThemeObjectChanged();
    }
}

void NovaThemeController::setUiScale(qreal scale) {
    m_theme->setUiScale(scale);
    if (m_autoPersist) {
        onThemeObjectChanged();
    }
}

NovaThemeController::Snapshot NovaThemeController::readValidatedSnapshot() {
    m_sharedPreferences.sync();

    // Support read-only fallback for earlier nova-settings.conf installs without overwriting
    // shared novaos.conf on startup.
    QSettings legacy(QStringLiteral("NovaOS"), QStringLiteral("nova-settings"));
    const QSettings* legacyPtr = QFileInfo::exists(legacy.fileName()) ? &legacy : nullptr;

    Snapshot snap;
    snap.darkMode = parseBoolSafe(
        readWithLegacyFallback(m_sharedPreferences, legacyPtr, kKeyDarkMode),
        kDefaultDarkMode);
    snap.accentColor = parseColorSafe(
        readWithLegacyFallback(m_sharedPreferences, legacyPtr, kKeyAccentColor),
        QColor(defaultAccentHex()));
    snap.glassOpacity = parseRangeRealSafe(
        readWithLegacyFallback(m_sharedPreferences, legacyPtr, kKeyGlassOpacity),
        0.35,
        0.96,
        kDefaultGlassOpacity);
    snap.dockMagnification = parseBoolSafe(
        readWithLegacyFallback(m_sharedPreferences, legacyPtr, kKeyDockMagnification),
        kDefaultDockMagnification);

    bool envReducedDefault = kDefaultReducedMotion;
    const QString envMotion =
        QProcessEnvironment::systemEnvironment().value(QStringLiteral("NOVA_REDUCED_MOTION"));
    if (envMotion == QLatin1String("1") ||
        envMotion.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0) {
        envReducedDefault = true;
    }
    snap.reducedMotion = parseBoolSafe(
        readWithLegacyFallback(m_sharedPreferences, legacyPtr, kKeyReducedMotion),
        envReducedDefault);

    snap.uiScale = parseRangeRealSafe(
        readWithLegacyFallback(m_sharedPreferences, legacyPtr, kKeyUiScale),
        0.85,
        1.40,
        kDefaultUiScale);
    return snap;
}

void NovaThemeController::applySnapshotToTheme(const Snapshot& snap) {
    m_applyingFromStore = true;
    m_lastPersisted = snap;
    m_theme->setDarkMode(snap.darkMode);
    m_theme->setAccentColor(snap.accentColor);
    m_theme->setGlassOpacity(snap.glassOpacity);
    m_theme->setDockMagnification(snap.dockMagnification);
    m_theme->setReducedMotion(snap.reducedMotion);
    m_theme->setUiScale(snap.uiScale);
    m_applyingFromStore = false;
    emit themeSynced();
}

void NovaThemeController::loadFromPreferences() {
    applySnapshotToTheme(readValidatedSnapshot());
}

void NovaThemeController::reloadFromDisk() {
    if (m_writingToStore) {
        return;
    }
    const Snapshot diskSnap = readValidatedSnapshot();
    const bool changed = diskSnap.darkMode != m_theme->darkMode() ||
                         diskSnap.accentColor != m_theme->accentColor() ||
                         !qFuzzyCompare(diskSnap.glassOpacity, m_theme->glassOpacity()) ||
                         diskSnap.dockMagnification != m_theme->dockMagnification() ||
                         diskSnap.reducedMotion != m_theme->reducedMotion() ||
                         !qFuzzyCompare(diskSnap.uiScale, m_theme->uiScale());
    if (changed) {
        applySnapshotToTheme(diskSnap);
    } else {
        m_lastPersisted = diskSnap;
    }
}

void NovaThemeController::sync() {
    m_sharedPreferences.sync();
}

void NovaThemeController::onThemeObjectChanged() {
    if (m_applyingFromStore) {
        return;
    }
    if (!m_autoPersist) {
        emit themeSynced();
        return;
    }

    Snapshot current;
    current.darkMode = m_theme->darkMode();
    current.accentColor = m_theme->accentColor();
    current.glassOpacity = m_theme->glassOpacity();
    current.dockMagnification = m_theme->dockMagnification();
    current.reducedMotion = m_theme->reducedMotion();
    current.uiScale = m_theme->uiScale();

    persistChangedFields(current);
    emit themeSynced();
}

void NovaThemeController::persistChangedFields(const Snapshot& current) {
    QStringList changedDescriptions;

    m_writingToStore = true;
    {
        QSignalBlocker watcherBlocker(&m_watcher);

        if (current.darkMode != m_lastPersisted.darkMode) {
            m_sharedPreferences.setValue(kKeyDarkMode, current.darkMode);
            m_lastPersisted.darkMode = current.darkMode;
            changedDescriptions << (current.darkMode ? QStringLiteral("Dark appearance")
                                                     : QStringLiteral("Light appearance"));
        }
        if (current.accentColor != m_lastPersisted.accentColor && current.accentColor.isValid()) {
            const QString hex = canonicalAccentHex(current.accentColor);
            m_sharedPreferences.setValue(kKeyAccentColor, hex);
            m_lastPersisted.accentColor = current.accentColor;
            changedDescriptions << QStringLiteral("Accent %1").arg(hex);
        }
        if (!qFuzzyCompare(current.glassOpacity, m_lastPersisted.glassOpacity)) {
            m_sharedPreferences.setValue(kKeyGlassOpacity, current.glassOpacity);
            m_lastPersisted.glassOpacity = current.glassOpacity;
            changedDescriptions << QStringLiteral("Glass %1%").arg(qRound(current.glassOpacity * 100.0));
        }
        if (current.dockMagnification != m_lastPersisted.dockMagnification) {
            m_sharedPreferences.setValue(kKeyDockMagnification, current.dockMagnification);
            m_lastPersisted.dockMagnification = current.dockMagnification;
            changedDescriptions << QStringLiteral("Dock magnification");
        }
        if (current.reducedMotion != m_lastPersisted.reducedMotion) {
            m_sharedPreferences.setValue(kKeyReducedMotion, current.reducedMotion);
            m_lastPersisted.reducedMotion = current.reducedMotion;
            changedDescriptions << QStringLiteral("Motion & effects");
        }
        if (!qFuzzyCompare(current.uiScale, m_lastPersisted.uiScale)) {
            m_sharedPreferences.setValue(kKeyUiScale, current.uiScale);
            m_lastPersisted.uiScale = current.uiScale;
            changedDescriptions << QStringLiteral("Scale %1x").arg(current.uiScale, 0, 'f', 2);
        }

        if (!changedDescriptions.isEmpty()) {
            m_sharedPreferences.sync();
        }
    }
    m_writingToStore = false;

    if (changedDescriptions.isEmpty()) {
        return;
    }

    ensureWatcherPaths();
    broadcastDBusUpdate();

    const QString summary = QStringLiteral("Saved · %1").arg(changedDescriptions.join(QStringLiteral(", ")));
    setSavedMessage(summary);
    emit preferencesSaved(summary);
}

void NovaThemeController::broadcastDBusUpdate() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return;
    }
    QDBusMessage msg =
        QDBusMessage::createSignal(kThemeDBusPath, kThemeDBusInterface, kThemeDBusSignal);
    bus.send(msg);
}

void NovaThemeController::onExternalPreferencesUpdated() {
    reloadFromDisk();
}

void NovaThemeController::onWatchedPathChanged(const QString& path) {
    Q_UNUSED(path);
    ensureWatcherPaths();
    reloadFromDisk();
}

void NovaThemeController::ensureWatcherPaths() {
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

void NovaThemeController::setSavedMessage(const QString& msg) {
    if (m_lastSavedMessage == msg) {
        return;
    }
    m_lastSavedMessage = msg;
    emit savedFeedbackChanged();
}

}  // namespace nova::appkit
