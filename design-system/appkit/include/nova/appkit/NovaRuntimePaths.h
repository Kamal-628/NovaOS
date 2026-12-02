#pragma once

#include <QString>
#include <QStringList>

namespace nova::appkit {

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

}  // namespace nova::appkit
