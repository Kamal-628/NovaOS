#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace nova::compositor {

struct DesktopApplicationEntry {
    QString id;
    QString name;
    QString category;
    QString execProgram;
    QStringList execArgs;
    QString iconName;
    bool terminal = false;
    bool nativeNova = false;
};

/**
 * @brief Scans XDG `.desktop` entries and strips field codes (`%u`, `%F`, etc.).
 */
class DesktopAppScanner {
public:
    static QVector<DesktopApplicationEntry> scanSystemApplications(const QStringList& extraSearchDirs = {});

    static bool parseDesktopFileContent(const QString& desktopId,
                                        const QString& content,
                                        DesktopApplicationEntry& outEntry);

    static QStringList splitAndCleanExec(const QString& execLine);
    static QString primaryCategory(const QString& categoriesField);
};

}  // namespace nova::compositor
