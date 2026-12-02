#include "nova/compositor/DisplayModel.h"

#include <QGuiApplication>

namespace nova::compositor {

DisplayModel::DisplayModel(QObject* parent) : QAbstractListModel(parent) {
    if (qGuiApp != nullptr) {
        connect(qGuiApp, &QGuiApplication::screenAdded, this, [this](QScreen* screen) {
            hookScreenSignals(screen);
            refresh();
        });
        connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen*) {
            refresh();
        });
        connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, [this](QScreen*) {
            refresh();
        });
        for (QScreen* screen : qGuiApp->screens()) {
            hookScreenSignals(screen);
        }
    }
    refresh();
}

void DisplayModel::hookScreenSignals(QScreen* screen) {
    if (screen == nullptr) {
        return;
    }
    connect(screen, &QScreen::geometryChanged, this, &DisplayModel::refresh, Qt::UniqueConnection);
    connect(screen, &QScreen::logicalDotsPerInchChanged, this, &DisplayModel::refresh, Qt::UniqueConnection);
    connect(screen, &QScreen::refreshRateChanged, this, &DisplayModel::refresh, Qt::UniqueConnection);
}

void DisplayModel::refresh() {
    beginResetModel();
    m_displays.clear();

    if (qGuiApp != nullptr) {
        QScreen* primary = qGuiApp->primaryScreen();
        for (QScreen* screen : qGuiApp->screens()) {
            if (screen == nullptr) {
                continue;
            }
            DisplayEntry entry;
            entry.name = screen->name().isEmpty() ? QStringLiteral("Display") : screen->name();
            entry.manufacturer = screen->manufacturer();
            entry.geometry = screen->geometry();
            entry.scaleFactor = screen->devicePixelRatio();
            entry.refreshRateHz = screen->refreshRate() > 0.0 ? screen->refreshRate() : 60.0;
            entry.primary = (screen == primary);
            m_displays.push_back(entry);
        }
    }

    if (m_displays.isEmpty()) {
        m_displays.push_back({QStringLiteral("Virtual-1"), QStringLiteral("Nova"), QRect(0, 0, 1280, 800), 1.0, 60.0, true});
    }

    endResetModel();
    emit displaysChanged();
}

int DisplayModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return m_displays.size();
}

QVariant DisplayModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_displays.size()) {
        return {};
    }
    const DisplayEntry& d = m_displays.at(index.row());
    switch (role) {
    case NameRole:
        return d.name;
    case ManufacturerRole:
        return d.manufacturer;
    case GeometryRole:
        return d.geometry;
    case ResolutionTextRole:
        return QStringLiteral("%1×%2 @ %3×")
            .arg(d.geometry.width())
            .arg(d.geometry.height())
            .arg(QString::number(d.scaleFactor, 'g', 3));
    case ScaleFactorRole:
        return d.scaleFactor;
    case RefreshRateRole:
        return d.refreshRateHz;
    case PrimaryRole:
        return d.primary;
    default:
        return {};
    }
}

QHash<int, QByteArray> DisplayModel::roleNames() const {
    return {
        {NameRole, "displayName"},
        {ManufacturerRole, "manufacturer"},
        {GeometryRole, "geometry"},
        {ResolutionTextRole, "resolutionText"},
        {ScaleFactorRole, "scaleFactor"},
        {RefreshRateRole, "refreshRateHz"},
        {PrimaryRole, "primary"},
    };
}

int DisplayModel::count() const noexcept {
    return m_displays.size();
}

QString DisplayModel::summaryText() const {
    if (m_displays.isEmpty()) {
        return QStringLiteral("No displays");
    }
    const DisplayEntry& primary = m_displays.first();
    if (m_displays.size() == 1) {
        return QStringLiteral("%1 (%2×%3 @ %4×)")
            .arg(primary.name)
            .arg(primary.geometry.width())
            .arg(primary.geometry.height())
            .arg(QString::number(primary.scaleFactor, 'g', 3));
    }
    return QStringLiteral("%1 displays · Primary %2×%3")
        .arg(m_displays.size())
        .arg(primary.geometry.width())
        .arg(primary.geometry.height());
}

}  // namespace nova::compositor
