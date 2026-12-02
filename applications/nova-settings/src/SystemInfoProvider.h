#pragma once

#include <QObject>
#include <QString>

#include "nova/compositor/DisplayModel.h"

namespace nova::settings {

/**
 * @brief Reads real host OS, kernel, architecture, Qt runtime, and display metadata,
 *        and optionally synchronizes appearance changes with `org.novaos.Shell1`.
 */
class SystemInfoProvider : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString osPrettyName READ osPrettyName CONSTANT)
    Q_PROPERTY(QString kernelVersion READ kernelVersion CONSTANT)
    Q_PROPERTY(QString architecture READ architecture CONSTANT)
    Q_PROPERTY(QString hostName READ hostName CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString waylandDisplay READ waylandDisplay CONSTANT)
    Q_PROPERTY(nova::compositor::DisplayModel* displayModel READ displayModel CONSTANT)

public:
    explicit SystemInfoProvider(QObject* parent = nullptr);

    QString osPrettyName() const;
    QString kernelVersion() const;
    QString architecture() const;
    QString hostName() const;
    QString qtVersion() const;
    QString waylandDisplay() const;
    nova::compositor::DisplayModel* displayModel() noexcept;

    Q_INVOKABLE void syncDarkModeToShell(bool dark);
    Q_INVOKABLE void syncGlassOpacityToShell(qreal opacity);
    Q_INVOKABLE void syncAccentColorToShell(const QString& hexColor);
    Q_INVOKABLE void syncReducedMotionToShell(bool reduced);
    Q_INVOKABLE void syncDockMagnificationToShell(bool enabled);
    Q_INVOKABLE void syncUiScaleToShell(qreal scale);

    static QString parseOsPrettyName(const QString& osReleaseContent);

private:
    nova::compositor::DisplayModel m_displayModel;
};

}  // namespace nova::settings
