#pragma once

#include "nova/appkit/NovaPreferences.h"

#include <QColor>
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>

namespace nova::designsystem {
class NovaTheme;
}

namespace nova::appkit {

/**
 * @brief Single-source-of-truth Appearance & Theme controller synchronizing
 *        NovaTheme with shared NovaPreferences ("novaos") and live D-Bus/file updates
 *        across Nova Settings, Nova Shell, Dock, Launchpad, and native applications.
 */
class NovaThemeController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString storagePath READ storagePath CONSTANT)
    Q_PROPERTY(QString lastSavedMessage READ lastSavedMessage NOTIFY savedFeedbackChanged)
    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY themeSynced)
    Q_PROPERTY(QColor accentColor READ accentColor WRITE setAccentColor NOTIFY themeSynced)
    Q_PROPERTY(qreal glassOpacity READ glassOpacity WRITE setGlassOpacity NOTIFY themeSynced)
    Q_PROPERTY(bool dockMagnification READ dockMagnification WRITE setDockMagnification NOTIFY themeSynced)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY themeSynced)
    Q_PROPERTY(qreal uiScale READ uiScale WRITE setUiScale NOTIFY themeSynced)

public:
    static constexpr bool kDefaultDarkMode = true;
    static constexpr qreal kDefaultGlassOpacity = 0.76;
    static constexpr bool kDefaultDockMagnification = true;
    static constexpr bool kDefaultReducedMotion = false;
    static constexpr qreal kDefaultUiScale = 1.0;

    explicit NovaThemeController(nova::designsystem::NovaTheme* theme = nullptr,
                                 bool autoPersistThemeChanges = true,
                                 QObject* parent = nullptr);
    ~NovaThemeController() override = default;

    static QString defaultAccentHex();
    static QString canonicalAccentHex(const QColor& color);

    QString storagePath() const;
    QString lastSavedMessage() const noexcept;

    bool darkMode() const noexcept;
    QColor accentColor() const noexcept;
    qreal glassOpacity() const noexcept;
    bool dockMagnification() const noexcept;
    bool reducedMotion() const noexcept;
    qreal uiScale() const noexcept;

    Q_INVOKABLE void setDarkMode(bool dark);
    Q_INVOKABLE void setAccentColor(const QString& hexColor);
    void setAccentColor(const QColor& color);
    Q_INVOKABLE void setGlassOpacity(qreal opacity);
    Q_INVOKABLE void setDockMagnification(bool enabled);
    Q_INVOKABLE void setReducedMotion(bool reduced);
    Q_INVOKABLE void setUiScale(qreal scale);

    /**
     * @brief Loads saved preferences from shared "novaos" storage into NovaTheme
     *        without overwriting existing disk settings with defaults.
     */
    Q_INVOKABLE void loadFromPreferences();

    /**
     * @brief Reloads shared preferences only when values on disk changed cleanly.
     */
    Q_INVOKABLE void reloadFromDisk();

    Q_INVOKABLE void sync();

signals:
    void themeSynced();
    void preferencesSaved(const QString& summary);
    void savedFeedbackChanged();

private slots:
    void onThemeObjectChanged();
    void onExternalPreferencesUpdated();
    void onWatchedPathChanged(const QString& path);

private:
    struct Snapshot {
        bool darkMode = kDefaultDarkMode;
        QColor accentColor{QStringLiteral("#0EA5E9")};
        qreal glassOpacity = kDefaultGlassOpacity;
        bool dockMagnification = kDefaultDockMagnification;
        bool reducedMotion = kDefaultReducedMotion;
        qreal uiScale = kDefaultUiScale;
    };

    Snapshot readValidatedSnapshot();
    void applySnapshotToTheme(const Snapshot& snap);
    void persistChangedFields(const Snapshot& current);
    void broadcastDBusUpdate();
    void ensureWatcherPaths();
    void setSavedMessage(const QString& msg);

    nova::designsystem::NovaTheme* m_theme = nullptr;
    bool m_autoPersist = true;
    bool m_applyingFromStore = false;
    bool m_writingToStore = false;
    NovaPreferences m_sharedPreferences;
    QFileSystemWatcher m_watcher;
    Snapshot m_lastPersisted;
    QString m_lastSavedMessage;
};

}  // namespace nova::appkit
