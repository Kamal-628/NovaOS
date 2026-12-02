#include "nova/dock/DockModel.h"

#include "nova/compositor/WaylandWindowModel.h"

#include <QHash>

namespace nova::dock {

DockModel::DockModel(QObject* parent) : QAbstractListModel(parent) {
    populateDefaults();
}

void DockModel::populateDefaults() {
    m_entries = {
        {QStringLiteral("nova-finder"), QStringLiteral("Files"), QStringLiteral("F"),
         QStringLiteral("qrc:/nova/branding/icons/app-files.svg"), QStringLiteral("#38BDF8"),
         QStringLiteral("nova-finder"), {}, false, true, 0},
        {QStringLiteral("nova-launchpad"), QStringLiteral("Launchpad"), QStringLiteral("L"),
         QStringLiteral("qrc:/nova/branding/icons/app-launchpad.svg"), QStringLiteral("#818CF8"),
         QString(), {}, false, true, 0},
        {QStringLiteral("nova-terminal"), QStringLiteral("Terminal"), QStringLiteral(">_"),
         QStringLiteral("qrc:/nova/branding/icons/app-terminal.svg"), QStringLiteral("#334155"),
         QStringLiteral("nova-terminal"), {}, false, true, 0},
        {QStringLiteral("nova-preview"), QStringLiteral("Preview"), QStringLiteral("Q"),
         QStringLiteral("qrc:/nova/branding/icons/app-preview.svg"), QStringLiteral("#8B5CF6"),
         QStringLiteral("nova-preview"), {}, false, true, 0},
        {QStringLiteral("nova-browser"), QStringLiteral("Browser"), QStringLiteral("B"),
         QStringLiteral("qrc:/nova/branding/icons/app-browser.svg"), QStringLiteral("#0EA5E9"),
         QString(), {}, false, true, 0},
        {QStringLiteral("nova-settings"), QStringLiteral("Settings"), QStringLiteral("S"),
         QStringLiteral("qrc:/nova/branding/icons/app-settings.svg"), QStringLiteral("#64748B"),
         QStringLiteral("nova-settings"), {}, false, true, 0},
    };
}

void DockModel::bindWindowModel(nova::compositor::WaylandWindowModel* windowModel) {
    m_windowModel = windowModel;
    if (m_windowModel.isNull()) {
        return;
    }
    connect(m_windowModel, &nova::compositor::WaylandWindowModel::countChanged,
            this, &DockModel::syncFromWindowModel);
    connect(m_windowModel, &nova::compositor::WaylandWindowModel::windowStateChanged,
            this, &DockModel::syncFromWindowModel);
    connect(m_windowModel, &nova::compositor::WaylandWindowModel::activeWindowChanged,
            this, &DockModel::syncFromWindowModel);
    syncFromWindowModel();
}

void DockModel::syncFromWindowModel() {
    if (m_windowModel.isNull()) {
        return;
    }

    QHash<QString, int> counts;
    QHash<QString, QString> titles;
    for (int row = 0; row < m_windowModel->rowCount(); ++row) {
        const QModelIndex idx = m_windowModel->index(row);
        const QString appId = m_windowModel->data(idx, nova::compositor::WaylandWindowModel::AppIdRole).toString();
        const QString title = m_windowModel->data(idx, nova::compositor::WaylandWindowModel::TitleRole).toString();
        const QString key = appId.isEmpty() ? title : appId;
        if (!key.isEmpty()) {
            counts[key] += 1;
            titles[key] = title;
        }
    }

    for (int i = 0; i < m_entries.size(); ++i) {
        DockEntry& entry = m_entries[i];
        int matchCount = counts.value(entry.id, 0);
        if (matchCount == 0 && !entry.execProgram.isEmpty()) {
            matchCount = counts.value(entry.execProgram, 0);
        }
        const bool nowRunning = matchCount > 0;
        if (entry.running != nowRunning || entry.openWindows != matchCount) {
            entry.running = nowRunning;
            entry.openWindows = matchCount;
            const QModelIndex modelIdx = index(i);
            emit dataChanged(modelIdx, modelIdx, {RunningRole, OpenWindowsRole});
        }
    }

    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        if (indexOfId(it.key()) < 0) {
            const int row = m_entries.size();
            beginInsertRows(QModelIndex(), row, row);
            DockEntry dynamicEntry;
            dynamicEntry.id = it.key();
            dynamicEntry.title = titles.value(it.key(), it.key());
            dynamicEntry.iconGlyph = dynamicEntry.title.left(2).toUpper();
            dynamicEntry.accentHex = QStringLiteral("#4F46E5");
            dynamicEntry.running = true;
            dynamicEntry.pinned = false;
            dynamicEntry.openWindows = it.value();
            m_entries.push_back(dynamicEntry);
            endInsertRows();
        }
    }

    const QString activeApp = m_windowModel->activeAppId();
    if (!activeApp.isEmpty() && m_activeAppId != activeApp) {
        m_activeAppId = activeApp;
        emit activeAppChanged(m_activeAppId);
    }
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
    case IconSourceRole:
        return item.iconSource;
    case AccentHexRole:
        return item.accentHex;
    case RunningRole:
        return item.running;
    case PinnedRole:
        return item.pinned;
    case OpenWindowsRole:
        return item.openWindows;
    case ExecProgramRole:
        return item.execProgram;
    default:
        return {};
    }
}

QHash<int, QByteArray> DockModel::roleNames() const {
    return {
        {IdRole, "appId"},
        {TitleRole, "title"},
        {IconGlyphRole, "iconGlyph"},
        {IconSourceRole, "iconSource"},
        {AccentHexRole, "accentHex"},
        {RunningRole, "running"},
        {PinnedRole, "pinned"},
        {OpenWindowsRole, "openWindows"},
        {ExecProgramRole, "execProgram"},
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
    const bool hasExecutable = !m_entries.at(idx).execProgram.isEmpty();
    if (id != QStringLiteral("nova-launchpad") && hasExecutable) {
        if (m_windowModel.isNull()) {
            setRunning(id, true);
        }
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

void DockModel::togglePinned(const QString& id) {
    const int idx = indexOfId(id);
    if (idx < 0) {
        return;
    }
    m_entries[idx].pinned = !m_entries[idx].pinned;
    const QModelIndex modelIdx = index(idx);
    emit dataChanged(modelIdx, modelIdx, {PinnedRole});
}

bool DockModel::isPinned(const QString& id) const {
    const int idx = indexOfId(id);
    return idx >= 0 && m_entries.at(idx).pinned;
}

}  // namespace nova::dock
