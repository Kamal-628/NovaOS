#include "nova/designsystem/NovaTheme.h"

#include <QProcessEnvironment>

#include <algorithm>
#include <cmath>

namespace nova::designsystem {

NovaTheme::NovaTheme(QObject* parent) : QObject(parent) {
    const QString envMotion = QProcessEnvironment::systemEnvironment().value(QStringLiteral("NOVA_REDUCED_MOTION"));
    if (envMotion == QLatin1String("1") || envMotion.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0) {
        m_reducedMotion = true;
    }
}

NovaTheme* NovaTheme::instance() {
    static NovaTheme s_instance(nullptr);
    return &s_instance;
}

NovaTheme* NovaTheme::create(QQmlEngine* qmlEngine, QJSEngine* jsEngine) {
    Q_UNUSED(qmlEngine);
    Q_UNUSED(jsEngine);
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    return inst;
}

bool NovaTheme::darkMode() const noexcept {
    return m_darkMode;
}

void NovaTheme::setDarkMode(bool dark) {
    if (m_darkMode == dark) {
        return;
    }
    m_darkMode = dark;
    emit themeChanged();
}

qreal NovaTheme::glassOpacity() const noexcept {
    return m_glassOpacity;
}

void NovaTheme::setGlassOpacity(qreal opacity) {
    const qreal clamped = std::clamp(opacity, 0.35, 0.96);
    if (qFuzzyCompare(m_glassOpacity, clamped)) {
        return;
    }
    m_glassOpacity = clamped;
    emit themeChanged();
}

QColor NovaTheme::accentColor() const noexcept {
    return m_accentColor;
}

void NovaTheme::setAccentColor(const QColor& color) {
    if (!color.isValid() || m_accentColor == color) {
        return;
    }
    m_accentColor = color;
    emit themeChanged();
}

bool NovaTheme::reducedMotion() const noexcept {
    return m_reducedMotion;
}

void NovaTheme::setReducedMotion(bool reduced) {
    if (m_reducedMotion == reduced) {
        return;
    }
    m_reducedMotion = reduced;
    emit themeChanged();
}

bool NovaTheme::dockMagnification() const noexcept {
    return m_dockMagnification;
}

void NovaTheme::setDockMagnification(bool enabled) {
    if (m_dockMagnification == enabled) {
        return;
    }
    m_dockMagnification = enabled;
    emit themeChanged();
}

qreal NovaTheme::uiScale() const noexcept {
    return m_uiScale;
}

void NovaTheme::setUiScale(qreal scale) {
    const qreal clamped = std::clamp(scale, 0.85, 1.40);
    if (qFuzzyCompare(m_uiScale, clamped)) {
        return;
    }
    m_uiScale = clamped;
    emit themeChanged();
}

QColor NovaTheme::backgroundPrimary() const {
    return m_darkMode ? QColor(QStringLiteral("#090E1A")) : QColor(QStringLiteral("#EEF2FF"));
}

QColor NovaTheme::backgroundSecondary() const {
    return m_darkMode ? QColor(QStringLiteral("#131C31")) : QColor(QStringLiteral("#F8FAFC"));
}

QColor NovaTheme::glassFill() const {
    QColor base = m_darkMode ? QColor(18, 25, 40) : QColor(250, 252, 255);
    base.setAlphaF(m_glassOpacity);
    return base;
}

QColor NovaTheme::glassElevatedFill() const {
    QColor base = m_darkMode ? QColor(28, 37, 58) : QColor(255, 255, 255);
    base.setAlphaF(std::min(0.95, m_glassOpacity + 0.11));
    return base;
}

QColor NovaTheme::glassBorder() const {
    return m_darkMode ? QColor(255, 255, 255, 44) : QColor(15, 23, 42, 26);
}

QColor NovaTheme::glassHighlight() const {
    return m_darkMode ? QColor(255, 255, 255, 26) : QColor(255, 255, 255, 185);
}

QColor NovaTheme::textPrimary() const {
    return m_darkMode ? QColor(QStringLiteral("#F8FAFC")) : QColor(QStringLiteral("#0F172A"));
}

QColor NovaTheme::textSecondary() const {
    return m_darkMode ? QColor(QStringLiteral("#CBD5E1")) : QColor(QStringLiteral("#334155"));
}

QColor NovaTheme::textMuted() const {
    return m_darkMode ? QColor(QStringLiteral("#94A3B8")) : QColor(QStringLiteral("#64748B"));
}

qreal NovaTheme::shadowOpacity() const noexcept {
    return m_darkMode ? 0.44 : 0.18;
}

int NovaTheme::menuBarHeight() const noexcept {
    return scaled(30);
}

int NovaTheme::dockHeight() const noexcept {
    return scaled(68);
}

int NovaTheme::animationFast() const noexcept {
    return m_reducedMotion ? 0 : 120;
}

int NovaTheme::animationNormal() const noexcept {
    return m_reducedMotion ? 0 : 180;
}

int NovaTheme::animationSpring() const noexcept {
    return m_reducedMotion ? 0 : 210;
}

void NovaTheme::toggleTheme() {
    setDarkMode(!m_darkMode);
}

int NovaTheme::scaled(int px) const noexcept {
    return static_cast<int>(std::lround(static_cast<double>(px) * m_uiScale));
}

}  // namespace nova::designsystem
