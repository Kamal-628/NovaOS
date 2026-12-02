#pragma once

#include <QObject>
#include <QString>

namespace nova::compositor {

/**
 * @brief Probes and communicates with an active KWin session over D-Bus
 *        (`org.kde.KWin`), degrading safely when KWin is not running.
 */
class KWinDBusClient : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool kwinAvailable READ isKWinAvailable NOTIFY availabilityChanged)
    Q_PROPERTY(QString backendName READ backendName NOTIFY availabilityChanged)
    Q_PROPERTY(int currentKWinDesktop READ currentKWinDesktop NOTIFY availabilityChanged)

public:
    explicit KWinDBusClient(QObject* parent = nullptr);

    bool isKWinAvailable() const noexcept;
    QString backendName() const;
    int currentKWinDesktop() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE bool setCurrentDesktop(int desktopNumber);
    Q_INVOKABLE bool nextDesktop();
    Q_INVOKABLE bool previousDesktop();
    Q_INVOKABLE bool toggleOverviewEffect();
    Q_INVOKABLE QString querySupportInformation() const;

signals:
    void availabilityChanged();

private:
    bool m_kwinAvailable = false;
};

}  // namespace nova::compositor
