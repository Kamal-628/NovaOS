#pragma once

#include "nova/appkit/NovaPreferences.h"

#include <QAbstractListModel>
#include <QColor>
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

namespace nova::appkit {

struct WallpaperGalleryItem {
    QString id;
    QString title;
    QString source;      // Local filesystem path or qrc:/ URL
    QString kind;        // "image" | "dynamic"
    QString formatLabel; // "SVG", "PNG", "JPG", "WEBP", "Dynamic"
    bool builtIn = false;
    bool custom = false;
    bool valid = true;
};

struct WallpaperConfig {
    QString kind{QStringLiteral("dynamic")};   // "image" | "dynamic" | "solid" | "gradient"
    QString source;
    QString layoutMode{QStringLiteral("fill")}; // "fill" | "fit" | "stretch" | "center" | "tile"
    QColor solidColor{QStringLiteral("#0F172A")};
    QColor gradientStart{QStringLiteral("#0F172A")};
    QColor gradientEnd{QStringLiteral("#0EA5E9")};

    QVariantMap toVariantMap() const;
    static WallpaperConfig fromVariantMap(const QVariantMap& map, const WallpaperConfig& fallback);
    bool operator==(const WallpaperConfig& other) const;
};

/**
 * @brief List model exposing validated built-in and custom wallpapers.
 */
class WallpaperGalleryModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY galleryChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        TitleRole,
        SourceRole,
        PreviewSourceRole,
        KindRole,
        FormatLabelRole,
        BuiltInRole,
        CustomRole
    };
    Q_ENUM(Roles)

    explicit WallpaperGalleryModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const noexcept;
    void setItems(const QVector<WallpaperGalleryItem>& items);
    const QVector<WallpaperGalleryItem>& items() const noexcept;

signals:
    void galleryChanged();

private:
    QVector<WallpaperGalleryItem> m_items;
};

/**
 * @brief Single-source-of-truth Wallpaper & Desktop Background controller backed by
 *        NovaPreferences ("novaos"), supporting built-in/custom image validation,
 *        layout modes, solid/gradient/dynamic day-night backgrounds, multi-monitor
 *        stable assignment, slideshow scheduling, and live D-Bus/file propagation.
 */
class NovaWallpaperController : public QObject {
    Q_OBJECT

    Q_PROPERTY(nova::appkit::WallpaperGalleryModel* galleryModel READ galleryModel CONSTANT)
    Q_PROPERTY(QString storagePath READ storagePath CONSTANT)

    Q_PROPERTY(QString assignmentMode READ assignmentMode WRITE setAssignmentMode NOTIFY wallpaperChanged)
    Q_PROPERTY(QString selectedMonitorKey READ selectedMonitorKey WRITE setSelectedMonitorKey NOTIFY selectedMonitorChanged)
    Q_PROPERTY(QVariantList monitors READ monitors NOTIFY monitorsChanged)

    Q_PROPERTY(QString activeKind READ activeKind NOTIFY wallpaperChanged)
    Q_PROPERTY(QString activeSource READ activeSource NOTIFY wallpaperChanged)
    Q_PROPERTY(QString activeResolvedSource READ activeResolvedSource NOTIFY wallpaperChanged)
    Q_PROPERTY(QString activeLayoutMode READ activeLayoutMode WRITE setActiveLayoutMode NOTIFY wallpaperChanged)
    Q_PROPERTY(QString layoutDescription READ layoutDescription NOTIFY wallpaperChanged)
    Q_PROPERTY(QColor activeSolidColor READ activeSolidColor WRITE setActiveSolidColor NOTIFY wallpaperChanged)
    Q_PROPERTY(QColor activeGradientStart READ activeGradientStart WRITE setActiveGradientStart NOTIFY wallpaperChanged)
    Q_PROPERTY(QColor activeGradientEnd READ activeGradientEnd WRITE setActiveGradientEnd NOTIFY wallpaperChanged)

    Q_PROPERTY(bool slideshowEnabled READ slideshowEnabled WRITE setSlideshowEnabled NOTIFY wallpaperChanged)
    Q_PROPERTY(QString slideshowInterval READ slideshowInterval WRITE setSlideshowInterval NOTIFY wallpaperChanged)
    Q_PROPERTY(int slideshowIntervalMs READ slideshowIntervalMs NOTIFY wallpaperChanged)

    Q_PROPERTY(QStringList supportedFormats READ supportedFormats CONSTANT)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY feedbackChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY feedbackChanged)

public:
    explicit NovaWallpaperController(bool runTimers = true, QObject* parent = nullptr);
    ~NovaWallpaperController() override = default;

    static QString defaultDarkWallpaperSource();
    static QString defaultLightWallpaperSource();
    static QString stableMonitorKey(const QString& connectorName,
                                    const QString& manufacturer,
                                    const QString& modelName,
                                    const QString& connectorType);
    static int intervalKeyToMs(const QString& intervalKey);
    static QString normalizeIntervalKey(const QString& intervalKey);
    static QString normalizeLayoutMode(const QString& mode);
    static QString layoutModeExplanation(const QString& mode);
    static bool validateImageFile(const QString& localPath, QString* formatOut = nullptr, QString* errorOut = nullptr);
    static QString toQmlImageSource(const QString& pathOrUrl);

    WallpaperGalleryModel* galleryModel() noexcept;
    QString storagePath() const;

    QString assignmentMode() const noexcept;
    void setAssignmentMode(const QString& mode);

    QString selectedMonitorKey() const noexcept;
    void setSelectedMonitorKey(const QString& key);
    QVariantList monitors() const noexcept;

    QString activeKind() const;
    QString activeSource() const;
    QString activeResolvedSource() const;
    QString activeLayoutMode() const;
    QString layoutDescription() const;
    QColor activeSolidColor() const;
    QColor activeGradientStart() const;
    QColor activeGradientEnd() const;

    bool slideshowEnabled() const noexcept;
    QString slideshowInterval() const noexcept;
    int slideshowIntervalMs() const noexcept;

    QStringList supportedFormats() const;
    QString statusMessage() const noexcept;
    QString errorMessage() const noexcept;

    Q_INVOKABLE void selectImageWallpaper(const QString& source);
    Q_INVOKABLE void selectDynamicWallpaper();
    Q_INVOKABLE void setActiveLayoutMode(const QString& mode);
    Q_INVOKABLE void setActiveSolidColor(const QColor& color);
    Q_INVOKABLE void selectSolidColorHex(const QString& hexColor);
    Q_INVOKABLE void setGradient(const QColor& startColor, const QColor& endColor);
    Q_INVOKABLE void setActiveGradientStart(const QColor& color);
    Q_INVOKABLE void setActiveGradientEnd(const QColor& color);
    Q_INVOKABLE void selectGradientHex(const QString& startHex, const QString& endHex);

    Q_INVOKABLE bool addCustomWallpaper(const QString& localPath);
    Q_INVOKABLE void removeCustomWallpaper(const QString& localPath);

    Q_INVOKABLE void setSlideshowEnabled(bool enabled);
    Q_INVOKABLE void setSlideshowInterval(const QString& intervalKey);
    Q_INVOKABLE void advanceSlideNow();

    // Update known monitors from DisplayModel (or unit tests) using stable output keys
    void updateKnownMonitors(const QVariantList& displayOutputs);
    Q_INVOKABLE QVariantMap effectiveWallpaperForMonitor(const QString& monitorKey = QString()) const;
    Q_INVOKABLE QString primaryMonitorKey() const;

    Q_INVOKABLE void refreshGallery();
    Q_INVOKABLE void loadFromPreferences();
    Q_INVOKABLE void reloadFromDisk();
    Q_INVOKABLE void sync();

    // Testability hooks (override paths / clock / built-in QRC fallback cleanly in tests)
    void setBuiltInDirectoriesOverride(const QStringList& dirs, bool allowQrcFallback = false);
    void setDynamicHourOverride(int hour0to23);  // pass -1 to resume real local clock
    void setDarkAppearanceActive(bool dark);

signals:
    void wallpaperChanged();
    void selectedMonitorChanged();
    void monitorsChanged();
    void feedbackChanged();

private slots:
    void onExternalUpdated();
    void onWatchedPathChanged(const QString& path);
    void onSlideshowTimeout();
    void onDynamicClockTick();

private:
    WallpaperConfig& editableTargetConfig();
    const WallpaperConfig& targetConfigForKey(const QString& monitorKey) const;
    QString resolveRenderableSource(const WallpaperConfig& cfg, QString* warningOut = nullptr) const;
    void saveAndBroadcast(const QString& feedbackMsg);
    void updateSlideshowTimer();
    void ensureWatcherPaths();
    void setFeedback(const QString& status, const QString& error = QString());

    bool m_runTimers = true;
    bool m_loadingFromStore = false;
    bool m_writingToStore = false;
    bool m_allowQrcBuiltInFallback = true;
    bool m_hasBuiltInOverride = false;
    QStringList m_builtInDirOverrides;
    int m_dynamicHourOverride = -1;
    bool m_darkAppearanceActive = true;

    NovaPreferences m_sharedPreferences;
    QFileSystemWatcher m_watcher;
    WallpaperGalleryModel m_galleryModel;

    QString m_assignmentMode{QStringLiteral("all")};
    QString m_selectedMonitorKey;
    QVariantList m_monitors;
    WallpaperConfig m_globalConfig;
    QMap<QString, WallpaperConfig> m_perDisplayConfigs;
    QStringList m_customWallpapers;

    bool m_slideshowEnabled = false;
    QString m_slideshowInterval{QStringLiteral("15m")};
    int m_slideshowIndex = 0;

    QTimer m_slideshowTimer;
    QTimer m_dynamicClockTimer;

    QString m_statusMessage;
    QString m_errorMessage;
};

}  // namespace nova::appkit
