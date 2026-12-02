#pragma once

#include <QColor>
#include <QObject>
#include <QQmlEngine>
#include <QString>

namespace nova::designsystem {

/**
 * @brief Reactive theme, typography, spacing, motion, and scale token provider
 *        for Nova Glass Light and Dark modes.
 */
class NovaTheme : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool darkMode READ darkMode WRITE setDarkMode NOTIFY themeChanged)
    Q_PROPERTY(qreal glassOpacity READ glassOpacity WRITE setGlassOpacity NOTIFY themeChanged)
    Q_PROPERTY(QColor accentColor READ accentColor WRITE setAccentColor NOTIFY themeChanged)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY themeChanged)
    Q_PROPERTY(bool dockMagnification READ dockMagnification WRITE setDockMagnification NOTIFY themeChanged)
    Q_PROPERTY(qreal uiScale READ uiScale WRITE setUiScale NOTIFY themeChanged)

    Q_PROPERTY(QColor backgroundPrimary READ backgroundPrimary NOTIFY themeChanged)
    Q_PROPERTY(QColor backgroundSecondary READ backgroundSecondary NOTIFY themeChanged)
    Q_PROPERTY(QColor glassFill READ glassFill NOTIFY themeChanged)
    Q_PROPERTY(QColor glassElevatedFill READ glassElevatedFill NOTIFY themeChanged)
    Q_PROPERTY(QColor glassBorder READ glassBorder NOTIFY themeChanged)
    Q_PROPERTY(QColor glassHighlight READ glassHighlight NOTIFY themeChanged)
    Q_PROPERTY(QColor textPrimary READ textPrimary NOTIFY themeChanged)
    Q_PROPERTY(QColor textSecondary READ textSecondary NOTIFY themeChanged)
    Q_PROPERTY(QColor textMuted READ textMuted NOTIFY themeChanged)
    Q_PROPERTY(qreal shadowOpacity READ shadowOpacity NOTIFY themeChanged)

    Q_PROPERTY(QColor dangerColor READ dangerColor CONSTANT)
    Q_PROPERTY(QColor warningColor READ warningColor CONSTANT)
    Q_PROPERTY(QColor successColor READ successColor CONSTANT)

    Q_PROPERTY(int cornerRadiusSmall READ cornerRadiusSmall CONSTANT)
    Q_PROPERTY(int cornerRadiusMedium READ cornerRadiusMedium CONSTANT)
    Q_PROPERTY(int cornerRadiusLarge READ cornerRadiusLarge CONSTANT)
    Q_PROPERTY(int spacingXS READ spacingXS CONSTANT)
    Q_PROPERTY(int spacingS READ spacingS CONSTANT)
    Q_PROPERTY(int spacingM READ spacingM CONSTANT)
    Q_PROPERTY(int spacingL READ spacingL CONSTANT)
    Q_PROPERTY(int menuBarHeight READ menuBarHeight NOTIFY themeChanged)
    Q_PROPERTY(int dockHeight READ dockHeight NOTIFY themeChanged)

    Q_PROPERTY(int animationFast READ animationFast NOTIFY themeChanged)
    Q_PROPERTY(int animationNormal READ animationNormal NOTIFY themeChanged)
    Q_PROPERTY(int animationSpring READ animationSpring NOTIFY themeChanged)

    Q_PROPERTY(QString fontFamilySans READ fontFamilySans CONSTANT)
    Q_PROPERTY(QString fontFamilyMono READ fontFamilyMono CONSTANT)

public:
    // Non-default constructor ensures Qt 6 QML_SINGLETON invokes create(QQmlEngine*, QJSEngine*)
    // so C++ and QML always share NovaTheme::instance().
    explicit NovaTheme(QObject* parent);

    static NovaTheme* instance();
    static NovaTheme* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);

    bool darkMode() const noexcept;
    void setDarkMode(bool dark);

    qreal glassOpacity() const noexcept;
    void setGlassOpacity(qreal opacity);

    QColor accentColor() const noexcept;
    void setAccentColor(const QColor& color);

    bool reducedMotion() const noexcept;
    void setReducedMotion(bool reduced);

    bool dockMagnification() const noexcept;
    void setDockMagnification(bool enabled);

    qreal uiScale() const noexcept;
    void setUiScale(qreal scale);

    QColor backgroundPrimary() const;
    QColor backgroundSecondary() const;
    QColor glassFill() const;
    QColor glassElevatedFill() const;
    QColor glassBorder() const;
    QColor glassHighlight() const;
    QColor textPrimary() const;
    QColor textSecondary() const;
    QColor textMuted() const;
    qreal shadowOpacity() const noexcept;

    QColor dangerColor() const noexcept { return QColor(QStringLiteral("#FF453A")); }
    QColor warningColor() const noexcept { return QColor(QStringLiteral("#FFD60A")); }
    QColor successColor() const noexcept { return QColor(QStringLiteral("#32D74B")); }

    int cornerRadiusSmall() const noexcept { return 8; }
    int cornerRadiusMedium() const noexcept { return 14; }
    int cornerRadiusLarge() const noexcept { return 22; }
    int spacingXS() const noexcept { return 4; }
    int spacingS() const noexcept { return 8; }
    int spacingM() const noexcept { return 14; }
    int spacingL() const noexcept { return 20; }
    int menuBarHeight() const noexcept;
    int dockHeight() const noexcept;

    int animationFast() const noexcept;
    int animationNormal() const noexcept;
    int animationSpring() const noexcept;

    QString fontFamilySans() const { return QStringLiteral("Inter"); }
    QString fontFamilyMono() const { return QStringLiteral("JetBrains Mono"); }

    Q_INVOKABLE void toggleTheme();
    Q_INVOKABLE int scaled(int px) const noexcept;

signals:
    void themeChanged();

private:
    bool m_darkMode = true;
    qreal m_glassOpacity = 0.76;
    QColor m_accentColor{QStringLiteral("#0EA5E9")};
    bool m_reducedMotion = false;
    bool m_dockMagnification = true;
    qreal m_uiScale = 1.0;
};

}  // namespace nova::designsystem
