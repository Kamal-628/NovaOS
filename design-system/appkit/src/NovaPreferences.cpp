#include "nova/appkit/NovaPreferences.h"

#include <QSettings>

namespace nova::appkit {

NovaPreferences::NovaPreferences(const QString& appId, QObject* parent)
    : QObject(parent),
      m_appId(appId.isEmpty() ? QStringLiteral("novaos") : appId),
      m_settings(new QSettings(QStringLiteral("NovaOS"), m_appId, this)) {}

NovaPreferences::~NovaPreferences() {
    if (m_settings != nullptr) {
        m_settings->sync();
    }
}

QString NovaPreferences::appId() const noexcept {
    return m_appId;
}

QString NovaPreferences::storagePath() const {
    return m_settings != nullptr ? m_settings->fileName() : QString();
}

QVariant NovaPreferences::value(const QString& key, const QVariant& defaultValue) const {
    return m_settings != nullptr ? m_settings->value(key, defaultValue) : defaultValue;
}

void NovaPreferences::setValue(const QString& key, const QVariant& val) {
    if (m_settings == nullptr || key.isEmpty()) {
        return;
    }
    m_settings->setValue(key, val);
    m_settings->sync();
    emit preferenceChanged(key, val);
}

bool NovaPreferences::contains(const QString& key) const {
    return m_settings != nullptr && m_settings->contains(key);
}

void NovaPreferences::remove(const QString& key) {
    if (m_settings == nullptr) {
        return;
    }
    m_settings->remove(key);
    m_settings->sync();
}

void NovaPreferences::sync() {
    if (m_settings != nullptr) {
        m_settings->sync();
    }
}

}  // namespace nova::appkit
