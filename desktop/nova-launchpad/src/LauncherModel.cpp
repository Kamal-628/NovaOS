#include "nova/launchpad/LauncherModel.h"

namespace nova::launchpad {

LauncherModel::LauncherModel(QObject* parent) : QAbstractListModel(parent) {
    populateDefaults();
    rebuildFiltered();
}

void LauncherModel::populateDefaults() {
    m_allItems = {
        {QStringLiteral("nova-settings"), QStringLiteral("System Settings"), QStringLiteral("System"), QStringLiteral("S"), QStringLiteral("#64748B"), true},
        {QStringLiteral("nova-finder"), QStringLiteral("Files"), QStringLiteral("Core"), QStringLiteral("F"), QStringLiteral("#38BDF8"), false},
        {QStringLiteral("nova-terminal"), QStringLiteral("Terminal"), QStringLiteral("Developer"), QStringLiteral(">_"), QStringLiteral("#334155"), false},
        {QStringLiteral("nova-store"), QStringLiteral("Nova Store"), QStringLiteral("System"), QStringLiteral("A"), QStringLiteral("#0EA5E9"), false},
        {QStringLiteral("nova-preview"), QStringLiteral("Quick Look"), QStringLiteral("Core"), QStringLiteral("Q"), QStringLiteral("#8B5CF6"), false},
        {QStringLiteral("nova-browser"), QStringLiteral("Browser"), QStringLiteral("Internet"), QStringLiteral("B"), QStringLiteral("#2563EB"), false},
        {QStringLiteral("nova-notes"), QStringLiteral("Notes"), QStringLiteral("Productivity"), QStringLiteral("N"), QStringLiteral("#F59E0B"), false},
        {QStringLiteral("nova-security"), QStringLiteral("Security"), QStringLiteral("System"), QStringLiteral("SH"), QStringLiteral("#10B981"), false},
    };
}

void LauncherModel::rebuildFiltered() {
    beginResetModel();
    m_filtered.clear();
    const QString needle = m_filterText.trimmed();
    for (const auto& item : m_allItems) {
        if (needle.isEmpty()
            || item.name.contains(needle, Qt::CaseInsensitive)
            || item.category.contains(needle, Qt::CaseInsensitive)) {
            m_filtered.push_back(item);
        }
    }
    endResetModel();
}

int LauncherModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return m_filtered.size();
}

QVariant LauncherModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_filtered.size()) {
        return {};
    }
    const AppItem& item = m_filtered.at(index.row());
    switch (role) {
    case IdRole:
        return item.id;
    case NameRole:
        return item.name;
    case CategoryRole:
        return item.category;
    case IconGlyphRole:
        return item.iconGlyph;
    case AccentHexRole:
        return item.accentHex;
    case ImplementedRole:
        return item.implemented;
    default:
        return {};
    }
}

QHash<int, QByteArray> LauncherModel::roleNames() const {
    return {
        {IdRole, "appId"},
        {NameRole, "name"},
        {CategoryRole, "category"},
        {IconGlyphRole, "iconGlyph"},
        {AccentHexRole, "accentHex"},
        {ImplementedRole, "implemented"},
    };
}

QString LauncherModel::filterText() const noexcept {
    return m_filterText;
}

void LauncherModel::setFilterText(const QString& text) {
    if (m_filterText == text) {
        return;
    }
    m_filterText = text;
    rebuildFiltered();
    emit filterTextChanged();
}

int LauncherModel::totalCount() const noexcept {
    return m_allItems.size();
}

}  // namespace nova::launchpad
