#include "TerminalController.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>

#include <algorithm>

namespace nova::terminal {

namespace {
QString readClipboardText(const QClipboard* cb, bool allowSelectionFallback) {
    if (cb == nullptr) {
        return {};
    }
    QString text = cb->text(QClipboard::Clipboard);
    if (text.isEmpty()) {
        if (const QMimeData* mime = cb->mimeData(QClipboard::Clipboard);
            mime != nullptr && mime->hasText()) {
            text = mime->text();
        }
    }
    if (text.isEmpty() && allowSelectionFallback && cb->supportsSelection()) {
        text = cb->text(QClipboard::Selection);
        if (text.isEmpty()) {
            if (const QMimeData* mime = cb->mimeData(QClipboard::Selection);
                mime != nullptr && mime->hasText()) {
                text = mime->text();
            }
        }
    }
    return text;
}
}  // namespace

TerminalController::TerminalController(QObject* parent) : QAbstractListModel(parent) {
    if (QClipboard* cb = QGuiApplication::clipboard(); cb != nullptr) {
        connect(cb, &QClipboard::changed, this, [this](QClipboard::Mode mode) {
            if (mode == QClipboard::Clipboard || mode == QClipboard::Selection) {
                emit clipboardChanged();
            }
        });
        connect(cb, &QClipboard::dataChanged, this, &TerminalController::clipboardChanged);
    }
}

TerminalController::~TerminalController() {
    closeAllTabs();
}

int TerminalController::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : m_tabs.size();
}

QVariant TerminalController::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tabs.size()) {
        return {};
    }
    const TabEntry& t = m_tabs.at(index.row());
    switch (role) {
    case TabIdRole:
        return t.id;
    case TitleRole:
        return t.session != nullptr ? t.session->title() : QStringLiteral("shell");
    case RunningRole:
        return t.session != nullptr && t.session->isRunning();
    default:
        return {};
    }
}

QHash<int, QByteArray> TerminalController::roleNames() const {
    return {
        {TabIdRole, "tabId"},
        {TitleRole, "title"},
        {RunningRole, "running"},
    };
}

PtySession* TerminalController::currentSession() const {
    return sessionAt(m_currentTabIndex);
}

PtySession* TerminalController::sessionAt(int index) const {
    if (index < 0 || index >= m_tabs.size()) {
        return nullptr;
    }
    return m_tabs.at(index).session;
}

void TerminalController::setCurrentTabIndex(int index) {
    if (m_tabs.isEmpty()) {
        m_currentTabIndex = -1;
        return;
    }
    const int clamped = std::clamp(index, 0, static_cast<int>(m_tabs.size()) - 1);
    if (m_currentTabIndex == clamped) {
        return;
    }
    m_currentTabIndex = clamped;
    if (PtySession* s = currentSession(); s != nullptr) {
        s->resizePty(m_lastCols, m_lastRows);
    }
    recomputeSearchMatches();
    emit currentTabChanged();
    emit currentOutputChanged();
}

QString TerminalController::currentOutput() const {
    const PtySession* s = currentSession();
    return s != nullptr ? s->outputText() : QString();
}

QString TerminalController::currentTitle() const {
    const PtySession* s = currentSession();
    return s != nullptr ? s->title() : QStringLiteral("Terminal");
}

bool TerminalController::currentAlternateScreen() const {
    const PtySession* s = currentSession();
    return s != nullptr && s->isAlternateScreen();
}

int TerminalController::currentChildPid() const {
    const PtySession* s = currentSession();
    return s != nullptr ? s->pid() : -1;
}

void TerminalController::setFontSize(int size) {
    const int clamped = std::clamp(size, 10, 22);
    if (m_fontSize == clamped) return;
    m_fontSize = clamped;
    emit preferencesChanged();
}

void TerminalController::setDarkTerminalTheme(bool dark) {
    if (m_darkTerminalTheme == dark) return;
    m_darkTerminalTheme = dark;
    emit preferencesChanged();
}

void TerminalController::setSearchQuery(const QString& query) {
    if (m_searchQuery == query) return;
    m_searchQuery = query;
    recomputeSearchMatches();
    emit searchChanged();
}

void TerminalController::recomputeSearchMatches() {
    m_searchMatches.clear();
    m_searchMatchIdx = 0;
    const QString needle = m_searchQuery.trimmed();
    if (needle.isEmpty()) return;

    const QString text = currentOutput();
    for (const QString& line : text.split(QLatin1Char('\n'))) {
        if (line.contains(needle, Qt::CaseInsensitive)) {
            m_searchMatches.push_back(line.trimmed());
        }
    }
}

QString TerminalController::searchPreviewLine() const {
    if (m_searchMatches.isEmpty()) {
        return {};
    }
    return QStringLiteral("[%1/%2] %3")
        .arg(m_searchMatchIdx + 1)
        .arg(m_searchMatches.size())
        .arg(m_searchMatches.at(m_searchMatchIdx));
}

void TerminalController::nextSearchMatch() {
    if (m_searchMatches.isEmpty()) return;
    m_searchMatchIdx = (m_searchMatchIdx + 1) % m_searchMatches.size();
    emit searchChanged();
}

void TerminalController::previousSearchMatch() {
    if (m_searchMatches.isEmpty()) return;
    m_searchMatchIdx = (m_searchMatchIdx - 1 + m_searchMatches.size()) % m_searchMatches.size();
    emit searchChanged();
}

int TerminalController::createTab(const QString& workingDir, const QString& shellOverride) {
    auto* session = new PtySession(this);
    if (!session->start(workingDir, shellOverride)) {
        session->deleteLater();
        return -1;
    }

    const int row = m_tabs.size();
    const int id = m_nextId++;
    beginInsertRows(QModelIndex(), row, row);
    m_tabs.push_back({id, session});
    endInsertRows();

    connect(session, &PtySession::outputChanged, this, [this, session]() {
        if (currentSession() == session) {
            if (!m_searchQuery.isEmpty()) {
                recomputeSearchMatches();
                emit searchChanged();
            }
            emit currentOutputChanged();
        }
    });
    connect(session, &PtySession::alternateScreenChanged, this, [this, session]() {
        if (currentSession() == session) {
            emit currentOutputChanged();
        }
    });
    connect(session, &PtySession::titleChanged, this, [this, session]() {
        for (int i = 0; i < m_tabs.size(); ++i) {
            if (m_tabs.at(i).session == session) {
                emit dataChanged(index(i), index(i), {TitleRole});
                if (i == m_currentTabIndex) emit currentTabChanged();
                break;
            }
        }
    });
    connect(session, &PtySession::runningChanged, this, [this, session]() {
        for (int i = 0; i < m_tabs.size(); ++i) {
            if (m_tabs.at(i).session == session) {
                emit dataChanged(index(i), index(i), {RunningRole});
                break;
            }
        }
    });

    session->resizePty(m_lastCols, m_lastRows);
    setCurrentTabIndex(row);
    return row;
}

void TerminalController::closeTab(int idx) {
    if (idx < 0 || idx >= m_tabs.size()) {
        return;
    }
    PtySession* s = m_tabs.at(idx).session;
    beginRemoveRows(QModelIndex(), idx, idx);
    m_tabs.removeAt(idx);
    endRemoveRows();
    if (s != nullptr) {
        s->stop();
        s->deleteLater();
    }
    if (m_tabs.isEmpty()) {
        m_currentTabIndex = -1;
        emit currentTabChanged();
        emit currentOutputChanged();
    } else {
        const int nextIndex = std::min(idx, static_cast<int>(m_tabs.size()) - 1);
        m_currentTabIndex = -1;
        setCurrentTabIndex(nextIndex);
    }
}

void TerminalController::closeAllTabs() {
    if (m_tabs.isEmpty()) {
        return;
    }
    beginResetModel();
    const auto tabsCopy = std::move(m_tabs);
    m_tabs.clear();
    m_currentTabIndex = -1;
    endResetModel();

    for (const TabEntry& entry : tabsCopy) {
        if (entry.session != nullptr) {
            entry.session->stop();
            entry.session->deleteLater();
        }
    }
    emit currentTabChanged();
    emit currentOutputChanged();
}

void TerminalController::nextTab() {
    if (m_tabs.size() <= 1) return;
    setCurrentTabIndex((m_currentTabIndex + 1) % m_tabs.size());
}

void TerminalController::handleKeyInput(int key, int modifiers, const QString& text) {
    PtySession* s = currentSession();
    if (s == nullptr) return;
    const QByteArray bytes = PtySession::translateQtKey(
        key, static_cast<Qt::KeyboardModifiers>(modifiers), text);
    s->sendRawBytes(bytes);
}

void TerminalController::sendCommandLine(const QString& line) {
    PtySession* s = currentSession();
    if (s == nullptr) return;
    s->sendText(line + QLatin1Char('\n'));
}

bool TerminalController::canPaste() const {
    const PtySession* s = currentSession();
    if (s == nullptr || !s->isRunning()) {
        return false;
    }
    return !readClipboardText(QGuiApplication::clipboard(), false).isEmpty();
}

bool TerminalController::copyToClipboard(const QString& selectedText) {
    if (selectedText.isEmpty()) {
        return false;
    }
    if (QClipboard* cb = QGuiApplication::clipboard(); cb != nullptr) {
        cb->setText(selectedText, QClipboard::Clipboard);
        emit clipboardChanged();
        return true;
    }
    return false;
}

bool TerminalController::pasteFromClipboard(bool allowSelectionFallback) {
    PtySession* s = currentSession();
    if (s == nullptr || !s->isRunning()) {
        return false;
    }
    const QClipboard* cb = QGuiApplication::clipboard();
    if (cb == nullptr) {
        return false;
    }
    const QString clip = readClipboardText(cb, allowSelectionFallback);
    if (clip.isEmpty()) {
        return false;
    }
    return s->pasteText(clip);
}

void TerminalController::resizeCurrentPty(int cols, int rows) {
    m_lastCols = std::clamp(cols, 20, 500);
    m_lastRows = std::clamp(rows, 5, 200);
    if (PtySession* s = currentSession(); s != nullptr) {
        s->resizePty(m_lastCols, m_lastRows);
    }
}

}  // namespace nova::terminal
