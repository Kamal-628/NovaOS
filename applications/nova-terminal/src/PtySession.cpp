#include "PtySession.h"

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QThread>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace nova::terminal {

namespace {
constexpr int kMaxBufferChars = 160000;

bool waitForExitPolling(pid_t pid, int attempts, int sleepMs) {
    int status = 0;
    for (int i = 0; i < attempts; ++i) {
        const pid_t res = ::waitpid(pid, &status, WNOHANG);
        if (res == pid || res < 0) {
            return true;
        }
        QThread::msleep(static_cast<unsigned long>(sleepMs));
    }
    return false;
}
}  // namespace

PtySession::PtySession(QObject* parent) : QObject(parent) {}

PtySession::~PtySession() {
    stop();
}

bool PtySession::start(const QString& workingDir, const QString& shellOverride) {
    if (m_running) {
        return true;
    }

    QString shell = shellOverride;
    if (shell.isEmpty()) {
        shell = qEnvironmentVariable("SHELL");
    }
    if (shell.isEmpty() || !QFileInfo::exists(shell)) {
        shell = QStringLiteral("/bin/bash");
    }
    if (!QFileInfo::exists(shell)) {
        shell = QStringLiteral("/bin/sh");
    }

    struct winsize ws {};
    ws.ws_col = static_cast<unsigned short>(m_cols);
    ws.ws_row = static_cast<unsigned short>(m_rows);

    int masterFd = -1;
    int slaveFd = -1;
    if (::openpty(&masterFd, &slaveFd, nullptr, nullptr, &ws) != 0) {
        return false;
    }

    const QByteArray shellBytes = shell.toUtf8();
    const QString cwd = (!workingDir.isEmpty() && QFileInfo::exists(workingDir))
                            ? workingDir
                            : QDir::homePath();
    const QByteArray cwdBytes = cwd.toUtf8();

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(masterFd);
        ::close(slaveFd);
        return false;
    }

    if (pid == 0) {
        ::close(masterFd);
        ::setsid();
        ::ioctl(slaveFd, TIOCSCTTY, 0);

        ::dup2(slaveFd, STDIN_FILENO);
        ::dup2(slaveFd, STDOUT_FILENO);
        ::dup2(slaveFd, STDERR_FILENO);
        if (slaveFd > STDERR_FILENO) {
            ::close(slaveFd);
        }

        if (!cwdBytes.isEmpty()) {
            if (::chdir(cwdBytes.constData()) != 0) {
                // Keep inherited working directory if chdir fails
            }
        }
        ::setenv("TERM", "xterm-256color", 1);
        ::setenv("COLORTERM", "truecolor", 1);

        char* const argv[] = {const_cast<char*>(shellBytes.constData()), nullptr};
        ::execvp(shellBytes.constData(), argv);
        ::_exit(127);
    }

    ::close(slaveFd);
    const int flags = ::fcntl(masterFd, F_GETFL, 0);
    ::fcntl(masterFd, F_SETFL, flags | O_NONBLOCK);

    m_masterFd = masterFd;
    m_childPid = pid;
    m_running = true;
    m_bracketedPaste = false;
    m_title = QFileInfo(shell).fileName();

    m_readNotifier = new QSocketNotifier(m_masterFd, QSocketNotifier::Read, this);
    connect(m_readNotifier, &QSocketNotifier::activated, this, &PtySession::onMasterReadable);

    emit runningChanged();
    emit titleChanged();
    return true;
}

void PtySession::stop() {
    if (m_readNotifier != nullptr) {
        m_readNotifier->setEnabled(false);
        m_readNotifier->deleteLater();
        m_readNotifier = nullptr;
    }

    const pid_t child = m_childPid;
    if (child > 0) {
        ::kill(-child, SIGHUP);
        ::kill(child, SIGHUP);
    }

    if (m_masterFd >= 0) {
        ::close(m_masterFd);
        m_masterFd = -1;
    }

    if (child > 0) {
        if (!waitForExitPolling(child, 10, 15)) {
            ::kill(-child, SIGTERM);
            ::kill(child, SIGTERM);
            if (!waitForExitPolling(child, 6, 15)) {
                ::kill(-child, SIGKILL);
                ::kill(child, SIGKILL);
                int status = 0;
                ::waitpid(child, &status, 0);
            }
        }
        m_childPid = -1;
    }

    if (m_running) {
        m_running = false;
        emit runningChanged();
    }
    if (m_bracketedPaste) {
        m_bracketedPaste = false;
        emit bracketedPasteChanged();
    }
}

void PtySession::onMasterReadable() {
    if (m_masterFd < 0) {
        return;
    }
    char buf[8192];
    bool readAnything = false;
    while (true) {
        const ssize_t n = ::read(m_masterFd, buf, sizeof(buf));
        if (n > 0) {
            readAnything = true;
            processStreamBytes(QByteArray(buf, static_cast<int>(n)));
        } else if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
            if (m_readNotifier != nullptr) {
                m_readNotifier->setEnabled(false);
            }
            int status = 0;
            if (m_childPid > 0) {
                ::waitpid(m_childPid, &status, WNOHANG);
                m_childPid = -1;
            }
            m_running = false;
            emit runningChanged();
            emit exited(status);
            break;
        } else {
            break;
        }
    }
    if (readAnything) {
        emit outputChanged();
    }
}

void PtySession::handleCsiSequence(QChar finalChar) {
    if (finalChar == QLatin1Char('h') || finalChar == QLatin1Char('l')) {
        const bool enter = (finalChar == QLatin1Char('h'));
        if (m_csiBuffer == QLatin1String("?2004")) {
            if (m_bracketedPaste != enter) {
                m_bracketedPaste = enter;
                emit bracketedPasteChanged();
            }
            return;
        }
        if (m_csiBuffer == QLatin1String("?1049") ||
            m_csiBuffer == QLatin1String("?1047") ||
            m_csiBuffer == QLatin1String("?47")) {
            if (m_alternateScreen != enter) {
                m_alternateScreen = enter;
                if (enter) {
                    m_altBuffer.clear();
                    m_cursorCol = 0;
                    m_atLineStartAfterCr = false;
                }
                emit alternateScreenChanged();
            }
        }
        return;
    }

    QString& buf = activeBuffer();
    if (finalChar == QLatin1Char('J')) {
        if (m_csiBuffer == QLatin1String("2") || m_csiBuffer == QLatin1String("3")) {
            buf.clear();
            m_cursorCol = 0;
            m_atLineStartAfterCr = false;
        } else if (m_csiBuffer.isEmpty() || m_csiBuffer == QLatin1String("0")) {
            const qsizetype nl = buf.lastIndexOf(QLatin1Char('\n'));
            if (nl >= 0) {
                buf.truncate(nl + 1);
            } else {
                buf.clear();
            }
        }
    } else if (finalChar == QLatin1Char('K')) {
        if (m_atLineStartAfterCr || m_csiBuffer == QLatin1String("2")) {
            const qsizetype nl = buf.lastIndexOf(QLatin1Char('\n'));
            buf.truncate(nl >= 0 ? nl + 1 : 0);
            m_atLineStartAfterCr = false;
        }
    } else if ((finalChar == QLatin1Char('H') || finalChar == QLatin1Char('f')) && m_alternateScreen) {
        if (m_csiBuffer.isEmpty() || m_csiBuffer == QLatin1String("1;1")) {
            if (!buf.isEmpty() && !buf.endsWith(QLatin1Char('\n'))) {
                buf.append(QLatin1Char('\n'));
            }
            m_atLineStartAfterCr = false;
        }
    }
}

void PtySession::processStreamBytes(const QByteArray& raw) {
    const QString text = QString::fromUtf8(raw);
    for (const QChar ch : text) {
        const ushort code = ch.unicode();
        switch (m_parseState) {
        case ParseState::Normal: {
            QString& buf = activeBuffer();
            if (code == 0x1B) {
                m_parseState = ParseState::Escape;
            } else if (code == '\r') {
                m_atLineStartAfterCr = true;
                m_cursorCol = 0;
            } else if (code == '\n') {
                m_atLineStartAfterCr = false;
                m_cursorCol = 0;
                buf.append(QLatin1Char('\n'));
            } else if (code == '\b' || code == 0x7F) {
                if (!buf.isEmpty() && buf.back() != QLatin1Char('\n')) {
                    buf.chop(1);
                    m_cursorCol = std::max(0, m_cursorCol - 1);
                }
            } else if (code == '\a') {
                // Visual bell suppressed
            } else {
                if (m_atLineStartAfterCr) {
                    const qsizetype nl = buf.lastIndexOf(QLatin1Char('\n'));
                    buf.truncate(nl >= 0 ? nl + 1 : 0);
                    m_atLineStartAfterCr = false;
                }
                buf.append(ch);
                ++m_cursorCol;
            }
            break;
        }

        case ParseState::Escape:
            if (ch == QLatin1Char('[')) {
                m_csiBuffer.clear();
                m_parseState = ParseState::Csi;
            } else if (ch == QLatin1Char(']')) {
                m_oscBuffer.clear();
                m_parseState = ParseState::Osc;
            } else {
                m_parseState = ParseState::Normal;
            }
            break;

        case ParseState::Csi:
            if (code >= 0x40 && code <= 0x7E) {
                handleCsiSequence(ch);
                m_parseState = ParseState::Normal;
            } else {
                m_csiBuffer.append(ch);
            }
            break;

        case ParseState::Osc:
            if (code == 0x07) {
                const int semi = m_oscBuffer.indexOf(QLatin1Char(';'));
                if (semi > 0) {
                    const QString oscCode = m_oscBuffer.left(semi);
                    if (oscCode == QLatin1String("0") || oscCode == QLatin1String("2")) {
                        const QString newTitle = m_oscBuffer.mid(semi + 1).trimmed();
                        if (!newTitle.isEmpty() && m_title != newTitle) {
                            m_title = newTitle;
                            emit titleChanged();
                        }
                    }
                }
                m_parseState = ParseState::Normal;
            } else if (code == 0x1B) {
                m_parseState = ParseState::OscEscape;
            } else {
                m_oscBuffer.append(ch);
            }
            break;

        case ParseState::OscEscape:
            if (ch == QLatin1Char('\\')) {
                const int semi = m_oscBuffer.indexOf(QLatin1Char(';'));
                if (semi > 0) {
                    const QString oscCode = m_oscBuffer.left(semi);
                    if (oscCode == QLatin1String("0") || oscCode == QLatin1String("2")) {
                        const QString newTitle = m_oscBuffer.mid(semi + 1).trimmed();
                        if (!newTitle.isEmpty() && m_title != newTitle) {
                            m_title = newTitle;
                            emit titleChanged();
                        }
                    }
                }
                m_parseState = ParseState::Normal;
            } else {
                m_parseState = ParseState::Osc;
            }
            break;
        }
    }

    QString& buf = activeBuffer();
    if (buf.size() > kMaxBufferChars) {
        buf = buf.right(kMaxBufferChars - 8192);
    }
}

bool PtySession::sendRawBytes(const QByteArray& bytes) {
    if (!m_running || m_masterFd < 0 || bytes.isEmpty()) {
        return false;
    }

    qsizetype offset = 0;
    int waitAttempts = 0;
    constexpr int kMaxPollAttempts = 50;

    while (offset < bytes.size()) {
        const ssize_t written = ::write(
            m_masterFd,
            bytes.constData() + offset,
            static_cast<size_t>(bytes.size() - offset));
        if (written > 0) {
            offset += static_cast<qsizetype>(written);
            waitAttempts = 0;
            continue;
        }
        if (written < 0 && errno == EINTR) {
            continue;
        }
        if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            if (++waitAttempts > kMaxPollAttempts) {
                return false;
            }
            struct pollfd pfd {};
            pfd.fd = m_masterFd;
            pfd.events = POLLOUT;
            const int pr = ::poll(&pfd, 1, 100);
            if (pr < 0 && errno != EINTR) {
                return false;
            }
            continue;
        }
        return false;
    }
    return true;
}

bool PtySession::sendText(const QString& text) {
    return sendRawBytes(text.toUtf8());
}

bool PtySession::pasteText(const QString& text) {
    if (!m_running || m_masterFd < 0 || text.isEmpty()) {
        return false;
    }

    QString sanitized = text;
    sanitized.remove(QChar(0));
    sanitized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    sanitized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    if (sanitized.isEmpty()) {
        return false;
    }

    if (m_bracketedPaste) {
        // Prevent embedded bracketed-paste end/start markers from escaping the paste block.
        sanitized.remove(QStringLiteral("\x1b[200~"));
        sanitized.remove(QStringLiteral("\x1b[201~"));
        if (sanitized.isEmpty()) {
            return false;
        }
        const QByteArray payload = QByteArrayLiteral("\x1b[200~") +
                                   sanitized.toUtf8() +
                                   QByteArrayLiteral("\x1b[201~");
        return sendRawBytes(payload);
    }

    return sendRawBytes(sanitized.toUtf8());
}

void PtySession::resizePty(int cols, int rows) {
    const int clampedCols = std::clamp(cols, 20, 500);
    const int clampedRows = std::clamp(rows, 5, 200);
    if (clampedCols == m_cols && clampedRows == m_rows) {
        return;
    }
    m_cols = clampedCols;
    m_rows = clampedRows;

    if (m_masterFd < 0) {
        return;
    }
    struct winsize ws {};
    ws.ws_col = static_cast<unsigned short>(m_cols);
    ws.ws_row = static_cast<unsigned short>(m_rows);
    ::ioctl(m_masterFd, TIOCSWINSZ, &ws);
}

QByteArray PtySession::translateQtKey(int key, Qt::KeyboardModifiers mods, const QString& text) {
    if (mods.testFlag(Qt::ControlModifier)) {
        if (key >= Qt::Key_A && key <= Qt::Key_Z) {
            const char ctrlByte = static_cast<char>((key - Qt::Key_A) + 1);
            return QByteArray(1, ctrlByte);
        }
    }

    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        return QByteArrayLiteral("\r");
    case Qt::Key_Backspace:
        return QByteArrayLiteral("\x7f");
    case Qt::Key_Tab:
        return QByteArrayLiteral("\t");
    case Qt::Key_Escape:
        return QByteArrayLiteral("\x1b");
    case Qt::Key_Up:
        return QByteArrayLiteral("\x1b[A");
    case Qt::Key_Down:
        return QByteArrayLiteral("\x1b[B");
    case Qt::Key_Right:
        return QByteArrayLiteral("\x1b[C");
    case Qt::Key_Left:
        return QByteArrayLiteral("\x1b[D");
    case Qt::Key_Home:
        return QByteArrayLiteral("\x1b[H");
    case Qt::Key_End:
        return QByteArrayLiteral("\x1b[F");
    case Qt::Key_Delete:
        return QByteArrayLiteral("\x1b[3~");
    case Qt::Key_PageUp:
        return QByteArrayLiteral("\x1b[5~");
    case Qt::Key_PageDown:
        return QByteArrayLiteral("\x1b[6~");
    default:
        break;
    }

    return text.toUtf8();
}

}  // namespace nova::terminal
