#pragma once

#include <QObject>
#include <QString>

namespace nova::settings {

/**
 * @brief Routes CLI (`--page <key>`) and D-Bus (`org.novaos.Settings1.openPage`) page
 *        requests so Nova Shell focuses existing System Settings instead of spawning duplicates.
 */
class SettingsNavigator : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.novaos.Settings1")

    Q_PROPERTY(int requestedTab READ requestedTab NOTIFY requestedTabChanged)

public:
    explicit SettingsNavigator(QObject* parent = nullptr);

    static int tabIndexForKey(const QString& pageKey);
    int requestedTab() const noexcept;

    Q_INVOKABLE void openPage(const QString& pageKey);

signals:
    void requestedTabChanged();

private:
    int m_requestedTab = 0;
};

}  // namespace nova::settings
