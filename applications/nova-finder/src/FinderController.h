#pragma once

#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

namespace nova::finder {

struct FileEntry {
    QString name;
    QString filePath;
    bool isDir = false;
    qint64 sizeBytes = 0;
    QString sizeText;
    QString modifiedText;
    QString mimeType;
    QString permissionsText;
};

class FileEntryModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        FilePathRole,
        IsDirRole,
        SizeBytesRole,
        SizeTextRole,
        ModifiedTextRole,
        MimeTypeRole,
        PermissionsRole
    };
    Q_ENUM(Roles)

    explicit FileEntryModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setEntries(QVector<FileEntry> entries);
    const QVector<FileEntry>& entries() const noexcept { return m_entries; }

private:
    QVector<FileEntry> m_entries;
};

/**
 * @brief Filesystem controller powering Nova Finder directory browsing,
 *        search, mounted volumes, safe mutations, Trash, and Quick Look launch.
 */
class FinderController : public QObject {
    Q_OBJECT

    Q_PROPERTY(nova::finder::FileEntryModel* model READ model CONSTANT)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY locationChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY locationChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY locationChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY optionsChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY optionsChanged)
    Q_PROPERTY(QString viewMode READ viewMode WRITE setViewMode NOTIFY optionsChanged)
    Q_PROPERTY(QString selectedPath READ selectedPath WRITE setSelectedPath NOTIFY selectionChanged)
    Q_PROPERTY(bool hasClipboard READ hasClipboard NOTIFY clipboardChanged)
    Q_PROPERTY(bool clipboardIsCut READ clipboardIsCut NOTIFY clipboardChanged)
    Q_PROPERTY(QVariantList mountedVolumes READ mountedVolumes NOTIFY volumesChanged)
    Q_PROPERTY(QVariantList columnPanes READ columnPanes NOTIFY locationChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusChanged)

public:
    explicit FinderController(QObject* parent = nullptr);

    FileEntryModel* model() noexcept { return &m_model; }
    QString currentPath() const noexcept { return m_currentPath; }
    bool canGoBack() const noexcept { return m_historyIndex > 0; }
    bool canGoForward() const noexcept { return m_historyIndex + 1 < m_history.size(); }
    bool showHidden() const noexcept { return m_showHidden; }
    QString searchQuery() const noexcept { return m_searchQuery; }
    QString viewMode() const noexcept { return m_viewMode; }
    QString selectedPath() const noexcept { return m_selectedPath; }
    bool hasClipboard() const noexcept { return !m_clipboardPath.isEmpty(); }
    bool clipboardIsCut() const noexcept { return m_clipboardCut; }
    QVariantList mountedVolumes() const noexcept { return m_mountedVolumes; }
    QVariantList columnPanes() const;
    QString statusMessage() const noexcept { return m_statusMessage; }

    void setShowHidden(bool show);
    void setSearchQuery(const QString& query);
    void setViewMode(const QString& mode);
    void setSelectedPath(const QString& path);

    Q_INVOKABLE bool navigateTo(const QString& path);
    Q_INVOKABLE void goBack();
    Q_INVOKABLE void goForward();
    Q_INVOKABLE void goUp();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void refreshVolumes();

    Q_INVOKABLE QVariantList quickLocations() const;
    Q_INVOKABLE bool createFolder(const QString& name);
    Q_INVOKABLE bool createFile(const QString& name);
    Q_INVOKABLE bool renameItem(const QString& filePath, const QString& newName);
    Q_INVOKABLE void copyToClipboard(const QString& filePath, bool cut = false);
    Q_INVOKABLE bool pasteIntoCurrentDir();
    Q_INVOKABLE bool moveToTrash(const QString& filePath);
    Q_INVOKABLE bool deletePermanently(const QString& filePath);
    Q_INVOKABLE bool unmountVolume(const QString& rootPath);
    Q_INVOKABLE QVariantMap inspectProperties(const QString& filePath) const;
    Q_INVOKABLE bool previewFile(const QString& filePath);
    Q_INVOKABLE bool openExternally(const QString& filePath);

    static bool copyRecursively(const QString& srcPath, const QString& dstPath);
    static QString formatSize(qint64 bytes);

signals:
    void locationChanged();
    void optionsChanged();
    void selectionChanged();
    void clipboardChanged();
    void volumesChanged();
    void statusChanged();

private:
    void reloadDirectory();
    void setStatus(const QString& msg);
    QString resolvePreviewBinary() const;

    FileEntryModel m_model;
    QFileSystemWatcher m_watcher;
    QString m_currentPath;
    QStringList m_history;
    int m_historyIndex = -1;
    bool m_showHidden = false;
    QString m_searchQuery;
    QString m_viewMode{QStringLiteral("list")};
    QString m_selectedPath;
    QString m_clipboardPath;
    bool m_clipboardCut = false;
    QVariantList m_mountedVolumes;
    QString m_statusMessage;
};

}  // namespace nova::finder
