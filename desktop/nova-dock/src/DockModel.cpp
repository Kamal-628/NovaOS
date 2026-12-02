#include "nova/dock/DockModel.h"

namespace nova::dock {

DockModel::DockModel(QObject* parent) : QAbstractListModel(parent) {
    populateDefaults();
}

void DockModel::populateDefaults() {
    m_entries = {
        {QStringLiteral("nova-finder"), QStringLiteral("Files"), QStringLiteral("F"), QStringLiteral("#38BDF8"), true, true},
        {QStringLiteral("nova-launchpad"), QStringLiteral("Launchpad"), QStringLiteral("L"), QStringLiteral("#818CF8"), false, true},
        {QStringLiteral("nova-browser"), QStringLiteral("Browser"), QStringLiteral("B"), QStringLiteral("#0EA5E9"), false, true},
        {QStringLiteral("nova-terminal"), QStringLiteral("Terminal"), QStringLiteral(">_"), QStringLiteral("#334155"), false, true},
        {QStringLiteral("nova-notes"), QStringLiteral("Notes"), QStringLiteral("N"), QStringLiteral("#F59E0B"), false, true},
        {QStringLiteral("nova-settings"), QStringLiteral("Settings"), QStringLiteral("S"), QStringLiteral("#64748B"), false, true},
    };
}

int DockModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return m_entries.size();
}

QVariant DockModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size()) {
        return {};
    }
    const DockEntry& item = m_entries.at(index.row());
    switch (role) {
    case IdRole:
        return item.id;
    case TitleRole:
        return item.title;
    case IconGlyphRole:
        return item.iconGlyph;
    case AccentHexRole:
        return item.accentHex;
    case RunningRole:
        return item.running;
    case PinnedRole:
        return item.pinned;
    default:
        return {};
    }
}

QHash<int, QByteArray> DockModel::roleNames() const {
    return {
        {IdRole, "appId"},
        {TitleRole, "title"},
        {IconGlyphRole, "iconGlyph"},
        {AccentHexRole, "accentHex"},
        {RunningRole, "running"},
        {PinnedRole, "pinned"},
    };
}

QString DockModel::activeAppId() const noexcept {
    return m_activeAppId;
}

int DockModel::indexOfId(const QString& id) const {
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).id == id) {
            return i;
        }
    }
    return -1;
}

void DockModel::activateItem(const QString& id) {
    const int idx = indexOfId(id);
    if (idx < 0) {
        return;
    }
    if (id != QStringLiteral("nova-launchpad")) {
        setRunning(id, true);
        if (m_activeAppId != id) {
            m_activeAppId = id;
            emit activeAppChanged(m_activeAppId);
        }
    }
    emit itemActivated(id);
}

void DockModel::setRunning(const QString& id, bool running) {
    const int idx = indexOfId(id);
    if (idx < 0 || m_entries[idx].running == running) {
        return;
    }
    m_entries[idx].running = running;
    const QModelIndex modelIdx = index(idx);
    emit dataChanged(modelIdx, modelIdx, {RunningRole});
}

bool DockModel::isRunning(const QString& id) const {
    const int idx = indexOfId(id);
    return idx >= 0 && m_entries.at(idx).running;
}

}  // namespace nova::dock
