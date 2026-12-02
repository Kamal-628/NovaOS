#include "nova/appkit/NovaRuntimePaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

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

}  // namespace nova::appkit
