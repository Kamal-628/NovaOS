#pragma once

#include <QAbstractListModel>
#include <QRect>
#include <QScreen>
#include <QString>
#include <QVector>

namespace nova::compositor {

struct DisplayEntry {
    QString name;
    QString manufacturer;
    QRect geometry;
    qreal scaleFactor = 1.0;
    qreal refreshRateHz = 60.0;
    bool primary = false;
};

/**
 * @brief Live multi-monitor display model backed by QGuiApplication::screens().
 */
class DisplayModel : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int count READ count NOTIFY displaysChanged)
    Q_PROPERTY(QString summaryText READ summaryText NOTIFY displaysChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        ManufacturerRole,
        GeometryRole,
        ResolutionTextRole,
        ScaleFactorRole,
        RefreshRateRole,
        PrimaryRole
    };
    Q_ENUM(Roles)

    explicit DisplayModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const noexcept;
    QString summaryText() const;

    Q_INVOKABLE void refresh();

signals:
    void displaysChanged();

private:
    void hookScreenSignals(QScreen* screen);

    QVector<DisplayEntry> m_displays;
};

}  // namespace nova::compositor
