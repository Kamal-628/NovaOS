#include "nova/appkit/NovaRuntimePaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <sys/file.h>
#include <sys/stat.h>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <utility>

namespace nova::appkit {

namespace {

bool isExecutableFile(const QFileInfo& info) {
    return info.exists() && info.isFile() && info.isExecutable();
}

bool isSafeRelativeBinaryName(const QString& binaryName) {
    return !binaryName.isEmpty() &&
           binaryName != QLatin1String(".") &&
           binaryName != QLatin1String("..") &&
           !binaryName.contains(QLatin1Char('/')) &&
           !binaryName.contains(QLatin1Char('\\'));
}

bool isSafeSubdir(const QString& subdir) {
    if (subdir.isEmpty() || subdir.startsWith(QLatin1Char('/')) || subdir.contains(QLatin1Char('\\'))) {
        return false;
    }
    const QStringList parts = subdir.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    return !parts.isEmpty() && !parts.contains(QStringLiteral(".")) && !parts.contains(QStringLiteral(".."));
}

}  // namespace

QString resolveNovaExecutable(const QString& binaryName,
                              const QString& overridePath,
                              const QString& devFallbackPath) {
    if (!isSafeRelativeBinaryName(binaryName)) {
        return {};
    }

    if (!overridePath.isEmpty()) {
        const QFileInfo overrideInfo(overridePath);
        if (isExecutableFile(overrideInfo)) {
            return overrideInfo.absoluteFilePath();
        }
    }

    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        const QFileInfo adjInfo(QDir(appDir).filePath(binaryName));
        if (isExecutableFile(adjInfo)) {
            return adjInfo.absoluteFilePath();
        }
    }

    const QString onPath = QStandardPaths::findExecutable(binaryName);
    if (!onPath.isEmpty()) {
        const QFileInfo pathInfo(onPath);
        if (isExecutableFile(pathInfo)) {
            return pathInfo.absoluteFilePath();
        }
    }

#ifdef NOVA_INSTALL_BINDIR
    const QFileInfo instInfo(QDir(QStringLiteral(NOVA_INSTALL_BINDIR)).filePath(binaryName));
    if (isExecutableFile(instInfo)) {
        return instInfo.absoluteFilePath();
    }
#endif

    const QFileInfo usrBinInfo(QStringLiteral("/usr/bin/%1").arg(binaryName));
    if (isExecutableFile(usrBinInfo)) {
        return usrBinInfo.absoluteFilePath();
    }

    if (!devFallbackPath.isEmpty()) {
        const QFileInfo devInfo(devFallbackPath);
        if (isExecutableFile(devInfo)) {
            return devInfo.absoluteFilePath();
        }
    }

    return {};
}

QStringList resolveNovaDataDirs(const QString& subdir, const QString& devFallbackDir) {
    if (!isSafeSubdir(subdir)) {
        return {};
    }

    QStringList dirs;
    auto addUnique = [&dirs](const QString& path) {
        if (!path.isEmpty()) {
            const QString clean = QDir::cleanPath(path);
            if (!dirs.contains(clean)) {
                dirs.push_back(clean);
            }
        }
    };

    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        addUnique(QDir(appDir).filePath(QStringLiteral("../share/novaos/%1").arg(subdir)));
    }

#ifdef NOVA_INSTALL_DATADIR
    addUnique(QDir(QStringLiteral(NOVA_INSTALL_DATADIR)).filePath(QStringLiteral("novaos/%1").arg(subdir)));
#endif

    addUnique(QStringLiteral("/usr/share/novaos/%1").arg(subdir));

    if (!devFallbackDir.isEmpty()) {
        addUnique(devFallbackDir);
    }

    return dirs;
}

PrivateRuntimeLock::PrivateRuntimeLock(int fd, QString lockPath) noexcept
    : m_fd(fd), m_lockPath(std::move(lockPath)) {}

PrivateRuntimeLock::~PrivateRuntimeLock() {
    release();
}

PrivateRuntimeLock::PrivateRuntimeLock(PrivateRuntimeLock&& other) noexcept
    : m_fd(std::exchange(other.m_fd, -1)), m_lockPath(std::move(other.m_lockPath)) {}

PrivateRuntimeLock& PrivateRuntimeLock::operator=(PrivateRuntimeLock&& other) noexcept {
    if (this != &other) {
        release();
        m_fd = std::exchange(other.m_fd, -1);
        m_lockPath = std::move(other.m_lockPath);
    }
    return *this;
}

void PrivateRuntimeLock::release() noexcept {
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
}

namespace {

bool validateDirStat(const struct stat& st,
                     const QString& dirPath,
                     const uid_t expectedUid,
                     QString& errorOut) {
    if (!S_ISDIR(st.st_mode)) {
        errorOut = QStringLiteral("Runtime directory must be a real directory (not a symlink): %1")
                       .arg(dirPath);
        return false;
    }
    if (st.st_uid != expectedUid) {
        errorOut =
            QStringLiteral("Runtime directory '%1' is not owned by the current user.").arg(dirPath);
        return false;
    }
    if ((st.st_mode & (S_IRWXG | S_IRWXO)) != 0) {
        errorOut = QStringLiteral(
                       "Runtime directory '%1' has unsafe group/other permissions (expected 0700).")
                       .arg(dirPath);
        return false;
    }
    return true;
}

int openPrivateOwnerDirFd(const QString& dirPath, const uid_t expectedUid, QString& errorOut) {
    const QByteArray encoded = QFile::encodeName(dirPath);
    const int fd = ::open(encoded.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        if (errno == ELOOP || errno == ENOTDIR) {
            errorOut =
                QStringLiteral("Runtime directory must be a real directory (not a symlink): %1")
                    .arg(dirPath);
        } else {
            errorOut =
                QStringLiteral("Runtime directory does not exist or is unreadable: %1").arg(dirPath);
        }
        return -1;
    }
    struct stat st {};
    if (::fstat(fd, &st) != 0 || !validateDirStat(st, dirPath, expectedUid, errorOut)) {
        if (errorOut.isEmpty()) {
            errorOut =
                QStringLiteral("Runtime directory does not exist or is unreadable: %1").arg(dirPath);
        }
        ::close(fd);
        return -1;
    }
    return fd;
}

int openOrCreatePrivateSubdirFd(int parentFd,
                                const char* subName,
                                const QString& fullPath,
                                const uid_t expectedUid,
                                QString& errorOut) {
    if (::mkdirat(parentFd, subName, 0700) != 0 && errno != EEXIST) {
        errorOut =
            QStringLiteral("Failed to create private runtime directory '%1'.").arg(fullPath);
        return -1;
    }
    const int subFd =
        ::openat(parentFd, subName, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (subFd < 0) {
        if (errno == ELOOP || errno == ENOTDIR) {
            errorOut =
                QStringLiteral("Runtime directory must be a real directory (not a symlink): %1")
                    .arg(fullPath);
        } else {
            errorOut =
                QStringLiteral("Failed to open private runtime directory '%1'.").arg(fullPath);
        }
        return -1;
    }
    struct stat st {};
    if (::fstat(subFd, &st) != 0 || !validateDirStat(st, fullPath, expectedUid, errorOut)) {
        if (errorOut.isEmpty()) {
            errorOut =
                QStringLiteral("Failed to stat private runtime directory '%1'.").arg(fullPath);
        }
        ::close(subFd);
        return -1;
    }
    return subFd;
}

}  // namespace

bool acquirePrivateRuntimeLock(const QString& lockName,
                               std::unique_ptr<PrivateRuntimeLock>& lockOut,
                               bool& alreadyRunningOut,
                               QString& errorOut) {
    lockOut.reset();
    alreadyRunningOut = false;
    errorOut.clear();

    if (lockName.isEmpty() || lockName == QLatin1String(".") || lockName == QLatin1String("..") ||
        lockName.contains(QLatin1Char('/')) || lockName.contains(QLatin1Char('\\')) ||
        lockName.contains(QLatin1Char('\0'))) {
        errorOut = QStringLiteral("Invalid daemon lock filename '%1'.").arg(lockName);
        return false;
    }

    const QString runtimeDirRaw = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (runtimeDirRaw.isEmpty() || !runtimeDirRaw.startsWith(QLatin1Char('/')) ||
        runtimeDirRaw.contains(QLatin1String(".."))) {
        errorOut = QStringLiteral(
            "XDG_RUNTIME_DIR is unset or invalid; refusing unsafe /tmp lock fallback.");
        return false;
    }

    const QString cleanRt = QDir::cleanPath(runtimeDirRaw);
    if (cleanRt == QLatin1String("/") || cleanRt == QLatin1String("/tmp") ||
        cleanRt == QLatin1String("/var/tmp")) {
        errorOut = QStringLiteral(
            "XDG_RUNTIME_DIR '%1' points to shared root/temp directory; refusing unsafe lock location.")
                       .arg(cleanRt);
        return false;
    }

    const uid_t myUid = ::geteuid();
    const int rtFd = openPrivateOwnerDirFd(cleanRt, myUid, errorOut);
    if (rtFd < 0) {
        return false;
    }

    const QString privDir = QDir(cleanRt).filePath(QStringLiteral("novaos"));
    const int privFd = openOrCreatePrivateSubdirFd(rtFd, "novaos", privDir, myUid, errorOut);
    ::close(rtFd);
    if (privFd < 0) {
        return false;
    }

    const QString lockFileName = QStringLiteral("%1.lock").arg(lockName);
    const QByteArray lockFileEncoded = QFile::encodeName(lockFileName);
    const QString lockPath = QDir(privDir).filePath(lockFileName);

    // Anchor lock creation inside privFd with O_NOFOLLOW|O_CLOEXEC and lock via kernel flock(2).
    // Never unlink the lock file so inode identity stays stable across contention and crash recovery.
    const int lockFd = ::openat(
        privFd, lockFileEncoded.constData(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    ::close(privFd);
    if (lockFd < 0) {
        errorOut = QStringLiteral("Failed to open runtime lock '%1'.").arg(lockPath);
        return false;
    }

    struct stat lockSt {};
    if (::fstat(lockFd, &lockSt) != 0 || !S_ISREG(lockSt.st_mode) || lockSt.st_uid != myUid) {
        ::close(lockFd);
        errorOut = QStringLiteral("Runtime lock '%1' is not an owned regular file.").arg(lockPath);
        return false;
    }

    while (::flock(lockFd, LOCK_EX | LOCK_NB) != 0) {
        if (errno == EINTR) {
            continue;
        }
        if (errno == EWOULDBLOCK || errno == EAGAIN) {
            alreadyRunningOut = true;
            errorOut = QStringLiteral("Daemon instance lock already held at '%1'.").arg(lockPath);
        } else {
            errorOut = QStringLiteral("Failed to acquire runtime lock '%1'.").arg(lockPath);
        }
        ::close(lockFd);
        return false;
    }

    // Record current PID only as diagnostic metadata while holding LOCK_EX.
    if (::ftruncate(lockFd, 0) == 0) {
        const QByteArray pidLine =
            QByteArray::number(static_cast<qint64>(::getpid())) + '\n';
        const ssize_t ignored = ::write(lockFd, pidLine.constData(), static_cast<size_t>(pidLine.size()));
        (void)ignored;
    }

    lockOut = std::make_unique<PrivateRuntimeLock>(lockFd, lockPath);
    return true;
}

}  // namespace nova::appkit
