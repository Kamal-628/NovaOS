#include "nova/compositor/WaylandWindowModel.h"

#include <QWaylandCompositor>
#include <QWaylandSeat>
#include <QWaylandSurface>
#include <QWaylandXdgShell>

#include <algorithm>

namespace nova::compositor {

namespace {
constexpr int kTitleBarHeight = 38;
constexpr int kTileGap = 10;
}  // namespace

WaylandWindowModel::WaylandWindowModel(QObject* parent) : QAbstractListModel(parent) {}

void WaylandWindowModel::setCompositor(QWaylandCompositor* compositor) {
    m_compositor = compositor;
}

int WaylandWindowModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return m_windows.size();
}

QVariant WaylandWindowModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_windows.size()) {
        return {};
    }
    const WindowEntry& w = m_windows.at(index.row());
    switch (role) {
    case WindowIdRole:
        return w.windowId;
    case TitleRole:
        return w.title;
    case AppIdRole:
        return w.appId;
    case ActivatedRole:
        return w.activated;
    case MaximizedRole:
        return w.maximized;
    case FullscreenRole:
        return w.fullscreen;
    case MinimizedRole:
        return w.minimized;
    case WorkspaceIndexRole:
        return w.workspaceIndex;
    case TilingModeRole:
        return static_cast<int>(w.tilingMode);
    case XRole:
        return w.geometry.x();
    case YRole:
        return w.geometry.y();
    case WidthRole:
        return w.geometry.width();
    case HeightRole:
        return w.geometry.height();
    case ServerDecoratedRole:
        return w.serverDecorated;
    case XdgSurfaceRole:
        return QVariant::fromValue(static_cast<QObject*>(w.xdgSurface.data()));
    case AppMenuServiceRole:
        return w.appMenuService;
    case AppMenuPathRole:
        return w.appMenuPath;
    default:
        return {};
    }
}

QHash<int, QByteArray> WaylandWindowModel::roleNames() const {
    return {
        {WindowIdRole, "windowId"},
        {TitleRole, "title"},
        {AppIdRole, "appId"},
        {ActivatedRole, "activated"},
        {MaximizedRole, "maximized"},
        {FullscreenRole, "fullscreen"},
        {MinimizedRole, "minimized"},
        {WorkspaceIndexRole, "workspaceIndex"},
        {TilingModeRole, "tilingMode"},
        {XRole, "winX"},
        {YRole, "winY"},
        {WidthRole, "winWidth"},
        {HeightRole, "winHeight"},
        {ServerDecoratedRole, "serverDecorated"},
        {XdgSurfaceRole, "xdgSurface"},
        {AppMenuServiceRole, "appMenuService"},
        {AppMenuPathRole, "appMenuPath"},
    };
}

int WaylandWindowModel::count() const noexcept {
    return m_windows.size();
}

int WaylandWindowModel::activeWindowId() const noexcept {
    return m_activeWindowId;
}

QString WaylandWindowModel::activeAppTitle() const {
    const int idx = indexOfWindowId(m_activeWindowId);
    if (idx < 0) {
        return QStringLiteral("Desktop");
    }
    const WindowEntry& w = m_windows.at(idx);
    if (!w.title.isEmpty()) {
        return w.title;
    }
    return w.appId.isEmpty() ? QStringLiteral("Application") : w.appId;
}

QString WaylandWindowModel::activeAppId() const {
    const int idx = indexOfWindowId(m_activeWindowId);
    return idx >= 0 ? m_windows.at(idx).appId : QString();
}

QString WaylandWindowModel::activeAppMenuService() const {
    const int idx = indexOfWindowId(m_activeWindowId);
    return idx >= 0 ? m_windows.at(idx).appMenuService : QString();
}

QString WaylandWindowModel::activeAppMenuPath() const {
    const int idx = indexOfWindowId(m_activeWindowId);
    return idx >= 0 ? m_windows.at(idx).appMenuPath : QString();
}

int WaylandWindowModel::currentWorkspace() const noexcept {
    return m_currentWorkspace;
}

int WaylandWindowModel::workspaceCount() const noexcept {
    return m_workspaceCount;
}

bool WaylandWindowModel::anyWindowFullscreen() const {
    for (const WindowEntry& w : m_windows) {
        if (w.fullscreen && !w.minimized && w.workspaceIndex == m_currentWorkspace) {
            return true;
        }
    }
    return false;
}

int WaylandWindowModel::indexOfWindowId(int windowId) const {
    for (int i = 0; i < m_windows.size(); ++i) {
        if (m_windows.at(i).windowId == windowId) {
            return i;
        }
    }
    return -1;
}

int WaylandWindowModel::indexOfToplevel(const QWaylandXdgToplevel* toplevel) const {
    for (int i = 0; i < m_windows.size(); ++i) {
        if (m_windows.at(i).toplevel.data() == toplevel) {
            return i;
        }
    }
    return -1;
}

void WaylandWindowModel::notifyEntryChanged(int row, const QVector<int>& roles) {
    if (row < 0 || row >= m_windows.size()) {
        return;
    }
    const QModelIndex idx = index(row);
    emit dataChanged(idx, idx, roles);
}

int WaylandWindowModel::addToplevelWindow(QWaylandXdgToplevel* toplevel,
                                          QWaylandXdgSurface* xdgSurface,
                                          const QRect& workArea) {
    if (toplevel == nullptr || xdgSurface == nullptr) {
        return -1;
    }

    const int row = m_windows.size();
    const int id = m_nextWindowId++;
    const int offset = (row % 5) * 28;
    const int w = std::min(880, std::max(480, workArea.width() - 120));
    const int h = std::min(560, std::max(360, workArea.height() - 100));
    const int x = workArea.x() + 48 + offset;
    const int y = workArea.y() + 24 + offset;

    WindowEntry entry;
    entry.windowId = id;
    entry.title = toplevel->title().isEmpty() ? QStringLiteral("Wayland Window") : toplevel->title();
    entry.appId = toplevel->appId();
    entry.workspaceIndex = m_currentWorkspace;
    entry.geometry = QRect(x, y, w, h);
    entry.savedGeometry = entry.geometry;
    entry.serverDecorated = (toplevel->decorationMode() != QWaylandXdgToplevel::ClientSideDecoration);
    entry.xdgSurface = xdgSurface;
    entry.toplevel = toplevel;

    beginInsertRows(QModelIndex(), row, row);
    m_windows.push_back(entry);
    endInsertRows();
    emit countChanged();

    connect(toplevel, &QWaylandXdgToplevel::titleChanged, this, [this, toplevel]() {
        const int idx = indexOfToplevel(toplevel);
        if (idx >= 0) {
            m_windows[idx].title = toplevel->title().isEmpty() ? QStringLiteral("Wayland Window") : toplevel->title();
            notifyEntryChanged(idx, {TitleRole});
            if (m_windows[idx].windowId == m_activeWindowId) {
                emit activeWindowChanged();
            }
        }
    });

    connect(toplevel, &QWaylandXdgToplevel::appIdChanged, this, [this, toplevel]() {
        const int idx = indexOfToplevel(toplevel);
        if (idx >= 0) {
            m_windows[idx].appId = toplevel->appId();
            notifyEntryChanged(idx, {AppIdRole});
            if (m_windows[idx].windowId == m_activeWindowId) {
                emit activeWindowChanged();
            }
        }
    });

    connect(toplevel, &QWaylandXdgToplevel::decorationModeChanged, this, [this, toplevel]() {
        const int idx = indexOfToplevel(toplevel);
        if (idx >= 0) {
            m_windows[idx].serverDecorated =
                (toplevel->decorationMode() != QWaylandXdgToplevel::ClientSideDecoration);
            notifyEntryChanged(idx, {ServerDecoratedRole});
        }
    });

    connect(toplevel, &QWaylandXdgToplevel::setMinimized, this, [this, id]() {
        setMinimized(id, true);
    });

    connect(toplevel, &QWaylandXdgToplevel::setMaximized, this, [this, id, workArea]() {
        tileWindow(id, TileMaximized, workArea);
    });

    connect(toplevel, &QWaylandXdgToplevel::unsetMaximized, this, [this, id, workArea]() {
        tileWindow(id, TileNone, workArea);
    });

    connect(toplevel, &QWaylandXdgToplevel::setFullscreen, this, [this, id, workArea](QWaylandOutput*) {
        toggleFullscreen(id, workArea);
    });

    connect(toplevel, &QWaylandXdgToplevel::unsetFullscreen, this, [this, id, workArea]() {
        const int idx = indexOfWindowId(id);
        if (idx >= 0 && m_windows.at(idx).fullscreen) {
            toggleFullscreen(id, workArea);
        }
    });

    connect(toplevel, &QObject::destroyed, this, [this, id]() {
        removeWindowById(id);
    });
    connect(xdgSurface, &QObject::destroyed, this, [this, id]() {
        removeWindowById(id);
    });
    if (xdgSurface->surface() != nullptr) {
        connect(xdgSurface->surface(), &QWaylandSurface::surfaceDestroyed, this, [this, id]() {
            removeWindowById(id);
        });
    }

    toplevel->sendConfigure(QSize(w, std::max(240, h - kTitleBarHeight)),
                            QList<QWaylandXdgToplevel::State>{QWaylandXdgToplevel::ActivatedState});
    activateWindow(id);
    return id;
}

void WaylandWindowModel::removeToplevelWindow(QWaylandXdgToplevel* toplevel) {
    const int idx = indexOfToplevel(toplevel);
    if (idx < 0) {
        return;
    }
    removeWindowById(m_windows.at(idx).windowId);
}

void WaylandWindowModel::removeWindowById(int windowId) {
    const int idx = indexOfWindowId(windowId);
    if (idx < 0) {
        return;
    }

    beginRemoveRows(QModelIndex(), idx, idx);
    m_windows.removeAt(idx);
    endRemoveRows();
    emit countChanged();

    if (m_activeWindowId == windowId) {
        m_activeWindowId = -1;
        for (int i = m_windows.size() - 1; i >= 0; --i) {
            if (!m_windows.at(i).minimized && m_windows.at(i).workspaceIndex == m_currentWorkspace) {
                activateWindow(m_windows.at(i).windowId);
                return;
            }
        }
        emit activeWindowChanged();
    }
    emit windowStateChanged();
}

void WaylandWindowModel::updateAppMenuAddress(QWaylandSurface* surface,
                                              const QString& serviceName,
                                              const QString& objectPath) {
    if (surface == nullptr) {
        return;
    }
    for (int i = 0; i < m_windows.size(); ++i) {
        if (!m_windows.at(i).xdgSurface.isNull() && m_windows.at(i).xdgSurface->surface() == surface) {
            m_windows[i].appMenuService = serviceName;
            m_windows[i].appMenuPath = objectPath;
            notifyEntryChanged(i, {AppMenuServiceRole, AppMenuPathRole});
            if (m_windows[i].windowId == m_activeWindowId) {
                emit activeWindowChanged();
            }
            return;
        }
    }
}

void WaylandWindowModel::activateWindow(int windowId) {
    const int targetIdx = indexOfWindowId(windowId);
    if (targetIdx < 0) {
        return;
    }

    if (m_windows.at(targetIdx).workspaceIndex != m_currentWorkspace) {
        switchWorkspace(m_windows.at(targetIdx).workspaceIndex);
    }
    if (m_windows.at(targetIdx).minimized) {
        setMinimized(windowId, false);
    }

    for (int i = 0; i < m_windows.size(); ++i) {
        const bool shouldActivate = (m_windows.at(i).windowId == windowId);
        if (m_windows.at(i).activated != shouldActivate) {
            m_windows[i].activated = shouldActivate;
            notifyEntryChanged(i, {ActivatedRole});
        }
    }

    m_activeWindowId = windowId;
    const WindowEntry& target = m_windows.at(targetIdx);
    if (!m_compositor.isNull() && m_compositor->defaultSeat() != nullptr &&
        !target.xdgSurface.isNull() && target.xdgSurface->surface() != nullptr) {
        m_compositor->defaultSeat()->setKeyboardFocus(target.xdgSurface->surface());
    }
    emit activeWindowChanged();
}

void WaylandWindowModel::activateNextWindow() {
    if (m_windows.isEmpty()) {
        return;
    }
    int currentIdx = indexOfWindowId(m_activeWindowId);
    for (int step = 1; step <= m_windows.size(); ++step) {
        const int nextIdx = (currentIdx + step) % m_windows.size();
        if (!m_windows.at(nextIdx).minimized) {
            activateWindow(m_windows.at(nextIdx).windowId);
            return;
        }
    }
}

void WaylandWindowModel::activatePreviousWindow() {
    if (m_windows.isEmpty()) {
        return;
    }
    int currentIdx = std::max(0, indexOfWindowId(m_activeWindowId));
    for (int step = 1; step <= m_windows.size(); ++step) {
        const int prevIdx = (currentIdx - step + m_windows.size()) % m_windows.size();
        if (!m_windows.at(prevIdx).minimized) {
            activateWindow(m_windows.at(prevIdx).windowId);
            return;
        }
    }
}

void WaylandWindowModel::closeWindow(int windowId) {
    const int idx = indexOfWindowId(windowId);
    if (idx < 0) {
        return;
    }
    if (!m_windows.at(idx).toplevel.isNull()) {
        m_windows.at(idx).toplevel->sendClose();
    } else {
        beginRemoveRows(QModelIndex(), idx, idx);
        m_windows.removeAt(idx);
        endRemoveRows();
        emit countChanged();
    }
}

void WaylandWindowModel::toggleMinimize(int windowId) {
    const int idx = indexOfWindowId(windowId);
    if (idx < 0) {
        return;
    }
    setMinimized(windowId, !m_windows.at(idx).minimized);
}

void WaylandWindowModel::setMinimized(int windowId, bool minimized) {
    const int idx = indexOfWindowId(windowId);
    if (idx < 0 || m_windows.at(idx).minimized == minimized) {
        return;
    }
    m_windows[idx].minimized = minimized;
    if (minimized && m_activeWindowId == windowId) {
        m_windows[idx].activated = false;
        m_activeWindowId = -1;
        emit activeWindowChanged();
    }
    notifyEntryChanged(idx, {MinimizedRole, ActivatedRole});
    emit windowStateChanged();
}

QRect WaylandWindowModel::computeTiledGeometry(const QRect& workArea, TilingMode mode) {
    switch (mode) {
    case TileLeftHalf:
        return QRect(workArea.x() + kTileGap,
                     workArea.y() + kTileGap,
                     std::max(320, (workArea.width() - kTileGap * 3) / 2),
                     std::max(240, workArea.height() - kTileGap * 2));
    case TileRightHalf: {
        const int halfW = std::max(320, (workArea.width() - kTileGap * 3) / 2);
        return QRect(workArea.x() + kTileGap * 2 + halfW,
                     workArea.y() + kTileGap,
                     halfW,
                     std::max(240, workArea.height() - kTileGap * 2));
    }
    case TileMaximized:
        return QRect(workArea.x() + 6,
                     workArea.y() + 6,
                     std::max(400, workArea.width() - 12),
                     std::max(300, workArea.height() - 12));
    case TileCentered: {
        const int cw = std::min(920, std::max(420, workArea.width() - 140));
        const int ch = std::min(620, std::max(320, workArea.height() - 80));
        return QRect(workArea.x() + (workArea.width() - cw) / 2,
                     workArea.y() + (workArea.height() - ch) / 2,
                     cw,
                     ch);
    }
    case TileNone:
    default:
        return workArea;
    }
}

void WaylandWindowModel::tileWindow(int windowId, int modeInt, const QRect& workArea) {
    const int idx = indexOfWindowId(windowId);
    if (idx < 0) {
        return;
    }
    const auto mode = static_cast<TilingMode>(modeInt);
    WindowEntry& entry = m_windows[idx];

    if (entry.tilingMode == TileNone && mode != TileNone) {
        entry.savedGeometry = entry.geometry;
    }

    entry.tilingMode = mode;
    entry.maximized = (mode == TileMaximized);
    entry.fullscreen = false;
    entry.geometry = (mode == TileNone) ? entry.savedGeometry : computeTiledGeometry(workArea, mode);

    if (!entry.toplevel.isNull()) {
        const int chromeH = entry.serverDecorated ? kTitleBarHeight : 0;
        const QSize clientSize(entry.geometry.width(), std::max(200, entry.geometry.height() - chromeH));
        if (entry.maximized) {
            entry.toplevel->sendMaximized(clientSize);
        } else {
            entry.toplevel->sendUnmaximized(clientSize);
        }
    }

    notifyEntryChanged(idx, {TilingModeRole, MaximizedRole, FullscreenRole, XRole, YRole, WidthRole, HeightRole});
    emit windowStateChanged();
}

void WaylandWindowModel::toggleMaximize(int windowId, const QRect& workArea) {
    const int idx = indexOfWindowId(windowId);
    if (idx < 0) {
        return;
    }
    const bool currentlyMax = m_windows.at(idx).maximized;
    tileWindow(windowId, currentlyMax ? TileNone : TileMaximized, workArea);
}

void WaylandWindowModel::toggleFullscreen(int windowId, const QRect& fullOutputRect) {
    const int idx = indexOfWindowId(windowId);
    if (idx < 0) {
        return;
    }
    WindowEntry& entry = m_windows[idx];
    const bool nextFs = !entry.fullscreen;
    if (nextFs) {
        if (entry.tilingMode == TileNone && !entry.maximized) {
            entry.savedGeometry = entry.geometry;
        }
        entry.fullscreen = true;
        entry.maximized = false;
        entry.geometry = fullOutputRect;
        if (!entry.toplevel.isNull()) {
            entry.toplevel->sendFullscreen(fullOutputRect.size());
        }
    } else {
        entry.fullscreen = false;
        entry.tilingMode = TileNone;
        entry.geometry = entry.savedGeometry;
        if (!entry.toplevel.isNull()) {
            const int chromeH = entry.serverDecorated ? kTitleBarHeight : 0;
            entry.toplevel->sendUnmaximized(
                QSize(entry.geometry.width(), std::max(200, entry.geometry.height() - chromeH)));
        }
    }
    notifyEntryChanged(idx, {FullscreenRole, MaximizedRole, TilingModeRole, XRole, YRole, WidthRole, HeightRole});
    emit windowStateChanged();
}

void WaylandWindowModel::setWindowGeometry(int windowId, const QRect& geometry) {
    const int idx = indexOfWindowId(windowId);
    if (idx < 0) {
        return;
    }
    WindowEntry& entry = m_windows[idx];
    entry.geometry = geometry;
    entry.tilingMode = TileNone;
    entry.maximized = false;
    if (!entry.toplevel.isNull()) {
        const int chromeH = entry.serverDecorated ? kTitleBarHeight : 0;
        entry.toplevel->sendConfigure(QSize(geometry.width(), std::max(200, geometry.height() - chromeH)),
                                      QList<QWaylandXdgToplevel::State>{QWaylandXdgToplevel::ActivatedState});
    }
    notifyEntryChanged(idx, {XRole, YRole, WidthRole, HeightRole, TilingModeRole, MaximizedRole});
}

void WaylandWindowModel::switchWorkspace(int workspaceIndex) {
    const int clamped = std::clamp(workspaceIndex, 0, m_workspaceCount - 1);
    if (m_currentWorkspace == clamped) {
        return;
    }
    m_currentWorkspace = clamped;
    emit currentWorkspaceChanged();
    emit windowStateChanged();
}

int WaylandWindowModel::addWorkspace() {
    if (m_workspaceCount < 8) {
        ++m_workspaceCount;
        emit workspaceCountChanged();
    }
    return m_workspaceCount - 1;
}

void WaylandWindowModel::moveWindowToWorkspace(int windowId, int workspaceIndex) {
    const int idx = indexOfWindowId(windowId);
    if (idx < 0) {
        return;
    }
    const int clamped = std::clamp(workspaceIndex, 0, m_workspaceCount - 1);
    if (m_windows.at(idx).workspaceIndex == clamped) {
        return;
    }
    m_windows[idx].workspaceIndex = clamped;
    notifyEntryChanged(idx, {WorkspaceIndexRole});
    emit windowStateChanged();
}

int WaylandWindowModel::windowCountInWorkspace(int workspaceIndex) const {
    int n = 0;
    for (const WindowEntry& w : m_windows) {
        if (w.workspaceIndex == workspaceIndex) {
            ++n;
        }
    }
    return n;
}

bool WaylandWindowModel::isAppRunning(const QString& appId) const {
    for (const WindowEntry& w : m_windows) {
        if (w.appId.compare(appId, Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

void WaylandWindowModel::activateOrFocusApp(const QString& appId) {
    for (const WindowEntry& w : m_windows) {
        if (w.appId.compare(appId, Qt::CaseInsensitive) == 0) {
            activateWindow(w.windowId);
            return;
        }
    }
}

}  // namespace nova::compositor
