#include "nova/launchpad/LauncherModel.h"

#include "nova/compositor/DesktopAppScanner.h"

#include <QSet>

namespace nova::launchpad {

namespace {
QString colorForCategory(const QString& category) {
    if (category == QLatin1String("System")) return QStringLiteral("#64748B");
    if (category == QLatin1String("Development")) return QStringLiteral("#334155");
    if (category == QLatin1String("Internet")) return QStringLiteral("#2563EB");
    if (category == QLatin1String("Utilities")) return QStringLiteral("#0D9488");
    if (category == QLatin1String("Media")) return QStringLiteral("#DB2777");
    return QStringLiteral("#4F46E5");
}
}  // namespace

LauncherModel::LauncherModel(QObject* parent) : QAbstractListModel(parent) {
    populateDefaults();
    rebuildFiltered();
}

void LauncherModel::populateDefaults() {
    m_allItems = {
        {QStringLiteral("nova-settings"), QStringLiteral("System Settings"), QStringLiteral("Nova OS"), QStringLiteral("S"),
         QStringLiteral("qrc:/nova/branding/icons/app-settings.svg"), QStringLiteral("#64748B"),
         QStringLiteral("nova-settings"), {}, true},
        {QStringLiteral("nova-finder"), QStringLiteral("Files"), QStringLiteral("Nova OS"), QStringLiteral("F"),
         QStringLiteral("qrc:/nova/branding/icons/app-files.svg"), QStringLiteral("#38BDF8"),
         QStringLiteral("nova-finder"), {}, true},
        {QStringLiteral("nova-terminal"), QStringLiteral("Terminal"), QStringLiteral("Nova OS"), QStringLiteral(">_"),
         QStringLiteral("qrc:/nova/branding/icons/app-terminal.svg"), QStringLiteral("#334155"),
         QStringLiteral("nova-terminal"), {}, true},
        {QStringLiteral("nova-preview"), QStringLiteral("Preview"), QStringLiteral("Nova OS"), QStringLiteral("Q"),
         QStringLiteral("qrc:/nova/branding/icons/app-preview.svg"), QStringLiteral("#8B5CF6"),
         QStringLiteral("nova-preview"), {}, true},
        {QStringLiteral("nova-performance"), QStringLiteral("Performance Center"), QStringLiteral("Nova OS"), QStringLiteral("P"),
         QStringLiteral("qrc:/nova/branding/icons/app-performance.svg"), QStringLiteral("#10B981"),
         QStringLiteral("nova-performance"), {}, true},
        {QStringLiteral("nova-security"), QStringLiteral("Security Center"), QStringLiteral("Nova OS"), QStringLiteral("S"),
         QStringLiteral("qrc:/nova/branding/icons/app-security.svg"), QStringLiteral("#0284C7"),
         QStringLiteral("nova-security"), {}, true},
        {QStringLiteral("nova-updater"), QStringLiteral("Update & Recovery"), QStringLiteral("Nova OS"), QStringLiteral("U"),
         QStringLiteral("qrc:/nova/branding/icons/app-updater.svg"), QStringLiteral("#2563EB"),
         QStringLiteral("nova-updater"), {}, true},
        {QStringLiteral("nova-backup"), QStringLiteral("Nova Backup"), QStringLiteral("Nova OS"), QStringLiteral("B"),
         QStringLiteral("qrc:/nova/branding/icons/app-backup.svg"), QStringLiteral("#0D9488"),
         QStringLiteral("nova-backup"), {}, true},
        {QStringLiteral("nova-browser"), QStringLiteral("Browser"), QStringLiteral("Nova OS"), QStringLiteral("B"),
         QStringLiteral("qrc:/nova/branding/icons/app-browser.svg"), QStringLiteral("#2563EB"),
         QString(), {}, false},
        {QStringLiteral("nova-notes"), QStringLiteral("Notes"), QStringLiteral("Nova OS"), QStringLiteral("N"),
         QStringLiteral("qrc:/nova/branding/icons/app-notes.svg"), QStringLiteral("#F59E0B"),
         QString(), {}, false},
    };
}

void LauncherModel::loadSystemApplications(const QStringList& extraSearchDirs) {
    const auto scanned = nova::compositor::DesktopAppScanner::scanSystemApplications(extraSearchDirs);
    QSet<QString> existingIds;
    for (const auto& item : m_allItems) {
        existingIds.insert(item.id);
    }

    for (const auto& entry : scanned) {
        if (existingIds.contains(entry.id) || entry.terminal) {
            continue;
        }
        AppItem item;
        item.id = entry.id;
        item.name = entry.name;
        item.category = entry.category;
        item.iconGlyph = entry.name.left(2).toUpper();
        item.accentHex = colorForCategory(entry.category);
        item.execProgram = entry.execProgram;
        item.execArgs = entry.execArgs;
        item.implemented = true;
        m_allItems.push_back(item);
        existingIds.insert(item.id);
    }
    rebuildFiltered();
    emit categoriesChanged();
}

void LauncherModel::rebuildFiltered() {
    beginResetModel();
    m_filtered.clear();
    const QString needle = m_filterText.trimmed();
    for (const auto& item : m_allItems) {
        const bool categoryMatch =
            (m_activeCategory == QLatin1String("All") || item.category == m_activeCategory);
        const bool textMatch =
            needle.isEmpty() ||
            item.name.contains(needle, Qt::CaseInsensitive) ||
            item.category.contains(needle, Qt::CaseInsensitive);
        if (categoryMatch && textMatch) {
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
    case IconSourceRole:
        return item.iconSource;
    case AccentHexRole:
        return item.accentHex;
    case ExecProgramRole:
        return item.execProgram;
    case ExecArgsRole:
        return item.execArgs;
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
        {IconSourceRole, "iconSource"},
        {AccentHexRole, "accentHex"},
        {ExecProgramRole, "execProgram"},
        {ExecArgsRole, "execArgs"},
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

QString LauncherModel::activeCategory() const noexcept {
    return m_activeCategory;
}

void LauncherModel::setActiveCategory(const QString& category) {
    const QString target = category.isEmpty() ? QStringLiteral("All") : category;
    if (m_activeCategory == target) {
        return;
    }
    m_activeCategory = target;
    rebuildFiltered();
    emit activeCategoryChanged();
}

QStringList LauncherModel::categories() const {
    QStringList cats{QStringLiteral("All")};
    for (const auto& item : m_allItems) {
        if (!cats.contains(item.category)) {
            cats.push_back(item.category);
        }
    }
    return cats;
}

int LauncherModel::totalCount() const noexcept {
    return m_allItems.size();
}

QVariantMap LauncherModel::appInfo(const QString& appId) const {
    for (const auto& item : m_allItems) {
        if (item.id == appId) {
            return {
                {QStringLiteral("id"), item.id},
                {QStringLiteral("name"), item.name},
                {QStringLiteral("execProgram"), item.execProgram},
                {QStringLiteral("execArgs"), item.execArgs},
                {QStringLiteral("implemented"), item.implemented},
            };
        }
    }
    return {};
}

}  // namespace nova::launchpad
