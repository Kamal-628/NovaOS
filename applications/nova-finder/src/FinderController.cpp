#include "FinderController.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QProcess>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>

namespace nova::finder {

FileEntryModel::FileEntryModel(QObject* parent) : QAbstractListModel(parent) {}

int FileEntryModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : m_entries.size();
}

QVariant FileEntryModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size()) {
        return {};
    }
    const FileEntry& e = m_entries.at(index.row());
    switch (role) {
    case NameRole:
        return e.name;
    case FilePathRole:
        return e.filePath;
    case IsDirRole:
        return e.isDir;
    case SizeBytesRole:
        return e.sizeBytes;
    case SizeTextRole:
        return e.sizeText;
    case ModifiedTextRole:
        return e.modifiedText;
    case MimeTypeRole:
        return e.mimeType;
    case PermissionsRole:
        return e.permissionsText;
    default:
        return {};
    }
}

QHash<int, QByteArray> FileEntryModel::roleNames() const {
    return {
        {NameRole, "fileName"},
        {FilePathRole, "filePath"},
        {IsDirRole, "isDir"},
        {SizeBytesRole, "sizeBytes"},
        {SizeTextRole, "sizeText"},
        {ModifiedTextRole, "modifiedText"},
        {MimeTypeRole, "mimeType"},
        {PermissionsRole, "permissionsText"},
    };
}

void FileEntryModel::setEntries(QVector<FileEntry> entries) {
    beginResetModel();
    m_entries = std::move(entries);
    endResetModel();
}

namespace {
QString formatPermissions(QFileDevice::Permissions p) {
    QString out;
    out += (p & QFileDevice::ReadOwner) ? QLatin1Char('r') : QLatin1Char('-');
    out += (p & QFileDevice::WriteOwner) ? QLatin1Char('w') : QLatin1Char('-');
    out += (p & QFileDevice::ExeOwner) ? QLatin1Char('x') : QLatin1Char('-');
    out += (p & QFileDevice::ReadGroup) ? QLatin1Char('r') : QLatin1Char('-');
    out += (p & QFileDevice::WriteGroup) ? QLatin1Char('w') : QLatin1Char('-');
    out += (p & QFileDevice::ExeGroup) ? QLatin1Char('x') : QLatin1Char('-');
    out += (p & QFileDevice::ReadOther) ? QLatin1Char('r') : QLatin1Char('-');
    out += (p & QFileDevice::WriteOther) ? QLatin1Char('w') : QLatin1Char('-');
    out += (p & QFileDevice::ExeOther) ? QLatin1Char('x') : QLatin1Char('-');
    return out;
}
}  // namespace

FinderController::FinderController(QObject* parent) : QObject(parent) {
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &FinderController::reloadDirectory);
    refreshVolumes();
    const QString home = QDir::homePath();
    navigateTo(home.isEmpty() ? QStringLiteral("/") : home);
}

QString FinderController::formatSize(qint64 bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    if (bytes < 1024LL * 1024 * 1024) return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 1));
    return QStringLiteral("%1 GB").arg(QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 2));
}

void FinderController::setStatus(const QString& msg) {
    m_statusMessage = msg;
    emit statusChanged();
}

void FinderController::setShowHidden(bool show) {
    if (m_showHidden == show) return;
    m_showHidden = show;
    emit optionsChanged();
    reloadDirectory();
}

void FinderController::setSearchQuery(const QString& query) {
    if (m_searchQuery == query) return;
    m_searchQuery = query;
    emit optionsChanged();
    reloadDirectory();
}

void FinderController::setViewMode(const QString& mode) {
    if (m_viewMode == mode) return;
    m_viewMode = mode;
    emit optionsChanged();
}

void FinderController::setSelectedPath(const QString& path) {
    if (m_selectedPath == path) return;
    m_selectedPath = path;
    emit selectionChanged();
}

bool FinderController::navigateTo(const QString& path) {
    const QFileInfo info(path);
    if (!info.exists() || !info.isDir()) {
        setStatus(QStringLiteral("Directory does not exist: %1").arg(path));
        return false;
    }

    const QString clean = QDir(info.absoluteFilePath()).canonicalPath();
    const QString target = clean.isEmpty() ? info.absoluteFilePath() : clean;

    if (!m_watcher.directories().isEmpty()) {
        m_watcher.removePaths(m_watcher.directories());
    }
    m_watcher.addPath(target);

    if (m_currentPath != target) {
        if (m_historyIndex >= 0 && m_historyIndex + 1 < m_history.size()) {
            m_history = m_history.mid(0, m_historyIndex + 1);
        }
        m_history.push_back(target);
        m_historyIndex = m_history.size() - 1;
        m_currentPath = target;
    }

    m_selectedPath.clear();
    emit selectionChanged();
    reloadDirectory();
    emit locationChanged();
    return true;
}

void FinderController::goBack() {
    if (!canGoBack()) return;
    --m_historyIndex;
    m_currentPath = m_history.at(m_historyIndex);
    reloadDirectory();
    emit locationChanged();
}

void FinderController::goForward() {
    if (!canGoForward()) return;
    ++m_historyIndex;
    m_currentPath = m_history.at(m_historyIndex);
    reloadDirectory();
    emit locationChanged();
}

void FinderController::goUp() {
    QDir dir(m_currentPath);
    if (dir.cdUp()) {
        navigateTo(dir.absolutePath());
    }
}

void FinderController::refresh() {
    reloadDirectory();
    refreshVolumes();
}

void FinderController::refreshVolumes() {
    m_mountedVolumes.clear();
    for (const QStorageInfo& vol : QStorageInfo::mountedVolumes()) {
        if (!vol.isValid() || !vol.isReady()) continue;
        const QString fs = QString::fromUtf8(vol.fileSystemType());
        if (fs == QLatin1String("tmpfs") || fs == QLatin1String("devtmpfs") || fs == QLatin1String("proc")) {
            continue;
        }
        QVariantMap m;
        m.insert(QStringLiteral("name"), vol.displayName().isEmpty() ? vol.rootPath() : vol.displayName());
        m.insert(QStringLiteral("rootPath"), vol.rootPath());
        m.insert(QStringLiteral("fsType"), fs);
        m.insert(QStringLiteral("removable"), vol.rootPath().startsWith(QLatin1String("/run/media")) ||
                                              vol.rootPath().startsWith(QLatin1String("/media")));
        m_mountedVolumes.push_back(m);
    }
    emit volumesChanged();
}

QVariantList FinderController::quickLocations() const {
    QVariantList locs;
    auto addLoc = [&](const QString& label, const QString& path) {
        if (!path.isEmpty() && QFileInfo::exists(path)) {
            QVariantMap m;
            m.insert(QStringLiteral("label"), label);
            m.insert(QStringLiteral("path"), path);
            locs.push_back(m);
        }
    };
    addLoc(QStringLiteral("Home"), QDir::homePath());
    addLoc(QStringLiteral("Desktop"), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
    addLoc(QStringLiteral("Documents"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
    addLoc(QStringLiteral("Downloads"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    addLoc(QStringLiteral("Pictures"), QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
    addLoc(QStringLiteral("Temp (/tmp)"), QStringLiteral("/tmp"));
    return locs;
}

void FinderController::reloadDirectory() {
    QVector<FileEntry> list;
    QMimeDatabase mimeDb;
    QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot;
    if (m_showHidden) {
        filters |= QDir::Hidden;
    }

    const QString needle = m_searchQuery.trimmed();
    if (needle.isEmpty()) {
        QDir dir(m_currentPath);
        const QFileInfoList entries = dir.entryInfoList(filters, QDir::DirsFirst | QDir::IgnoreCase | QDir::Name);
        for (const QFileInfo& fi : entries) {
            FileEntry e;
            e.name = fi.fileName();
            e.filePath = fi.absoluteFilePath();
            e.isDir = fi.isDir();
            e.sizeBytes = e.isDir ? 0 : fi.size();
            e.sizeText = e.isDir ? QStringLiteral("Folder") : formatSize(e.sizeBytes);
            e.modifiedText = fi.lastModified().toString(QStringLiteral("yyyy-MM-dd hh:mm"));
            e.mimeType = e.isDir ? QStringLiteral("inode/directory") : mimeDb.mimeTypeForFile(fi).name();
            e.permissionsText = formatPermissions(fi.permissions());
            list.push_back(e);
        }
        setStatus(QStringLiteral("%1 items in %2").arg(list.size()).arg(m_currentPath));
    } else {
        QDirIterator it(m_currentPath, filters, QDirIterator::Subdirectories);
        constexpr int kMaxMatches = 300;
        while (it.hasNext() && list.size() < kMaxMatches) {
            it.next();
            const QFileInfo fi = it.fileInfo();
            if (!fi.fileName().contains(needle, Qt::CaseInsensitive)) {
                continue;
            }
            FileEntry e;
            e.name = fi.fileName();
            e.filePath = fi.absoluteFilePath();
            e.isDir = fi.isDir();
            e.sizeBytes = e.isDir ? 0 : fi.size();
            e.sizeText = e.isDir ? QStringLiteral("Folder") : formatSize(e.sizeBytes);
            e.modifiedText = fi.lastModified().toString(QStringLiteral("yyyy-MM-dd hh:mm"));
            e.mimeType = e.isDir ? QStringLiteral("inode/directory") : mimeDb.mimeTypeForFile(fi).name();
            e.permissionsText = formatPermissions(fi.permissions());
            list.push_back(e);
        }
        setStatus(QStringLiteral("%1 search matches for '%2'").arg(list.size()).arg(needle));
    }

    m_model.setEntries(std::move(list));
}

QVariantList FinderController::columnPanes() const {
    QVariantList panes;
    QStringList chain;
    QDir cur(m_currentPath);
    chain.prepend(cur.absolutePath());
    for (int i = 0; i < 2 && cur.cdUp(); ++i) {
        chain.prepend(cur.absolutePath());
    }

    QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot;
    if (m_showHidden) filters |= QDir::Hidden;

    for (const QString& dirPath : chain) {
        QVariantMap pane;
        pane.insert(QStringLiteral("dirPath"), dirPath);
        pane.insert(QStringLiteral("title"), QFileInfo(dirPath).fileName().isEmpty() ? QStringLiteral("/") : QFileInfo(dirPath).fileName());
        QVariantList items;
        for (const QFileInfo& fi : QDir(dirPath).entryInfoList(filters, QDir::DirsFirst | QDir::Name)) {
            QVariantMap row;
            row.insert(QStringLiteral("name"), fi.fileName());
            row.insert(QStringLiteral("filePath"), fi.absoluteFilePath());
            row.insert(QStringLiteral("isDir"), fi.isDir());
            items.push_back(row);
        }
        pane.insert(QStringLiteral("items"), items);
        panes.push_back(pane);
    }
    return panes;
}

bool FinderController::createFolder(const QString& name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('/'))) {
        setStatus(QStringLiteral("Invalid folder name"));
        return false;
    }
    QDir dir(m_currentPath);
    if (!dir.mkdir(trimmed)) {
        setStatus(QStringLiteral("Could not create folder '%1'").arg(trimmed));
        return false;
    }
    reloadDirectory();
    emit locationChanged();
    setStatus(QStringLiteral("Created folder '%1'").arg(trimmed));
    return true;
}

bool FinderController::createFile(const QString& name) {
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('/'))) {
        setStatus(QStringLiteral("Invalid file name"));
        return false;
    }
    const QString target = QDir(m_currentPath).filePath(trimmed);
    if (QFileInfo::exists(target)) {
        setStatus(QStringLiteral("File already exists: %1").arg(trimmed));
        return false;
    }
    QFile f(target);
    if (!f.open(QIODevice::WriteOnly)) {
        setStatus(QStringLiteral("Could not create file '%1'").arg(trimmed));
        return false;
    }
    f.close();
    reloadDirectory();
    setStatus(QStringLiteral("Created file '%1'").arg(trimmed));
    return true;
}

bool FinderController::renameItem(const QString& filePath, const QString& newName) {
    const QString trimmed = newName.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('/'))) {
        setStatus(QStringLiteral("Invalid target name"));
        return false;
    }
    const QFileInfo fi(filePath);
    if (!fi.exists()) {
        return false;
    }
    const QString dst = fi.dir().filePath(trimmed);
    if (QFileInfo::exists(dst)) {
        setStatus(QStringLiteral("Target already exists: %1").arg(trimmed));
        return false;
    }
    if (!QFile::rename(filePath, dst)) {
        setStatus(QStringLiteral("Rename failed"));
        return false;
    }
    if (m_selectedPath == filePath) {
        setSelectedPath(dst);
    }
    reloadDirectory();
    emit locationChanged();
    setStatus(QStringLiteral("Renamed to '%1'").arg(trimmed));
    return true;
}

void FinderController::copyToClipboard(const QString& filePath, bool cut) {
    m_clipboardPath = filePath;
    m_clipboardCut = cut;
    emit clipboardChanged();
    setStatus(QStringLiteral("%1: %2").arg(cut ? QStringLiteral("Cut") : QStringLiteral("Copied"),
                                          QFileInfo(filePath).fileName()));
}

bool FinderController::copyRecursively(const QString& srcPath, const QString& dstPath) {
    const QFileInfo srcInfo(srcPath);
    if (!srcInfo.exists()) return false;

    if (srcInfo.isDir()) {
        if (!QDir().mkpath(dstPath)) return false;
        const QDir srcDir(srcPath);
        for (const QFileInfo& child : srcDir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden)) {
            if (!copyRecursively(child.absoluteFilePath(), QDir(dstPath).filePath(child.fileName()))) {
                return false;
            }
        }
        return true;
    }
    return QFile::copy(srcPath, dstPath);
}

bool FinderController::pasteIntoCurrentDir() {
    if (m_clipboardPath.isEmpty()) {
        return false;
    }
    const QFileInfo src(m_clipboardPath);
    if (!src.exists()) {
        setStatus(QStringLiteral("Clipboard source no longer exists"));
        return false;
    }
    QString dst = QDir(m_currentPath).filePath(src.fileName());
    if (QFileInfo::exists(dst)) {
        dst = QDir(m_currentPath).filePath(QStringLiteral("Copy of %1").arg(src.fileName()));
    }

    bool ok = false;
    if (m_clipboardCut) {
        ok = QFile::rename(m_clipboardPath, dst);
        if (!ok && copyRecursively(m_clipboardPath, dst)) {
            ok = src.isDir() ? QDir(m_clipboardPath).removeRecursively() : QFile::remove(m_clipboardPath);
        }
        if (ok) {
            m_clipboardPath.clear();
            m_clipboardCut = false;
            emit clipboardChanged();
        }
    } else {
        ok = copyRecursively(m_clipboardPath, dst);
    }

    if (ok) {
        reloadDirectory();
        emit locationChanged();
        setStatus(QStringLiteral("Pasted '%1'").arg(QFileInfo(dst).fileName()));
    } else {
        setStatus(QStringLiteral("Paste operation failed"));
    }
    return ok;
}

bool FinderController::moveToTrash(const QString& filePath) {
    QString trashPath;
    if (!QFile::moveToTrash(filePath, &trashPath)) {
        setStatus(QStringLiteral("Failed to move '%1' to Trash").arg(QFileInfo(filePath).fileName()));
        return false;
    }
    if (m_selectedPath == filePath) {
        setSelectedPath(QString());
    }
    reloadDirectory();
    emit locationChanged();
    setStatus(QStringLiteral("Moved '%1' to Trash").arg(QFileInfo(filePath).fileName()));
    return true;
}

bool FinderController::deletePermanently(const QString& filePath) {
    const QFileInfo fi(filePath);
    if (!fi.exists()) return false;
    const bool ok = fi.isDir() ? QDir(filePath).removeRecursively() : QFile::remove(filePath);
    if (ok) {
        if (m_selectedPath == filePath) setSelectedPath(QString());
        reloadDirectory();
        emit locationChanged();
        setStatus(QStringLiteral("Permanently deleted '%1'").arg(fi.fileName()));
    } else {
        setStatus(QStringLiteral("Failed to delete '%1'").arg(fi.fileName()));
    }
    return ok;
}

bool FinderController::unmountVolume(const QString& rootPath) {
    const QString gio = QStandardPaths::findExecutable(QStringLiteral("gio"));
    if (gio.isEmpty()) {
        setStatus(QStringLiteral("gio unmount tool unavailable"));
        return false;
    }
    QProcess proc;
    proc.start(gio, {QStringLiteral("mount"), QStringLiteral("-u"), rootPath});
    proc.waitForFinished(3000);
    const bool ok = (proc.exitCode() == 0);
    refreshVolumes();
    setStatus(ok ? QStringLiteral("Unmounted %1").arg(rootPath)
                 : QStringLiteral("Could not unmount %1 (busy or unprivileged)").arg(rootPath));
    return ok;
}

QVariantMap FinderController::inspectProperties(const QString& filePath) const {
    const QFileInfo fi(filePath);
    if (!fi.exists()) return {};
    QMimeDatabase db;
    QVariantMap props;
    props.insert(QStringLiteral("name"), fi.fileName());
    props.insert(QStringLiteral("path"), fi.absoluteFilePath());
    props.insert(QStringLiteral("isDir"), fi.isDir());
    props.insert(QStringLiteral("sizeText"), fi.isDir() ? QStringLiteral("Directory") : formatSize(fi.size()));
    props.insert(QStringLiteral("mimeType"), fi.isDir() ? QStringLiteral("inode/directory") : db.mimeTypeForFile(fi).name());
    props.insert(QStringLiteral("permissions"), formatPermissions(fi.permissions()));
    props.insert(QStringLiteral("owner"), fi.owner());
    props.insert(QStringLiteral("modified"), fi.lastModified().toString(QStringLiteral("yyyy-MM-dd hh:mm:ss")));
    return props;
}

QString FinderController::resolvePreviewBinary() const {
    const QString appDir = QCoreApplication::applicationDirPath();
    const QStringList candidates = {
        QDir(appDir).filePath(QStringLiteral("nova-preview")),
        QDir(appDir).filePath(QStringLiteral("../nova-preview/nova-preview")),
    };
    for (const QString& p : candidates) {
        if (QFileInfo::exists(p) && QFileInfo(p).isExecutable()) {
            return QFileInfo(p).absoluteFilePath();
        }
    }
    return QStandardPaths::findExecutable(QStringLiteral("nova-preview"));
}

bool FinderController::previewFile(const QString& filePath) {
    if (filePath.isEmpty() || QFileInfo(filePath).isDir()) {
        return false;
    }
    const QString previewBin = resolvePreviewBinary();
    if (previewBin.isEmpty()) {
        setStatus(QStringLiteral("nova-preview binary not found"));
        return false;
    }
    return QProcess::startDetached(previewBin, {filePath});
}

bool FinderController::openExternally(const QString& filePath) {
    return QDesktopServices::openUrl(QUrl::fromLocalFile(filePath));
}

}  // namespace nova::finder
