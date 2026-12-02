#include "SystemBackend.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTextStream>

#include <pwd.h>
#include <unistd.h>

namespace nova::settings {

SystemBackend::SystemBackend(QObject* parent) : QObject(parent) {
    probeAccountsAndHardware();
    refreshAll();
}

QString SystemBackend::runReadCommand(const QString& program, const QStringList& args, int* exitCode) {
    const QString bin = QStandardPaths::findExecutable(program);
    if (bin.isEmpty()) {
        if (exitCode != nullptr) *exitCode = -1;
        return {};
    }
    QProcess proc;
    proc.start(bin, args);
    if (!proc.waitForFinished(2500)) {
        proc.kill();
        proc.waitForFinished(500);
        if (exitCode != nullptr) *exitCode = -2;
        return {};
    }
    if (exitCode != nullptr) *exitCode = proc.exitCode();
    return QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
}

void SystemBackend::setActionMessage(const QString& msg) {
    m_lastActionMessage = msg;
    emit actionMessageChanged();
}

void SystemBackend::refreshAll() {
    probeNetwork();
    probeBluetooth();
    probeAudio();
    probeInputAndKeyboard();
    probePower();
    probeSecurityAndPrivacy();
    probeStorage();
    probeUpdates();
    emit refreshed();
}

void SystemBackend::probeNetwork() {
    m_networkDevices.clear();
    m_wifiNetworks.clear();
    m_networkAvailable = false;
    m_wifiEnabled = false;

    const QDBusConnection sysBus = QDBusConnection::systemBus();
    if (sysBus.isConnected()) {
        QDBusInterface nm(QStringLiteral("org.freedesktop.NetworkManager"),
                          QStringLiteral("/org/freedesktop/NetworkManager"),
                          QStringLiteral("org.freedesktop.NetworkManager"),
                          sysBus);
        if (nm.isValid()) {
            m_networkAvailable = true;
            m_wifiEnabled = nm.property("WirelessEnabled").toBool();
            const uint state = nm.property("State").toUInt();
            m_networkSummary = (state >= 60)
                                   ? QStringLiteral("NetworkManager active · Connected")
                                   : QStringLiteral("NetworkManager active · Disconnected");
        }
    }

    int code = -1;
    const QString devs = runReadCommand(QStringLiteral("nmcli"),
                                        {QStringLiteral("-t"), QStringLiteral("-f"),
                                         QStringLiteral("DEVICE,TYPE,STATE,CONNECTION"), QStringLiteral("device")},
                                        &code);
    if (code == 0 && !devs.isEmpty()) {
        m_networkAvailable = true;
        m_networkDevices = devs.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        if (m_networkSummary.isEmpty()) {
            m_networkSummary = QStringLiteral("NetworkManager CLI active");
        }
    }

    const QString wifis = runReadCommand(QStringLiteral("nmcli"),
                                         {QStringLiteral("-t"), QStringLiteral("-f"),
                                          QStringLiteral("ACTIVE,SSID,SIGNAL,SECURITY"),
                                          QStringLiteral("dev"), QStringLiteral("wifi")},
                                         &code);
    if (code == 0 && !wifis.isEmpty()) {
        m_wifiNetworks = wifis.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    }

    if (!m_networkAvailable) {
        m_networkSummary = QStringLiteral("NetworkManager unavailable in this environment");
    }
}

void SystemBackend::probeBluetooth() {
    m_bluetoothDevices.clear();
    m_bluetoothAvailable = false;
    m_bluetoothPowered = false;

    const QDBusConnection sysBus = QDBusConnection::systemBus();
    if (sysBus.isConnected() && sysBus.interface() != nullptr &&
        sysBus.interface()->isServiceRegistered(QStringLiteral("org.bluez")).value()) {
        m_bluetoothAvailable = true;
        QDBusInterface adapter(QStringLiteral("org.bluez"),
                               QStringLiteral("/org/bluez/hci0"),
                               QStringLiteral("org.bluez.Adapter1"),
                               sysBus);
        if (adapter.isValid()) {
            m_bluetoothPowered = adapter.property("Powered").toBool();
            m_bluetoothSummary = m_bluetoothPowered
                                     ? QStringLiteral("BlueZ adapter hci0 powered on")
                                     : QStringLiteral("BlueZ adapter hci0 powered off");
        } else {
            m_bluetoothSummary = QStringLiteral("BlueZ active · no hci0 hardware detected");
        }
    }

    int code = -1;
    const QString btDevs = runReadCommand(QStringLiteral("bluetoothctl"), {QStringLiteral("devices")}, &code);
    if (code == 0 && !btDevs.isEmpty()) {
        m_bluetoothAvailable = true;
        m_bluetoothDevices = btDevs.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    }

    if (!m_bluetoothAvailable) {
        m_bluetoothSummary = QStringLiteral("Bluetooth service (org.bluez) unavailable in this environment");
    }
}

void SystemBackend::probeAudio() {
    m_audioSinks.clear();
    m_audioAvailable = false;
    m_audioVolumePercent = 0;
    m_audioMuted = false;

    int code = -1;
    const QString sinks = runReadCommand(QStringLiteral("pactl"), {QStringLiteral("list"), QStringLiteral("sinks"), QStringLiteral("short")}, &code);
    if (code == 0) {
        m_audioAvailable = true;
        m_audioSinks = sinks.split(QLatin1Char('\n'), Qt::SkipEmptyParts);

        const QString volOut = runReadCommand(QStringLiteral("pactl"),
                                              {QStringLiteral("get-sink-volume"), QStringLiteral("@DEFAULT_SINK@")});
        const QRegularExpression re(QStringLiteral("(\\d+)%"));
        const auto match = re.match(volOut);
        if (match.hasMatch()) {
            m_audioVolumePercent = match.captured(1).toInt();
        }
        const QString muteOut = runReadCommand(QStringLiteral("pactl"),
                                               {QStringLiteral("get-sink-mute"), QStringLiteral("@DEFAULT_SINK@")});
        m_audioMuted = muteOut.contains(QStringLiteral("yes"), Qt::CaseInsensitive);
        m_audioSummary = QStringLiteral("PipeWire/PulseAudio active (%1 sinks)").arg(m_audioSinks.size());
        return;
    }

    const QString wpOut = runReadCommand(QStringLiteral("wpctl"), {QStringLiteral("get-volume"), QStringLiteral("@DEFAULT_AUDIO_SINK@")}, &code);
    if (code == 0 && !wpOut.isEmpty()) {
        m_audioAvailable = true;
        m_audioSummary = QStringLiteral("WirePlumber active · %1").arg(wpOut);
        m_audioMuted = wpOut.contains(QStringLiteral("MUTED"));
        const QRegularExpression re(QStringLiteral("([0-9]+\\.[0-9]+)"));
        const auto m = re.match(wpOut);
        if (m.hasMatch()) {
            m_audioVolumePercent = qRound(m.captured(1).toDouble() * 100.0);
        }
        return;
    }

    m_audioSummary = QStringLiteral("Audio server (PipeWire/PulseAudio socket) unavailable in this environment");
}

QStringList SystemBackend::parseInputDeviceNames(const QString& procBusInput) {
    QStringList names;
    for (const QString& line : procBusInput.split(QLatin1Char('\n'))) {
        if (line.startsWith(QLatin1String("N: Name="))) {
            QString name = line.mid(8).trimmed();
            if (name.startsWith(QLatin1Char('"')) && name.endsWith(QLatin1Char('"'))) {
                name = name.mid(1, name.size() - 2);
            }
            if (!name.isEmpty() && !names.contains(name)) {
                names.push_back(name);
            }
        }
    }
    return names;
}

void SystemBackend::probeInputAndKeyboard() {
    m_keyboardLayout = QStringLiteral("us (default)");
    int code = -1;
    const QString xkb = runReadCommand(QStringLiteral("setxkbmap"), {QStringLiteral("-query")}, &code);
    if (code == 0 && !xkb.isEmpty()) {
        for (const QString& line : xkb.split(QLatin1Char('\n'))) {
            if (line.startsWith(QLatin1String("layout:"))) {
                m_keyboardLayout = line.mid(7).trimmed();
                break;
            }
        }
    }

    m_inputDevices.clear();
    QFile inputFile(QStringLiteral("/proc/bus/input/devices"));
    if (inputFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_inputDevices = parseInputDeviceNames(QTextStream(&inputFile).readAll());
    }
    if (m_inputDevices.isEmpty()) {
        m_inputDevices = {QStringLiteral("Input device enumeration restricted or no /proc/bus/input/devices entries")};
    }
}

void SystemBackend::probePower() {
    m_batteryPresent = false;
    m_batteryPercentage = 0;
    m_powerSummary = QStringLiteral("AC / Desktop (UPower unavailable)");
    m_powerProfilesAvailable = false;
    m_powerProfile = QStringLiteral("balanced");

    const QDBusConnection sysBus = QDBusConnection::systemBus();
    if (sysBus.isConnected()) {
        QDBusInterface upower(QStringLiteral("org.freedesktop.UPower"),
                              QStringLiteral("/org/freedesktop/UPower/devices/DisplayDevice"),
                              QStringLiteral("org.freedesktop.UPower.Device"),
                              sysBus);
        if (upower.isValid()) {
            m_batteryPresent = upower.property("IsPresent").toBool();
            if (m_batteryPresent) {
                m_batteryPercentage = qRound(upower.property("Percentage").toDouble());
                m_powerSummary = QStringLiteral("Battery %1%").arg(m_batteryPercentage);
            } else {
                m_powerSummary = QStringLiteral("AC Power (No battery detected)");
            }
        }

        QDBusInterface ppd(QStringLiteral("net.hadess.PowerProfiles"),
                           QStringLiteral("/net/hadess/PowerProfiles"),
                           QStringLiteral("net.hadess.PowerProfiles"),
                           sysBus);
        if (ppd.isValid()) {
            m_powerProfilesAvailable = true;
            const QString prof = ppd.property("ActiveProfile").toString();
            if (!prof.isEmpty()) {
                m_powerProfile = prof;
            }
        }
    }
}

void SystemBackend::probeSecurityAndPrivacy() {
    int code = -1;
    const QString se = runReadCommand(QStringLiteral("getenforce"), {}, &code);
    m_selinuxStatus = (code == 0 && !se.isEmpty()) ? se : QStringLiteral("Unknown");

    const QString fw = runReadCommand(QStringLiteral("firewall-cmd"), {QStringLiteral("--state")}, &code);
    if (code == 0 && !fw.isEmpty()) {
        const QString zone = runReadCommand(QStringLiteral("firewall-cmd"), {QStringLiteral("--get-default-zone")});
        m_firewallStatus = zone.isEmpty() ? fw : QStringLiteral("%1 (zone: %2)").arg(fw, zone);
    } else {
        m_firewallStatus = QStringLiteral("firewalld query unprivileged or inactive");
    }

    const QString blk = runReadCommand(QStringLiteral("lsblk"), {QStringLiteral("-rn"), QStringLiteral("-o"), QStringLiteral("NAME,FSTYPE,TYPE")}, &code);
    if (code == 0 && !blk.isEmpty()) {
        const bool hasLuks = blk.contains(QStringLiteral("crypto_LUKS")) || blk.contains(QStringLiteral("crypt"));
        m_encryptionSummary = hasLuks
                                  ? QStringLiteral("LUKS2 encrypted volume active")
                                  : QStringLiteral("No active LUKS2 dm-crypt container detected");
    } else {
        m_encryptionSummary = QStringLiteral("Block device probe unavailable");
    }

    m_flatpakApps.clear();
    const QString fp = runReadCommand(QStringLiteral("flatpak"),
                                      {QStringLiteral("list"), QStringLiteral("--app"),
                                       QStringLiteral("--columns=application,name")},
                                      &code);
    if (code == 0 && !fp.isEmpty()) {
        m_flatpakApps = fp.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    }

    const QDBusConnection sessBus = QDBusConnection::sessionBus();
    if (sessBus.isConnected() && sessBus.interface() != nullptr &&
        sessBus.interface()->isServiceRegistered(QStringLiteral("org.freedesktop.portal.Desktop")).value()) {
        m_portalStatus = QStringLiteral("org.freedesktop.portal.Desktop active");
    } else {
        m_portalStatus = QStringLiteral("XDG Desktop Portal not active on this bus");
    }
}

QString SystemBackend::parseCpuModel(const QString& procCpuInfo) {
    for (const QString& line : procCpuInfo.split(QLatin1Char('\n'))) {
        if (line.startsWith(QLatin1String("model name"))) {
            const int colon = line.indexOf(QLatin1Char(':'));
            if (colon > 0) {
                return line.mid(colon + 1).trimmed();
            }
        }
    }
    return QStringLiteral("x86_64 Processor");
}

QString SystemBackend::parseMemTotalSummary(const QString& procMemInfo) {
    for (const QString& line : procMemInfo.split(QLatin1Char('\n'))) {
        if (line.startsWith(QLatin1String("MemTotal:"))) {
            const QRegularExpression re(QStringLiteral("(\\d+)\\s+kB"));
            const auto m = re.match(line);
            if (m.hasMatch()) {
                const double gib = m.captured(1).toDouble() / (1024.0 * 1024.0);
                return QStringLiteral("%1 GiB RAM").arg(QString::number(gib, 'f', 1));
            }
        }
    }
    return QStringLiteral("Unknown RAM");
}

void SystemBackend::probeAccountsAndHardware() {
    if (const struct passwd* pw = getpwuid(getuid()); pw != nullptr) {
        m_currentUserName = QString::fromUtf8(pw->pw_name);
        m_currentUserDetails = QStringLiteral("UID %1 · Home %2 · Shell %3")
                                   .arg(pw->pw_uid)
                                   .arg(QString::fromUtf8(pw->pw_dir))
                                   .arg(QString::fromUtf8(pw->pw_shell));
    }

    m_localAccounts.clear();
    QFile passwdFile(QStringLiteral("/etc/passwd"));
    if (passwdFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        for (const QString& line : QTextStream(&passwdFile).readAll().split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const QStringList parts = line.split(QLatin1Char(':'));
            if (parts.size() >= 7) {
                const int uid = parts.at(2).toInt();
                if (uid >= 1000 && parts.at(0) != QLatin1String("nobody")) {
                    m_localAccounts.push_back(QStringLiteral("%1 (UID %2 · %3)").arg(parts.at(0), parts.at(2), parts.at(6)));
                }
            }
        }
    }

    QFile cpuFile(QStringLiteral("/proc/cpuinfo"));
    m_cpuModel = cpuFile.open(QIODevice::ReadOnly | QIODevice::Text)
                     ? parseCpuModel(QTextStream(&cpuFile).readAll())
                     : QStringLiteral("x86_64 Processor");

    QFile memFile(QStringLiteral("/proc/meminfo"));
    m_memorySummary = memFile.open(QIODevice::ReadOnly | QIODevice::Text)
                          ? parseMemTotalSummary(QTextStream(&memFile).readAll())
                          : QStringLiteral("Unknown RAM");
}

void SystemBackend::probeStorage() {
    m_mountedVolumes.clear();
    for (const QStorageInfo& vol : QStorageInfo::mountedVolumes()) {
        if (!vol.isValid() || !vol.isReady()) {
            continue;
        }
        const QString fs = QString::fromUtf8(vol.fileSystemType());
        if (fs == QLatin1String("tmpfs") || fs == QLatin1String("devtmpfs") || fs == QLatin1String("proc")) {
            continue;
        }
        const qint64 total = vol.bytesTotal();
        const qint64 avail = vol.bytesAvailable();
        if (total <= 0) {
            continue;
        }
        const double totalGiB = static_cast<double>(total) / (1024.0 * 1024.0 * 1024.0);
        const double freeGiB = static_cast<double>(avail) / (1024.0 * 1024.0 * 1024.0);
        QVariantMap item;
        item.insert(QStringLiteral("rootPath"), vol.rootPath());
        item.insert(QStringLiteral("device"), QString::fromUtf8(vol.device()));
        item.insert(QStringLiteral("fsType"), fs);
        item.insert(QStringLiteral("usedRatio"), static_cast<double>(total - avail) / static_cast<double>(total));
        item.insert(QStringLiteral("sizeText"), QStringLiteral("%1 GiB free of %2 GiB")
                                                    .arg(QString::number(freeGiB, 'f', 1),
                                                         QString::number(totalGiB, 'f', 1)));
        m_mountedVolumes.push_back(item);
        if (vol.rootPath() == QLatin1String("/")) {
            m_rootFilesystemType = fs;
        }
    }
    if (m_rootFilesystemType.isEmpty()) {
        m_rootFilesystemType = QStringLiteral("Unknown");
    }
}

void SystemBackend::probeUpdates() {
    const QString dnfPath = QStandardPaths::findExecutable(QStringLiteral("dnf5"));
    const QString btrfsStatus = (m_rootFilesystemType == QLatin1String("btrfs"))
                                    ? QStringLiteral("Btrfs root active (snapshot rollback ready)")
                                    : QStringLiteral("Root FS is %1 (Btrfs snapshots unavailable)").arg(m_rootFilesystemType);
    m_updateSummary = dnfPath.isEmpty()
                          ? QStringLiteral("dnf5 not found · %1").arg(btrfsStatus)
                          : QStringLiteral("dnf5 ready (%1) · %2").arg(dnfPath, btrfsStatus);
}

void SystemBackend::checkCachedUpdates() {
    int code = -1;
    const QString out = runReadCommand(QStringLiteral("dnf5"),
                                       {QStringLiteral("-C"), QStringLiteral("check-upgrade")},
                                       &code);
    if (code == 0) {
        m_updateSummary = QStringLiteral("System up to date (cached dnf5 metadata)");
    } else if (code == 100) {
        const int lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts).size();
        m_updateSummary = QStringLiteral("%1 cached package updates available (apply via authorized update flow)").arg(lines);
    } else {
        m_updateSummary = QStringLiteral("Cached dnf5 metadata unavailable offline (exit %1)").arg(code);
    }
    emit refreshed();
}

bool SystemBackend::setWifiEnabled(bool enabled) {
    int code = -1;
    runReadCommand(QStringLiteral("nmcli"),
                   {QStringLiteral("radio"), QStringLiteral("wifi"), enabled ? QStringLiteral("on") : QStringLiteral("off")},
                   &code);
    if (code == 0) {
        probeNetwork();
        emit refreshed();
        setActionMessage(enabled ? QStringLiteral("Wi-Fi radio enabled") : QStringLiteral("Wi-Fi radio disabled"));
        return true;
    }
    setActionMessage(QStringLiteral("Unable to toggle Wi-Fi (NetworkManager/radio unavailable or unauthorized)"));
    return false;
}

bool SystemBackend::setBluetoothPowered(bool powered) {
    int code = -1;
    runReadCommand(QStringLiteral("bluetoothctl"),
                   {QStringLiteral("power"), powered ? QStringLiteral("on") : QStringLiteral("off")},
                   &code);
    if (code == 0) {
        probeBluetooth();
        emit refreshed();
        setActionMessage(powered ? QStringLiteral("Bluetooth powered on") : QStringLiteral("Bluetooth powered off"));
        return true;
    }
    setActionMessage(QStringLiteral("Unable to toggle Bluetooth (org.bluez unavailable or no controller)"));
    return false;
}

bool SystemBackend::setAudioVolume(int percent) {
    const int clamped = qBound(0, percent, 120);
    int code = -1;
    runReadCommand(QStringLiteral("pactl"),
                   {QStringLiteral("set-sink-volume"), QStringLiteral("@DEFAULT_SINK@"), QStringLiteral("%1%").arg(clamped)},
                   &code);
    if (code == 0) {
        probeAudio();
        emit refreshed();
        setActionMessage(QStringLiteral("Output volume set to %1%").arg(clamped));
        return true;
    }
    setActionMessage(QStringLiteral("Unable to change volume (PipeWire/PulseAudio unavailable)"));
    return false;
}

bool SystemBackend::toggleAudioMute() {
    int code = -1;
    runReadCommand(QStringLiteral("pactl"),
                   {QStringLiteral("set-sink-mute"), QStringLiteral("@DEFAULT_SINK@"), QStringLiteral("toggle")},
                   &code);
    if (code == 0) {
        probeAudio();
        emit refreshed();
        setActionMessage(m_audioMuted ? QStringLiteral("Audio muted") : QStringLiteral("Audio unmuted"));
        return true;
    }
    setActionMessage(QStringLiteral("Unable to toggle mute (PipeWire/PulseAudio unavailable)"));
    return false;
}

bool SystemBackend::setPowerProfile(const QString& profile) {
    const QDBusConnection sysBus = QDBusConnection::systemBus();
    if (sysBus.isConnected()) {
        QDBusInterface ppd(QStringLiteral("net.hadess.PowerProfiles"),
                           QStringLiteral("/net/hadess/PowerProfiles"),
                           QStringLiteral("org.freedesktop.DBus.Properties"),
                           sysBus);
        if (ppd.isValid()) {
            const QDBusMessage reply = ppd.call(QStringLiteral("Set"),
                                                QStringLiteral("net.hadess.PowerProfiles"),
                                                QStringLiteral("ActiveProfile"),
                                                QVariant::fromValue(QDBusVariant(profile)));
            if (reply.type() != QDBusMessage::ErrorMessage) {
                probePower();
                emit refreshed();
                setActionMessage(QStringLiteral("Power profile set to %1").arg(profile));
                return true;
            }
        }
    }
    setActionMessage(QStringLiteral("Unable to set power profile (power-profiles-daemon unavailable or unauthorized)"));
    return false;
}

QString SystemBackend::inspectFlatpakPermissions(const QString& appId) const {
    if (appId.isEmpty()) {
        return {};
    }
    const QString out = runReadCommand(QStringLiteral("flatpak"),
                                       {QStringLiteral("info"), QStringLiteral("--show-permissions"), appId});
    return out.isEmpty() ? QStringLiteral("No permission metadata available") : out;
}

}  // namespace nova::settings
