#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QString>
#include <QVector>

#include "PtySession.h"

namespace nova::terminal {

/**
 * @brief Single-window multi-tab controller owning independent real PTY shell sessions,
 *        clipboard integration, output search, resize propagation, and preferences.
 */
class TerminalController : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int currentTabIndex READ currentTabIndex WRITE setCurrentTabIndex NOTIFY currentTabChanged)
    Q_PROPERTY(QString currentOutput READ currentOutput NOTIFY currentOutputChanged)
    Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY currentTabChanged)
    Q_PROPERTY(bool currentAlternateScreen READ currentAlternateScreen NOTIFY currentOutputChanged)
    Q_PROPERTY(int currentChildPid READ currentChildPid NOTIFY currentTabChanged)
    Q_PROPERTY(int fontSize READ fontSize WRITE setFontSize NOTIFY preferencesChanged)
    Q_PROPERTY(bool darkTerminalTheme READ darkTerminalTheme WRITE setDarkTerminalTheme NOTIFY preferencesChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchChanged)
    Q_PROPERTY(int searchMatchCount READ searchMatchCount NOTIFY searchChanged)
    Q_PROPERTY(QString searchPreviewLine READ searchPreviewLine NOTIFY searchChanged)
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY clipboardChanged)

public:
    enum Roles {
        TabIdRole = Qt::UserRole + 1,
        TitleRole,
        RunningRole
    };
    Q_ENUM(Roles)

    explicit TerminalController(QObject* parent = nullptr);
    ~TerminalController() override;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int currentTabIndex() const noexcept { return m_currentTabIndex; }
    void setCurrentTabIndex(int index);

    QString currentOutput() const;
    QString currentTitle() const;
    bool currentAlternateScreen() const;
    int currentChildPid() const;

    int fontSize() const noexcept { return m_fontSize; }
    void setFontSize(int size);

    bool darkTerminalTheme() const noexcept { return m_darkTerminalTheme; }
    void setDarkTerminalTheme(bool dark);

    QString searchQuery() const noexcept { return m_searchQuery; }
    void setSearchQuery(const QString& query);
    int searchMatchCount() const noexcept { return m_searchMatches.size(); }
    QString searchPreviewLine() const;
    bool canPaste() const;

    PtySession* sessionAt(int index) const;

    Q_INVOKABLE int createTab(const QString& workingDir = QString(), const QString& shellOverride = QString());
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void closeAllTabs();
    Q_INVOKABLE void nextTab();
    Q_INVOKABLE void handleKeyInput(int key, int modifiers, const QString& text);
    Q_INVOKABLE void sendCommandLine(const QString& line);
    Q_INVOKABLE bool copyToClipboard(const QString& selectedText);
    Q_INVOKABLE bool pasteFromClipboard(bool allowSelectionFallback = false);
    Q_INVOKABLE void resizeCurrentPty(int cols, int rows);
    Q_INVOKABLE void nextSearchMatch();
    Q_INVOKABLE void previousSearchMatch();

signals:
    void currentTabChanged();
    void currentOutputChanged();
    void preferencesChanged();
    void searchChanged();
    void clipboardChanged();

private:
    void recomputeSearchMatches();
    PtySession* currentSession() const;

    struct TabEntry {
        int id = 0;
        PtySession* session = nullptr;
    };

    QVector<TabEntry> m_tabs;
    int m_nextId = 1;
    int m_currentTabIndex = -1;
    int m_fontSize = 13;
    int m_lastCols = 100;
    int m_lastRows = 30;
    bool m_darkTerminalTheme = true;
    QString m_searchQuery;
    QStringList m_searchMatches;
    int m_searchMatchIdx = 0;
};

}  // namespace nova::terminal
