#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QVector>

namespace nova::launchpad {

struct AppItem {
    QString id;
    QString name;
    QString category;
    QString iconGlyph;
    QString accentHex;
    bool implemented = false;
};

/**
 * @brief Filterable application catalog backing the Nova Launchpad overlay.
 */
class LauncherModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        CategoryRole,
        IconGlyphRole,
        AccentHexRole,
        ImplementedRole
    };
    Q_ENUM(Roles)

    explicit LauncherModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString filterText() const noexcept;
    void setFilterText(const QString& text);

    Q_INVOKABLE int totalCount() const noexcept;

signals:
    void filterTextChanged();

private:
    void populateDefaults();
    void rebuildFiltered();

    QVector<AppItem> m_allItems;
    QVector<AppItem> m_filtered;
    QString m_filterText;
};

}  // namespace nova::launchpad
