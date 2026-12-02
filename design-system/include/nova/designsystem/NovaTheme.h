#pragma once

#include <QColor>
#include <QObject>
#include <QQmlEngine>

namespace nova::designsystem {

/**
 * @brief Reactive theme token provider for Nova Glass Light and Dark modes.
 */
class NovaTheme : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY themeChanged)
    Q_PROPERTY(qreal glassOpacity READ glassOpacity WRITE setGlassOpacity NOTIFY themeChanged)
    Q_PROPERTY(QColor accentColor READ accentColor WRITE setAccentColor NOTIFY themeChanged)

    Q_PROPERTY(QColor backgroundPrimary READ backgroundPrimary NOTIFY themeChanged)
    Q_PROPERTY(QColor backgroundSecondary READ backgroundSecondary NOTIFY themeChanged)
    Q_PROPERTY(QColor glassFill READ glassFill NOTIFY themeChanged)
    Q_PROPERTY(QColor glassElevatedFill READ glassElevatedFill NOTIFY themeChanged)
    Q_PROPERTY(QColor glassBorder READ glassBorder NOTIFY themeChanged)
    Q_PROPERTY(QColor glassHighlight READ glassHighlight NOTIFY themeChanged)
    Q_PROPERTY(QColor textPrimary READ textPrimary NOTIFY themeChanged)
    Q_PROPERTY(QColor textSecondary READ textSecondary NOTIFY themeChanged)
    Q_PROPERTY(QColor textMuted READ textMuted NOTIFY themeChanged)

    Q_PROPERTY(QColor dangerColor READ dangerColor CONSTANT)
    Q_PROPERTY(QColor warningColor READ warningColor CONSTANT)
    Q_PROPERTY(QColor successColor READ successColor CONSTANT)

    Q_PROPERTY(int cornerRadiusSmall READ cornerRadiusSmall CONSTANT)
    Q_PROPERTY(int cornerRadiusMedium READ cornerRadiusMedium CONSTANT)
    Q_PROPERTY(int cornerRadiusLarge READ cornerRadiusLarge CONSTANT)
    Q_PROPERTY(int menuBarHeight READ menuBarHeight CONSTANT)
    Q_PROPERTY(int dockHeight READ dockHeight CONSTANT)

public:
    explicit NovaTheme(QObject* parent = nullptr);

    static NovaTheme* instance();
    static NovaTheme* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);

    bool darkMode() const noexcept;
    void setDarkMode(bool dark);

    qreal glassOpacity() const noexcept;
    void setGlassOpacity(qreal opacity);

    QColor accentColor() const noexcept;
    void setAccentColor(const QColor& color);

    QColor backgroundPrimary() const;
    QColor backgroundSecondary() const;
    QColor glassFill() const;
    QColor glassElevatedFill() const;
    QColor glassBorder() const;
    QColor glassHighlight() const;
    QColor textPrimary() const;
    QColor textSecondary() const;
    QColor textMuted() const;

    QColor dangerColor() const noexcept { return QColor(QStringLiteral("#FF453A")); }
    QColor warningColor() const noexcept { return QColor(QStringLiteral("#FFD60A")); }
    QColor successColor() const noexcept { return QColor(QStringLiteral("#32D74B")); }

    int cornerRadiusSmall() const noexcept { return 8; }
    int cornerRadiusMedium() const noexcept { return 14; }
    int cornerRadiusLarge() const noexcept { return 22; }
    int menuBarHeight() const noexcept { return 30; }
    int dockHeight() const noexcept { return 68; }

    Q_INVOKABLE void toggleTheme();

signals:
    void themeChanged();

private:
    bool m_darkMode = true;
    qreal m_glassOpacity = 0.76;
    QColor m_accentColor{QStringLiteral("#0EA5E9")};
};

}  // namespace nova::designsystem
