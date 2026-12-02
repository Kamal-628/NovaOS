#pragma once

#include <QAbstractListModel>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QVector>

class QWaylandCompositor;
class QWaylandSurface;
class QWaylandXdgSurface;
class QWaylandXdgToplevel;

namespace nova::compositor {

/**
 * @brief Tracks live Wayland top-level windows, workspaces, tiling, and activation.
 */
class WaylandWindowModel : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int activeWindowId READ activeWindowId NOTIFY activeWindowChanged)
    Q_PROPERTY(QString activeAppTitle READ activeAppTitle NOTIFY activeWindowChanged)
    Q_PROPERTY(QString activeAppId READ activeAppId NOTIFY activeWindowChanged)
    Q_PROPERTY(QString activeAppMenuService READ activeAppMenuService NOTIFY activeWindowChanged)
    Q_PROPERTY(QString activeAppMenuPath READ activeAppMenuPath NOTIFY activeWindowChanged)
    Q_PROPERTY(int currentWorkspace READ currentWorkspace WRITE switchWorkspace NOTIFY currentWorkspaceChanged)
    Q_PROPERTY(int workspaceCount READ workspaceCount NOTIFY workspaceCountChanged)
    Q_PROPERTY(bool anyWindowFullscreen READ anyWindowFullscreen NOTIFY windowStateChanged)

public:
    enum TilingMode {
        TileNone = 0,
        TileLeftHalf = 1,
        TileRightHalf = 2,
        TileMaximized = 3,
        TileCentered = 4
    };
    Q_ENUM(TilingMode)

    enum Roles {
        WindowIdRole = Qt::UserRole + 1,
        TitleRole,
        AppIdRole,
        ActivatedRole,
        MaximizedRole,
        FullscreenRole,
        MinimizedRole,
        WorkspaceIndexRole,
        TilingModeRole,
        XRole,
        YRole,
        WidthRole,
        HeightRole,
        ServerDecoratedRole,
        XdgSurfaceRole,
        AppMenuServiceRole,
        AppMenuPathRole
    };
    Q_ENUM(Roles)

    struct WindowEntry {
        int windowId = 0;
        QString title;
        QString appId;
        bool activated = false;
        bool maximized = false;
        bool fullscreen = false;
        bool minimized = false;
        int workspaceIndex = 0;
        TilingMode tilingMode = TileNone;
        QRect geometry{140, 84, 860, 560};
        QRect savedGeometry{140, 84, 860, 560};
        bool serverDecorated = true;
        QString appMenuService;
        QString appMenuPath;
        QPointer<QWaylandXdgSurface> xdgSurface;
        QPointer<QWaylandXdgToplevel> toplevel;
    };

    explicit WaylandWindowModel(QObject* parent = nullptr);

    void setCompositor(QWaylandCompositor* compositor);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const noexcept;
    int activeWindowId() const noexcept;
    QString activeAppTitle() const;
    QString activeAppId() const;
    QString activeAppMenuService() const;
    QString activeAppMenuPath() const;

    int currentWorkspace() const noexcept;
    int workspaceCount() const noexcept;
    bool anyWindowFullscreen() const;

    int addToplevelWindow(QWaylandXdgToplevel* toplevel,
                          QWaylandXdgSurface* xdgSurface,
                          const QRect& workArea);
    void removeToplevelWindow(QWaylandXdgToplevel* toplevel);
    void removeWindowById(int windowId);
    void updateAppMenuAddress(QWaylandSurface* surface,
                              const QString& serviceName,
                              const QString& objectPath);

    Q_INVOKABLE void activateWindow(int windowId);
    Q_INVOKABLE void activateNextWindow();
    Q_INVOKABLE void activatePreviousWindow();
    Q_INVOKABLE void closeWindow(int windowId);
    Q_INVOKABLE void toggleMinimize(int windowId);
    Q_INVOKABLE void setMinimized(int windowId, bool minimized);
    Q_INVOKABLE void toggleMaximize(int windowId, const QRect& workArea);
    Q_INVOKABLE void toggleFullscreen(int windowId, const QRect& fullOutputRect);
    Q_INVOKABLE void tileWindow(int windowId, int mode, const QRect& workArea);
    Q_INVOKABLE void setWindowGeometry(int windowId, const QRect& geometry);
    Q_INVOKABLE void switchWorkspace(int workspaceIndex);
    Q_INVOKABLE int addWorkspace();
    Q_INVOKABLE void moveWindowToWorkspace(int windowId, int workspaceIndex);
    Q_INVOKABLE int windowCountInWorkspace(int workspaceIndex) const;
    Q_INVOKABLE bool isAppRunning(const QString& appId) const;
    Q_INVOKABLE void activateOrFocusApp(const QString& appId);

    static QRect computeTiledGeometry(const QRect& workArea, TilingMode mode);

signals:
    void countChanged();
    void activeWindowChanged();
    void currentWorkspaceChanged();
    void workspaceCountChanged();
    void windowStateChanged();

private:
    int indexOfWindowId(int windowId) const;
    int indexOfToplevel(const QWaylandXdgToplevel* toplevel) const;
    void notifyEntryChanged(int row, const QVector<int>& roles);

    QPointer<QWaylandCompositor> m_compositor;
    QVector<WindowEntry> m_windows;
    int m_nextWindowId = 1;
    int m_activeWindowId = -1;
    int m_currentWorkspace = 0;
    int m_workspaceCount = 4;
};

}  // namespace nova::compositor
