#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVector>

namespace nova::compositor {
class WaylandWindowModel;
}

namespace nova::dock {

struct DockEntry {
    QString id;
    QString title;
    QString iconGlyph;
    QString iconSource;
    QString accentHex;
    QString execProgram;
    QStringList execArgs;
    bool running = false;
    bool pinned = true;
    int openWindows = 0;
};

/**
 * @brief Model backing the floating Nova Dock items, SVG icons, and live Wayland running indicators.
 */
class DockModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString activeAppId READ activeAppId NOTIFY activeAppChanged)

public:
    enum Roles {
        IdRole = Qt::UserRole + 1,
        TitleRole,
        IconGlyphRole,
        IconSourceRole,
        AccentHexRole,
        RunningRole,
        PinnedRole,
        OpenWindowsRole,
        ExecProgramRole
    };
    Q_ENUM(Roles)

    explicit DockModel(QObject* parent = nullptr);

    void bindWindowModel(nova::compositor::WaylandWindowModel* windowModel);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString activeAppId() const noexcept;

    Q_INVOKABLE void activateItem(const QString& id);
    Q_INVOKABLE void setRunning(const QString& id, bool running);
    Q_INVOKABLE bool isRunning(const QString& id) const;
    Q_INVOKABLE void togglePinned(const QString& id);
    Q_INVOKABLE bool isPinned(const QString& id) const;
    Q_INVOKABLE void syncFromWindowModel();

signals:
    void activeAppChanged(const QString& appId);
    void itemActivated(const QString& appId);

private:
    void populateDefaults();
    int indexOfId(const QString& id) const;

    QVector<DockEntry> m_entries;
    QString m_activeAppId{QStringLiteral("nova-settings")};
    QPointer<nova::compositor::WaylandWindowModel> m_windowModel;
};

}  // namespace nova::dock
