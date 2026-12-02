#include "nova/designsystem/NovaTheme.h"

#include <algorithm>

namespace nova::designsystem {

NovaTheme::NovaTheme(QObject* parent) : QObject(parent) {}

NovaTheme* NovaTheme::instance() {
    static NovaTheme s_instance;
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

QColor NovaTheme::backgroundPrimary() const {
    return m_darkMode ? QColor(QStringLiteral("#0B1120")) : QColor(QStringLiteral("#EEF2FF"));
}

QColor NovaTheme::backgroundSecondary() const {
    return m_darkMode ? QColor(QStringLiteral("#131C31")) : QColor(QStringLiteral("#F8FAFC"));
}

QColor NovaTheme::glassFill() const {
    QColor base = m_darkMode ? QColor(18, 24, 38) : QColor(248, 250, 252);
    base.setAlphaF(m_glassOpacity);
    return base;
}

QColor NovaTheme::glassElevatedFill() const {
    QColor base = m_darkMode ? QColor(28, 36, 56) : QColor(255, 255, 255);
    base.setAlphaF(std::min(0.95, m_glassOpacity + 0.10));
    return base;
}

QColor NovaTheme::glassBorder() const {
    return m_darkMode ? QColor(255, 255, 255, 42) : QColor(15, 23, 42, 28);
}

QColor NovaTheme::glassHighlight() const {
    return m_darkMode ? QColor(255, 255, 255, 22) : QColor(255, 255, 255, 165);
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

void NovaTheme::toggleTheme() {
    setDarkMode(!m_darkMode);
}

}  // namespace nova::designsystem
