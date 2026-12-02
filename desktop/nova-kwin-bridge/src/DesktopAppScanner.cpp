#include "nova/compositor/DesktopAppScanner.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>

namespace nova::compositor {

namespace {

bool isFieldCode(const QString& token) {
    return token.size() == 2 && token.startsWith(QLatin1Char('%'));
}

QString unquoteToken(QString token) {
    if (token.size() >= 2 &&
        ((token.startsWith(QLatin1Char('"')) && token.endsWith(QLatin1Char('"'))) ||
         (token.startsWith(QLatin1Char('\'')) && token.endsWith(QLatin1Char('\''))))) {
        return token.mid(1, token.size() - 2);
    }
    return token;
}

}  // namespace

QStringList DesktopAppScanner::splitAndCleanExec(const QString& execLine) {
    QStringList tokens;
    QString current;
    bool inSingle = false;
    bool inDouble = false;

    for (int i = 0; i < execLine.size(); ++i) {
        const QChar ch = execLine.at(i);
        if (ch == QLatin1Char('\\') && !inSingle && i + 1 < execLine.size()) {
            current.append(execLine.at(++i));
            continue;
        }
        if (ch == QLatin1Char('\'') && !inDouble) {
            inSingle = !inSingle;
            current.append(ch);
            continue;
        }
        if (ch == QLatin1Char('"') && !inSingle) {
            inDouble = !inDouble;
            current.append(ch);
            continue;
        }
        if (ch.isSpace() && !inSingle && !inDouble) {
            if (!current.isEmpty()) {
                const QString clean = unquoteToken(current);
                if (!isFieldCode(clean)) {
                    tokens.push_back(clean);
                }
                current.clear();
            }
            continue;
        }
        current.append(ch);
    }
    if (!current.isEmpty()) {
        const QString clean = unquoteToken(current);
        if (!isFieldCode(clean)) {
            tokens.push_back(clean);
        }
    }
    return tokens;
}

QString DesktopAppScanner::primaryCategory(const QString& categoriesField) {
    const QStringList cats = categoriesField.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString& cat : cats) {
        if (cat == QLatin1String("Development") || cat == QLatin1String("IDE")) {
            return QStringLiteral("Development");
        }
        if (cat == QLatin1String("Network") || cat == QLatin1String("WebBrowser")) {
            return QStringLiteral("Internet");
        }
        if (cat == QLatin1String("Settings") || cat == QLatin1String("System")) {
            return QStringLiteral("System");
        }
        if (cat == QLatin1String("Utility") || cat == QLatin1String("Accessories")) {
            return QStringLiteral("Utilities");
        }
        if (cat == QLatin1String("AudioVideo") || cat == QLatin1String("Graphics")) {
            return QStringLiteral("Media");
        }
    }
    return QStringLiteral("Applications");
}

bool DesktopAppScanner::parseDesktopFileContent(const QString& desktopId,
                                                const QString& content,
                                                DesktopApplicationEntry& outEntry) {
    bool inDesktopEntry = false;
    QString type;
    QString name;
    QString execLine;
    QString icon;
    QString categories;
    bool noDisplay = false;
    bool hidden = false;
    bool terminal = false;

    const QStringList lines = content.split(QLatin1Char('\n'));
    for (const QString& rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            inDesktopEntry = (line == QLatin1String("[Desktop Entry]"));
            continue;
        }
        if (!inDesktopEntry) {
            continue;
        }
        const int eqIdx = line.indexOf(QLatin1Char('='));
        if (eqIdx <= 0) {
            continue;
        }
        const QString key = line.left(eqIdx).trimmed();
        const QString val = line.mid(eqIdx + 1).trimmed();

        if (key == QLatin1String("Type")) {
            type = val;
        } else if (key == QLatin1String("Name")) {
            name = val;
        } else if (key == QLatin1String("Exec")) {
            execLine = val;
        } else if (key == QLatin1String("Icon")) {
            icon = val;
        } else if (key == QLatin1String("Categories")) {
            categories = val;
        } else if (key == QLatin1String("NoDisplay")) {
            noDisplay = (val.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
        } else if (key == QLatin1String("Hidden")) {
            hidden = (val.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
        } else if (key == QLatin1String("Terminal")) {
            terminal = (val.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
        }
    }

    if (type != QLatin1String("Application") || noDisplay || hidden || name.isEmpty() || execLine.isEmpty()) {
        return false;
    }

    QStringList execTokens = splitAndCleanExec(execLine);
    if (execTokens.isEmpty()) {
        return false;
    }

    outEntry.id = desktopId;
    outEntry.name = name;
    outEntry.category = primaryCategory(categories);
    outEntry.execProgram = execTokens.takeFirst();
    outEntry.execArgs = execTokens;
    outEntry.iconName = icon;
    outEntry.terminal = terminal;
    outEntry.nativeNova = false;
    return true;
}

QVector<DesktopApplicationEntry> DesktopAppScanner::scanSystemApplications(const QStringList& extraSearchDirs) {
    QVector<DesktopApplicationEntry> results;
    QSet<QString> seenIds;

    QStringList searchDirs = extraSearchDirs;
    if (searchDirs.isEmpty()) {
        searchDirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    }

    for (const QString& dirPath : searchDirs) {
        QDir dir(dirPath);
        if (!dir.exists()) {
            continue;
        }
        QDirIterator it(dirPath, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString filePath = it.next();
            const QString relId = dir.relativeFilePath(filePath);
            if (seenIds.contains(relId)) {
                continue;
            }
            QFile f(filePath);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                continue;
            }
            DesktopApplicationEntry entry;
            if (parseDesktopFileContent(relId, QTextStream(&f).readAll(), entry)) {
                seenIds.insert(relId);
                results.push_back(entry);
            }
        }
    }
    return results;
}

}  // namespace nova::compositor
