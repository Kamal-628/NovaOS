#pragma once

#include <QAbstractListModel>
#include <QString>
#include <QStringList>
#include <QVector>

namespace nova::launchpad {

struct AppItem {
    QString id;
    QString name;
    QString category;
    QString iconGlyph;
    QString iconSource;
    QString accentHex;
    QString execProgram;
    QStringList execArgs;
    bool implemented = false;
};

/**
 * @brief Filterable application catalog backing the Nova Launchpad overlay.
 */
class LauncherModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged)
    Q_PROPERTY(QString activeCategory READ activeCategory WRITE setActiveCategory NOTIFY activeCategoryChanged)
    Q_PROPERTY(QStringList categories READ categories NOTIFY categoriesChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        NameRole,
        CategoryRole,
        IconGlyphRole,
        IconSourceRole,
        AccentHexRole,
        ExecProgramRole,
        ExecArgsRole,
        ImplementedRole
    };
    Q_ENUM(Roles)

    explicit LauncherModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString filterText() const noexcept;
    void setFilterText(const QString& text);

    QString activeCategory() const noexcept;
    void setActiveCategory(const QString& category);

    QStringList categories() const;

    Q_INVOKABLE int totalCount() const noexcept;
    Q_INVOKABLE void loadSystemApplications(const QStringList& extraSearchDirs = {});
    Q_INVOKABLE QVariantMap appInfo(const QString& appId) const;

signals:
    void filterTextChanged();
    void activeCategoryChanged();
    void categoriesChanged();

private:
    void populateDefaults();
    void rebuildFiltered();

    QVector<AppItem> m_allItems;
    QVector<AppItem> m_filtered;
    QString m_filterText;
    QString m_activeCategory{QStringLiteral("All")};
};

}  // namespace nova::launchpad
