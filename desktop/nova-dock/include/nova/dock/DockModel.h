#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QVector>

namespace nova::dock {

struct DockEntry {
    QString id;
    QString title;
    QString iconGlyph;
    QString accentHex;
    bool running = false;
    bool pinned = true;
};

/**
 * @brief Model backing the floating Nova Dock items and running indicators.
 */
class DockModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString activeAppId READ activeAppId NOTIFY activeAppChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        TitleRole,
        IconGlyphRole,
        AccentHexRole,
        RunningRole,
        PinnedRole
    };
    Q_ENUM(Roles)

    explicit DockModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString activeAppId() const noexcept;

    Q_INVOKABLE void activateItem(const QString& id);
    Q_INVOKABLE void setRunning(const QString& id, bool running);
    Q_INVOKABLE bool isRunning(const QString& id) const;

signals:
    void activeAppChanged(const QString& appId);
    void itemActivated(const QString& appId);

private:
    void populateDefaults();
    int indexOfId(const QString& id) const;

    QVector<DockEntry> m_entries;
    QString m_activeAppId{QStringLiteral("nova-finder")};
};

}  // namespace nova::dock
