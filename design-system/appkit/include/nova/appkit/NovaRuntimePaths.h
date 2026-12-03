#pragma once

#include <QString>
#include <QStringList>

#include <memory>

namespace nova::appkit {

/**
 * @brief RAII OS-level exclusive flock(2) handle for daemon single-instance locking.
 *        Bound to an open file descriptor (O_NOFOLLOW | O_CLOEXEC) rather than a PID file,
 *        eliminating stale-lock timeout lockouts, corrupt-lockfile lockouts, PID reuse races,
 *        and lock-file unlink races.
 */
class PrivateRuntimeLock {
public:
    PrivateRuntimeLock() = default;
    explicit PrivateRuntimeLock(int fd, QString lockPath) noexcept;
    ~PrivateRuntimeLock();

    PrivateRuntimeLock(const PrivateRuntimeLock&) = delete;
    PrivateRuntimeLock& operator=(const PrivateRuntimeLock&) = delete;
    PrivateRuntimeLock(PrivateRuntimeLock&& other) noexcept;
    PrivateRuntimeLock& operator=(PrivateRuntimeLock&& other) noexcept;

    bool isValid() const noexcept { return m_fd >= 0; }
    QString lockPath() const { return m_lockPath; }

private:
    void release() noexcept;

    int m_fd = -1;
    QString m_lockPath;
};

/**
 * @brief Resolves a Nova OS helper or daemon executable using runtime-first discovery:
 *        explicit override -> executable directory -> $PATH -> installed bindir -> optional dev fallback.
 */
QString resolveNovaExecutable(const QString& binaryName,
                              const QString& overridePath = QString(),
                              const QString& devFallbackPath = QString());

/**
 * @brief Returns candidate asset directories for a Nova OS data subdirectory
 *        (e.g., "wallpapers") using relocatable prefix, standard /usr/share/novaos,
 *        and optional dev-tree fallback.
 */
QStringList resolveNovaDataDirs(const QString& subdir,
                                const QString& devFallbackDir = QString());

/**
 * @brief Acquires an exclusive OS-level flock(2) inside a verified private
 *        $XDG_RUNTIME_DIR/novaos directory (mode 0700, owned by effective UID).
 *        Never falls back to shared /tmp.
 */
bool acquirePrivateRuntimeLock(const QString& lockName,
                               std::unique_ptr<PrivateRuntimeLock>& lockOut,
                               bool& alreadyRunningOut,
                               QString& errorOut);

}  // namespace nova::appkit
