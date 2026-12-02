#pragma once

#include <QObject>
#include <QString>
#include <QVariant>

class QSettings;

namespace nova::appkit {

/**
 * @brief Persistent QSettings-backed preferences store for Nova OS applications.
 */
class NovaPreferences : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString appId READ appId CONSTANT)
    Q_PROPERTY(QString storagePath READ storagePath CONSTANT)

public:
    explicit NovaPreferences(const QString& appId = QStringLiteral("novaos"),
                             QObject* parent = nullptr);
    ~NovaPreferences() override;

    QString appId() const noexcept;
    QString storagePath() const;

    Q_INVOKABLE QVariant value(const QString& key, const QVariant& defaultValue = {}) const;
    Q_INVOKABLE void setValue(const QString& key, const QVariant& val);
    Q_INVOKABLE bool contains(const QString& key) const;
    Q_INVOKABLE void remove(const QString& key);
    Q_INVOKABLE void sync();

signals:
    void preferenceChanged(const QString& key, const QVariant& value);

private:
    QString m_appId;
    QSettings* m_settings = nullptr;
};

}  // namespace nova::appkit
