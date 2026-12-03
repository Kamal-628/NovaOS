#pragma once

#include <QObject>
#include <QSocketNotifier>
#include <QString>

namespace nova::terminal {

/**
 * @brief Real Linux pseudo-terminal (PTY) child shell session using `<pty.h>`.
 */
class PtySession : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool running READ isRunning NOTIFY runningChanged)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString outputText READ outputText NOTIFY outputChanged)
    Q_PROPERTY(bool alternateScreen READ isAlternateScreen NOTIFY alternateScreenChanged)
    Q_PROPERTY(bool bracketedPaste READ isBracketedPaste NOTIFY bracketedPasteChanged)
    Q_PROPERTY(int pid READ pid NOTIFY runningChanged)

public:
    explicit PtySession(QObject* parent = nullptr);
    ~PtySession() override;

    bool start(const QString& workingDir = QString(), const QString& shellOverride = QString());
    void stop();

    bool isRunning() const noexcept { return m_running; }
    QString title() const noexcept { return m_title; }
    QString outputText() const noexcept { return m_alternateScreen ? m_altBuffer : m_primaryBuffer; }
    bool isAlternateScreen() const noexcept { return m_alternateScreen; }
    bool isBracketedPaste() const noexcept { return m_bracketedPaste; }
    int pid() const noexcept { return static_cast<int>(m_childPid); }
    int columns() const noexcept { return m_cols; }
    int rows() const noexcept { return m_rows; }

    bool sendRawBytes(const QByteArray& bytes);
    bool sendText(const QString& text);
    bool pasteText(const QString& text);
    void resizePty(int cols, int rows);
    void processStreamBytes(const QByteArray& raw);

    static QByteArray translateQtKey(int key, Qt::KeyboardModifiers mods, const QString& text);

signals:
    void runningChanged();
    void titleChanged();
    void outputChanged();
    void alternateScreenChanged();
    void bracketedPasteChanged();
    void exited(int status);

private slots:
    void onMasterReadable();

private:
    QString& activeBuffer() noexcept { return m_alternateScreen ? m_altBuffer : m_primaryBuffer; }
    void handleCsiSequence(QChar finalChar);

    enum class ParseState {
        Normal,
        Escape,
        Csi,
        Osc,
        OscEscape
    };

    int m_masterFd = -1;
    pid_t m_childPid = -1;
    bool m_running = false;
    bool m_alternateScreen = false;
    bool m_bracketedPaste = false;
    int m_cols = 100;
    int m_rows = 30;
    int m_cursorCol = 0;
    bool m_atLineStartAfterCr = false;
    QSocketNotifier* m_readNotifier = nullptr;
    QString m_title{QStringLiteral("bash")};
    QString m_primaryBuffer;
    QString m_altBuffer;
    ParseState m_parseState = ParseState::Normal;
    QString m_oscBuffer;
    QString m_csiBuffer;
};

}  // namespace nova::terminal
