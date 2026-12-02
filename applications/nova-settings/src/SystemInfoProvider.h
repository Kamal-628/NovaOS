#pragma once

#include <QObject>
#include <QString>

namespace nova::settings {

/**
 * @brief Reads real host OS, kernel, architecture, and Qt runtime metadata.
 */
class SystemInfoProvider : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString osPrettyName READ osPrettyName CONSTANT)
    Q_PROPERTY(QString kernelVersion READ kernelVersion CONSTANT)
    Q_PROPERTY(QString architecture READ architecture CONSTANT)
    Q_PROPERTY(QString hostName READ hostName CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)

public:
    explicit SystemInfoProvider(QObject* parent = nullptr);

    QString osPrettyName() const;
    QString kernelVersion() const;
    QString architecture() const;
    QString hostName() const;
    QString qtVersion() const;

    static QString parseOsPrettyName(const QString& osReleaseContent);
};

}  // namespace nova::settings
