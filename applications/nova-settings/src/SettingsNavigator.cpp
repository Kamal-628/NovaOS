#include "SettingsNavigator.h"

namespace nova::settings {

SettingsNavigator::SettingsNavigator(QObject* parent) : QObject(parent) {}

int SettingsNavigator::tabIndexForKey(const QString& pageKey) {
    const QString key = pageKey.trimmed().toLower();
    if (key == QLatin1String("appearance") || key == QLatin1String("theme")) return 0;
    if (key == QLatin1String("displays") || key == QLatin1String("display")) return 1;
    if (key == QLatin1String("network") || key == QLatin1String("wifi")) return 2;
    if (key == QLatin1String("bluetooth")) return 3;
    if (key == QLatin1String("sound") || key == QLatin1String("audio")) return 4;
    if (key == QLatin1String("keyboard") || key == QLatin1String("shortcuts")) return 5;
    if (key == QLatin1String("mouse") || key == QLatin1String("touchpad")) return 6;
    if (key == QLatin1String("notifications")) return 7;
    if (key == QLatin1String("power") || key == QLatin1String("battery")) return 8;
    if (key == QLatin1String("privacy")) return 9;
    if (key == QLatin1String("security") || key == QLatin1String("firewall")) return 10;
    if (key == QLatin1String("users") || key == QLatin1String("accounts")) return 11;
    if (key == QLatin1String("storage")) return 12;
    if (key == QLatin1String("about") || key == QLatin1String("system") || key == QLatin1String("system-info")) return 13;
    if (key == QLatin1String("updates") || key == QLatin1String("recovery")) return 14;
    if (key == QLatin1String("wallpaper") || key == QLatin1String("background")) return 15;
    return 0;
}

int SettingsNavigator::requestedTab() const noexcept {
    return m_requestedTab;
}

void SettingsNavigator::openPage(const QString& pageKey) {
    const int idx = tabIndexForKey(pageKey);
    m_requestedTab = idx;
    emit requestedTabChanged();
}

}  // namespace nova::settings
