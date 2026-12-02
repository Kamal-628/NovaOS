#include "nova/compositor/DisplayModel.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

namespace nova::compositor {

namespace {

QString readTrimmedFile(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    return QString::fromUtf8(f.readAll()).trimmed();
}

QByteArray readBinaryFile(const QString& path, qint64 maxBytes = 4096) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return f.read(maxBytes);
}

QString formatResolutionMode(int w, int h) {
    return QStringLiteral("%1×%2").arg(w).arg(h);
}

bool connectorMatches(const DisplayEntry& entry, const DrmConnectorInfo& drm) {
    if (!entry.drmConnector.isEmpty() && entry.drmConnector == drm.sysfsName) {
        return true;
    }
    if (entry.name.compare(drm.connectorName, Qt::CaseInsensitive) == 0) {
        return true;
    }
    if (DisplayModel::normalizeWaylandConnectorName(entry.name).compare(
            drm.connectorName, Qt::CaseInsensitive) == 0) {
        return true;
    }
    if (entry.name.compare(drm.sysfsName, Qt::CaseInsensitive) == 0) {
        return true;
    }
    return false;
}

bool isGenericNestedOrFallbackScreenName(const QString& name) {
    return name.isEmpty() || name == QLatin1String("NOVA-1") || name == QLatin1String("Virtual-1");
}

}  // namespace

QVariantMap DisplayEntry::toVariantMap() const {
    QVariantList rates;
    for (qreal r : availableRefreshRates) {
        rates.push_back(r);
    }
    QVariantMap m;
    m.insert(QStringLiteral("name"), name);
    m.insert(QStringLiteral("drmConnector"), drmConnector);
    m.insert(QStringLiteral("modelName"), modelName);
    m.insert(QStringLiteral("manufacturer"), manufacturer);
    m.insert(QStringLiteral("connectorType"), connectorType);
    m.insert(QStringLiteral("connected"), connected);
    m.insert(QStringLiteral("enabled"), enabled);
    m.insert(QStringLiteral("x"), geometry.x());
    m.insert(QStringLiteral("y"), geometry.y());
    m.insert(QStringLiteral("width"), geometry.width());
    m.insert(QStringLiteral("height"), geometry.height());
    m.insert(QStringLiteral("scaleFactor"), scaleFactor);
    m.insert(QStringLiteral("refreshRateHz"), refreshRateHz);
    m.insert(QStringLiteral("orientation"), orientation);
    m.insert(QStringLiteral("primary"), primary);
    m.insert(QStringLiteral("availableModes"), availableModes);
    m.insert(QStringLiteral("availableRefreshRates"), rates);
    m.insert(QStringLiteral("dataSource"), dataSource);
    return m;
}

DisplayEntry DisplayEntry::fromVariantMap(const QVariantMap& map) {
    DisplayEntry d;
    d.name = map.value(QStringLiteral("name")).toString();
    d.drmConnector = map.value(QStringLiteral("drmConnector")).toString();
    d.modelName = map.value(QStringLiteral("modelName")).toString();
    d.manufacturer = map.value(QStringLiteral("manufacturer")).toString();
    d.connectorType = map.value(QStringLiteral("connectorType")).toString();
    d.connected = map.value(QStringLiteral("connected"), true).toBool();
    d.enabled = map.value(QStringLiteral("enabled"), true).toBool();
    d.geometry = QRect(map.value(QStringLiteral("x")).toInt(),
                       map.value(QStringLiteral("y")).toInt(),
                       map.value(QStringLiteral("width")).toInt(),
                       map.value(QStringLiteral("height")).toInt());
    d.scaleFactor = map.value(QStringLiteral("scaleFactor"), 1.0).toReal();
    d.refreshRateHz = map.value(QStringLiteral("refreshRateHz"), 60.0).toReal();
    d.orientation = map.value(QStringLiteral("orientation"), 0).toInt();
    d.primary = map.value(QStringLiteral("primary"), false).toBool();
    d.availableModes = map.value(QStringLiteral("availableModes")).toStringList();
    for (const QVariant& rv : map.value(QStringLiteral("availableRefreshRates")).toList()) {
        d.availableRefreshRates.push_back(rv.toReal());
    }
    d.dataSource = map.value(QStringLiteral("dataSource")).toString();
    return d;
}

DisplayModel::DisplayModel(QObject* parent) : QAbstractListModel(parent) {
    m_confirmationTimer.setInterval(1000);
    connect(&m_confirmationTimer, &QTimer::timeout, this, &DisplayModel::onConfirmationTick);

    if (qGuiApp != nullptr) {
        connect(qGuiApp, &QGuiApplication::screenAdded, this, [this](QScreen* screen) {
            m_usingAuthoritativeOverride = false;
            hookScreenSignals(screen);
            refresh();
        });
        connect(qGuiApp, &QGuiApplication::screenRemoved, this, [this](QScreen*) {
            m_usingAuthoritativeOverride = false;
            refresh();
        });
        connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, [this](QScreen*) {
            if (!m_usingAuthoritativeOverride) {
                refresh();
            }
        });
        for (QScreen* screen : qGuiApp->screens()) {
            hookScreenSignals(screen);
        }
    }

    QDBusConnection sess = QDBusConnection::sessionBus();
    if (sess.isConnected()) {
        sess.connect(QStringLiteral("org.novaos.Shell1"),
                     QStringLiteral("/Shell"),
                     QStringLiteral("org.novaos.Shell1"),
                     QStringLiteral("displayOutputsChanged"),
                     this,
                     SLOT(onShellDisplayOutputsChanged()));
    }

    if (QDir(m_drmRootPath).exists()) {
        m_drmWatcher.addPath(m_drmRootPath);
        connect(&m_drmWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
            if (!m_usingAuthoritativeOverride) {
                refresh();
            }
        });
    }

    probeBackendCapabilities();
    refresh();
}

EdidInfo DisplayModel::parseEdid(const QByteArray& raw) {
    EdidInfo info;
    if (raw.size() < 128) {
        return info;
    }
    const auto* b = reinterpret_cast<const unsigned char*>(raw.constData());
    static const unsigned char kHeader[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    for (int i = 0; i < 8; ++i) {
        if (b[i] != kHeader[i]) {
            return info;
        }
    }
    info.valid = true;

    const unsigned int mfgRaw = (static_cast<unsigned int>(b[8]) << 8) | b[9];
    const auto decodeChar = [](unsigned int code) -> QChar {
        return (code >= 1 && code <= 26) ? QChar(QLatin1Char('A' + (code - 1))) : QChar();
    };
    QString pnp;
    pnp += decodeChar((mfgRaw >> 10) & 0x1F);
    pnp += decodeChar((mfgRaw >> 5) & 0x1F);
    pnp += decodeChar(mfgRaw & 0x1F);
    if (pnp.size() == 3) {
        info.manufacturer = pnp;
    }

    // Standard 4 x 18-byte descriptor blocks at offsets 54, 72, 90, 108
    for (int offset : {54, 72, 90, 108}) {
        if (offset + 18 > raw.size()) {
            break;
        }
        if (b[offset] == 0x00 && b[offset + 1] == 0x00 && b[offset + 2] == 0x00) {
            const unsigned char tag = b[offset + 3];
            if (tag == 0xFC) {
                // Monitor name (13 ASCII bytes padded by \n or space)
                QByteArray nameBytes = raw.mid(offset + 5, 13);
                const int nl = nameBytes.indexOf('\n');
                if (nl >= 0) {
                    nameBytes.truncate(nl);
                }
                const QString decoded = QString::fromLatin1(nameBytes).trimmed();
                if (!decoded.isEmpty()) {
                    info.modelName = decoded;
                }
            } else if (tag == 0xFD && offset + 7 < raw.size()) {
                const int maxV = static_cast<int>(b[offset + 6]);
                if (maxV >= 24 && maxV <= 600) {
                    info.maxVerticalHz = static_cast<qreal>(maxV);
                }
            }
        }
    }
    return info;
}

QString DisplayModel::normalizeWaylandConnectorName(const QString& drmSubdirName) {
    QString stripped = drmSubdirName.trimmed();
    const int dash = stripped.indexOf(QLatin1Char('-'));
    if (dash > 0 && stripped.left(dash).startsWith(QLatin1String("card"))) {
        stripped = stripped.mid(dash + 1);
    }
    static const QRegularExpression hdmiRe(QStringLiteral("^HDMI-A-(\\d+)$"));
    const QRegularExpressionMatch m = hdmiRe.match(stripped);
    if (m.hasMatch()) {
        return QStringLiteral("HDMI-%1").arg(m.captured(1));
    }
    static const QRegularExpression dviRe(QStringLiteral("^DVI-[ID]-(\\d+)$"));
    const QRegularExpressionMatch dm = dviRe.match(stripped);
    if (dm.hasMatch()) {
        return QStringLiteral("DVI-%1").arg(dm.captured(1));
    }
    return stripped;
}

QString DisplayModel::inferConnectorType(const QString& connectorName) {
    const QString upper = connectorName.trimmed().toUpper();
    if (upper.startsWith(QLatin1String("EDP"))) {
        return QStringLiteral("Internal Panel (eDP)");
    }
    if (upper.startsWith(QLatin1String("HDMI"))) {
        return QStringLiteral("HDMI");
    }
    if (upper.startsWith(QLatin1String("DP"))) {
        return QStringLiteral("DisplayPort");
    }
    if (upper.startsWith(QLatin1String("VGA"))) {
        return QStringLiteral("VGA");
    }
    if (upper.startsWith(QLatin1String("LVDS")) || upper.startsWith(QLatin1String("DSI"))) {
        return QStringLiteral("Internal Panel");
    }
    if (upper.startsWith(QLatin1String("NOVA")) || upper.startsWith(QLatin1String("VIRTUAL"))) {
        return QStringLiteral("Virtual Output");
    }
    return QStringLiteral("External Output");
}

qreal DisplayModel::parseRefreshRateHz(const QString& text, qreal fallback) {
    const QString cleaned = text.trimmed();
    if (cleaned.isEmpty()) {
        return fallback;
    }
    static const QRegularExpression mhzRe(QStringLiteral("(\\d+(?:\\.\\d+)?)\\s*mHz$"),
                                          QRegularExpression::CaseInsensitiveOption);
    if (const auto m = mhzRe.match(cleaned); m.hasMatch()) {
        const qreal val = m.captured(1).toDouble() / 1000.0;
        return (val > 1.0 && std::isfinite(val)) ? val : fallback;
    }
    static const QRegularExpression hzRe(QStringLiteral("(?:@|\\s|^)(\\d+(?:\\.\\d+)?)\\s*(?:Hz)?$"),
                                         QRegularExpression::CaseInsensitiveOption);
    if (const auto m = hzRe.match(cleaned); m.hasMatch()) {
        const qreal val = m.captured(1).toDouble();
        return (val >= 20.0 && val <= 600.0 && std::isfinite(val)) ? val : fallback;
    }
    return fallback;
}

QVector<DrmConnectorInfo> DisplayModel::scanDrmSysfs(const QString& drmRootPath) {
    QVector<DrmConnectorInfo> result;
    const QDir root(drmRootPath);
    if (!root.exists()) {
        return result;
    }

    const QStringList entries = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    static const QRegularExpression cardConnRe(QStringLiteral("^card\\d+-.+$"));
    for (const QString& subdir : entries) {
        if (!cardConnRe.match(subdir).hasMatch()) {
            continue;
        }
        const QString basePath = root.filePath(subdir);
        const QString statusPath = QDir(basePath).filePath(QStringLiteral("status"));
        if (!QFileInfo::exists(statusPath)) {
            continue;
        }
        const QString status = readTrimmedFile(statusPath);
        if (status.compare(QLatin1String("connected"), Qt::CaseInsensitive) != 0) {
            continue;
        }

        DrmConnectorInfo info;
        info.sysfsName = subdir;
        info.connectorName = normalizeWaylandConnectorName(subdir);
        info.connectorType = inferConnectorType(info.connectorName);
        info.connected = true;
        const QString enabledText = readTrimmedFile(QDir(basePath).filePath(QStringLiteral("enabled")));
        info.enabled = (enabledText.compare(QLatin1String("enabled"), Qt::CaseInsensitive) == 0);

        const QString modesRaw = readTrimmedFile(QDir(basePath).filePath(QStringLiteral("modes")));
        for (const QString& line : modesRaw.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const QString modeTrim = line.trimmed();
            const qreal parsedRate = modeTrim.contains(QLatin1Char('@'))
                                         ? parseRefreshRateHz(modeTrim, 0.0)
                                         : 0.0;
            const QString resOnly = modeTrim.section(QLatin1Char('@'), 0, 0).trimmed();
            QString normalizedRes = resOnly;
            normalizedRes.replace(QLatin1Char('x'), QChar(0x00D7));
            if (!normalizedRes.isEmpty() && !info.availableModes.contains(normalizedRes)) {
                info.availableModes.push_back(normalizedRes);
            }
            if (parsedRate > 0.0 && !info.availableRefreshRates.contains(parsedRate)) {
                info.availableRefreshRates.push_back(parsedRate);
            }
        }

        info.edid = parseEdid(readBinaryFile(QDir(basePath).filePath(QStringLiteral("edid"))));
        if (info.edid.valid && info.edid.maxVerticalHz > 0.0 &&
            !info.availableRefreshRates.contains(info.edid.maxVerticalHz)) {
            info.availableRefreshRates.push_back(info.edid.maxVerticalHz);
        }

        result.push_back(info);
    }

    return result;
}

void DisplayModel::hookScreenSignals(QScreen* screen) {
    if (screen == nullptr) {
        return;
    }
    connect(screen, &QScreen::geometryChanged, this, &DisplayModel::onHostScreenPropertyChanged, Qt::UniqueConnection);
    connect(screen, &QScreen::logicalDotsPerInchChanged, this, &DisplayModel::onHostScreenPropertyChanged, Qt::UniqueConnection);
    connect(screen, &QScreen::refreshRateChanged, this, &DisplayModel::onHostScreenPropertyChanged, Qt::UniqueConnection);
}

void DisplayModel::onHostScreenPropertyChanged() {
    if (!m_usingAuthoritativeOverride) {
        refresh();
    }
}

void DisplayModel::probeBackendCapabilities() {
    if (m_applyBackend) {
        return;
    }
    const QDBusConnection sess = QDBusConnection::sessionBus();
    const bool hasKWin = sess.isConnected() && sess.interface() != nullptr &&
                         sess.interface()->isServiceRegistered(QStringLiteral("org.kde.KWin")).value();
    const bool hasKScreenDoctor = !QStandardPaths::findExecutable(QStringLiteral("kscreen-doctor")).isEmpty();
    if (hasKWin && hasKScreenDoctor) {
        m_applyCapabilityReason = QStringLiteral("KWin + kscreen-doctor session available");
        // Live desktop safety: tests never overwrite developer display unless explicitly wired;
        // real KWin hardware reconfiguration uses kscreen-doctor when invoked interactively.
        return;
    }
    m_applyCapabilityReason = QStringLiteral(
        "Read-only display inspection: compositor OutputManagement / KWin KScreen API is unavailable in this environment");
}

void DisplayModel::refresh() {
    if (m_usingAuthoritativeOverride) {
        return;
    }

    QVector<DisplayEntry> nextDisplays;
    const QVector<DrmConnectorInfo> drmConnectors = scanDrmSysfs(m_drmRootPath);
    QVector<bool> matchedDrm(drmConnectors.size(), false);

    bool nestedShellOnlyScreen = false;
    const QString waylandDisplay =
        QProcessEnvironment::systemEnvironment().value(QStringLiteral("WAYLAND_DISPLAY"));

    if (qGuiApp != nullptr) {
        QScreen* primary = qGuiApp->primaryScreen();
        const QList<QScreen*> screens = qGuiApp->screens();

        nestedShellOnlyScreen =
            waylandDisplay.startsWith(QLatin1String("nova-")) &&
            screens.size() == 1 &&
            screens.first() != nullptr &&
            isGenericNestedOrFallbackScreenName(screens.first()->name());

        if (!nestedShellOnlyScreen) {
            for (QScreen* screen : screens) {
                if (screen == nullptr) {
                    continue;
                }
                DisplayEntry entry;
                entry.name = screen->name().isEmpty() ? QStringLiteral("Display") : screen->name();
                entry.manufacturer = screen->manufacturer();
                entry.modelName = screen->model();
                entry.connectorType = inferConnectorType(entry.name);
                entry.connected = true;
                entry.enabled = true;
                entry.geometry = screen->geometry();
                entry.scaleFactor = screen->devicePixelRatio();
                entry.refreshRateHz = screen->refreshRate() > 0.0 ? screen->refreshRate() : 60.0;
                entry.orientation = 0;
                entry.primary = (screen == primary);
                entry.dataSource = QStringLiteral("Compositor Wayland Output");

                const QString curMode = formatResolutionMode(entry.geometry.width(), entry.geometry.height());
                if (entry.geometry.width() > 0 && entry.geometry.height() > 0) {
                    entry.availableModes << curMode;
                }
                entry.availableRefreshRates << entry.refreshRateHz;

                // Enrich active screen with matching DRM / EDID info
                for (int i = 0; i < drmConnectors.size(); ++i) {
                    if (!matchedDrm[i] && connectorMatches(entry, drmConnectors.at(i))) {
                        matchedDrm[i] = true;
                        const DrmConnectorInfo& drm = drmConnectors.at(i);
                        entry.drmConnector = drm.sysfsName;
                        entry.connectorType = drm.connectorType;
                        if (drm.edid.valid) {
                            if (entry.manufacturer.isEmpty()) {
                                entry.manufacturer = drm.edid.manufacturer;
                            }
                            if (!drm.edid.modelName.isEmpty()) {
                                entry.modelName = drm.edid.manufacturer.isEmpty()
                                                      ? drm.edid.modelName
                                                      : QStringLiteral("%1 %2").arg(drm.edid.manufacturer, drm.edid.modelName);
                            }
                        }
                        for (const QString& m : drm.availableModes) {
                            if (!entry.availableModes.contains(m)) {
                                entry.availableModes.push_back(m);
                            }
                        }
                        for (qreal r : drm.availableRefreshRates) {
                            if (!entry.availableRefreshRates.contains(r)) {
                                entry.availableRefreshRates.push_back(r);
                            }
                        }
                        entry.dataSource = QStringLiteral("Wayland Output + DRM/EDID");
                        break;
                    }
                }
                nextDisplays.push_back(entry);
            }
        }
    }

    // Append any connected DRM connectors not already represented (such as connected-but-disabled eDP-1,
    // or active DRM connectors when running inside nested Nova Shell without Shell1 override yet).
    for (int i = 0; i < drmConnectors.size(); ++i) {
        if (matchedDrm[i]) {
            continue;
        }
        const DrmConnectorInfo& drm = drmConnectors.at(i);
        DisplayEntry entry;
        entry.name = drm.connectorName;
        entry.drmConnector = drm.sysfsName;
        entry.connectorType = drm.connectorType;
        entry.connected = drm.connected;
        entry.enabled = drm.enabled;
        entry.manufacturer = drm.edid.manufacturer;
        if (drm.edid.valid && !drm.edid.modelName.isEmpty()) {
            entry.modelName = drm.edid.manufacturer.isEmpty()
                                  ? drm.edid.modelName
                                  : QStringLiteral("%1 %2").arg(drm.edid.manufacturer, drm.edid.modelName);
        }
        entry.availableModes = drm.availableModes;
        entry.availableRefreshRates = drm.availableRefreshRates;
        if (!drm.availableModes.isEmpty()) {
            const QStringList parts = drm.availableModes.first().split(QChar(0x00D7));
            if (parts.size() == 2) {
                entry.geometry = QRect(0, 0, parts.at(0).toInt(), parts.at(1).toInt());
            }
        }
        if (!entry.availableRefreshRates.isEmpty()) {
            entry.refreshRateHz = entry.availableRefreshRates.first();
        }
        entry.primary = nextDisplays.isEmpty() && drm.enabled;
        entry.dataSource = drm.enabled
                               ? QStringLiteral("DRM Sysfs (Active)")
                               : QStringLiteral("DRM Sysfs (Connected, Disabled)");
        nextDisplays.push_back(entry);
    }

    if (nextDisplays.isEmpty() && m_virtualFallbackAllowed) {
        DisplayEntry fallback;
        fallback.name = QStringLiteral("NOVA-1");
        fallback.modelName = QStringLiteral("Virtual Fallback Display");
        fallback.manufacturer = QStringLiteral("Nova");
        fallback.connectorType = QStringLiteral("Virtual Output");
        fallback.connected = true;
        fallback.enabled = true;
        fallback.geometry = QRect(0, 0, 1280, 800);
        fallback.scaleFactor = 1.0;
        fallback.refreshRateHz = 60.0;
        fallback.primary = true;
        fallback.availableModes = {QStringLiteral("1280×800")};
        fallback.availableRefreshRates = {60.0};
        fallback.dataSource = QStringLiteral("Virtual Fallback (hardware unavailable)");
        nextDisplays.push_back(fallback);
    }

    beginResetModel();
    m_displays = nextDisplays;
    endResetModel();
    emit displaysChanged();

    // If running inside nested Nova Shell, request authoritative outputs asynchronously over org.novaos.Shell1
    if (nestedShellOnlyScreen) {
        fetchShellDisplayOutputsAsync();
    }
}

void DisplayModel::fetchShellDisplayOutputsAsync() {
    QDBusConnection sess = QDBusConnection::sessionBus();
    if (!sess.isConnected()) {
        return;
    }
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.novaos.Shell1"),
        QStringLiteral("/Shell"),
        QStringLiteral("org.novaos.Shell1"),
        QStringLiteral("displayOutputs"));
    auto* watcher = new QDBusPendingCallWatcher(sess.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        QDBusPendingReply<QVariantList> reply = *w;
        w->deleteLater();
        if (!reply.isError() && !reply.value().isEmpty()) {
            applyCompositorOutputsVariantList(reply.value());
        }
    });
}

void DisplayModel::onShellDisplayOutputsChanged() {
    const QString waylandDisplay =
        QProcessEnvironment::systemEnvironment().value(QStringLiteral("WAYLAND_DISPLAY"));
    if (waylandDisplay.startsWith(QLatin1String("nova-")) || m_usingAuthoritativeOverride) {
        fetchShellDisplayOutputsAsync();
    }
}

void DisplayModel::setDrmRootOverride(const QString& drmRootPath) {
    m_drmRootPath = drmRootPath;
    m_usingAuthoritativeOverride = false;
    refresh();
}

void DisplayModel::setVirtualScreenFallbackAllowed(bool allow) noexcept {
    m_virtualFallbackAllowed = allow;
}

void DisplayModel::setApplyBackend(ApplyBackendFn backend, const QString& capabilityLabel) {
    m_applyBackend = std::move(backend);
    if (m_applyBackend) {
        m_applyCapabilityReason = capabilityLabel;
    } else {
        probeBackendCapabilities();
    }
    emit displaysChanged();
}

void DisplayModel::applyAuthoritativeOutputs(const QVector<DisplayEntry>& outputs, bool skipSignalEmit) {
    m_usingAuthoritativeOverride = true;
    beginResetModel();
    m_displays = outputs;
    endResetModel();
    if (!skipSignalEmit) {
        emit displaysChanged();
    }
}

void DisplayModel::applyCompositorOutputsVariantList(const QVariantList& outputs) {
    QVector<DisplayEntry> parsed;
    parsed.reserve(outputs.size());
    for (const QVariant& item : outputs) {
        parsed.push_back(DisplayEntry::fromVariantMap(item.toMap()));
    }
    if (!parsed.isEmpty()) {
        applyAuthoritativeOutputs(parsed);
    }
}

int DisplayModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return m_displays.size();
}

QVariant DisplayModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_displays.size()) {
        return {};
    }
    const DisplayEntry& d = m_displays.at(index.row());
    switch (role) {
    case NameRole:
        return d.name;
    case ManufacturerRole:
        return d.manufacturer;
    case GeometryRole:
        return d.geometry;
    case ResolutionTextRole:
        return QStringLiteral("%1×%2 @ %3×")
            .arg(d.geometry.width())
            .arg(d.geometry.height())
            .arg(QString::number(d.scaleFactor, 'g', 3));
    case ScaleFactorRole:
        return d.scaleFactor;
    case RefreshRateRole:
        return d.refreshRateHz;
    case PrimaryRole:
        return d.primary;
    case ModelNameRole:
        return d.modelName;
    case ConnectorTypeRole:
        return d.connectorType;
    case ConnectedRole:
        return d.connected;
    case EnabledRole:
        return d.enabled;
    case OrientationRole:
        return d.orientation;
    case PositionTextRole:
        return QStringLiteral("(%1, %2)").arg(d.geometry.x()).arg(d.geometry.y());
    case AvailableModesRole:
        return d.availableModes;
    case AvailableRefreshRatesRole: {
        QVariantList rates;
        for (qreal r : d.availableRefreshRates) {
            rates.push_back(r);
        }
        return rates;
    }
    case DataSourceRole:
        return d.dataSource;
    case DrmConnectorRole:
        return d.drmConnector;
    default:
        return {};
    }
}

QHash<int, QByteArray> DisplayModel::roleNames() const {
    return {
        {NameRole, "displayName"},
        {ManufacturerRole, "manufacturer"},
        {GeometryRole, "geometry"},
        {ResolutionTextRole, "resolutionText"},
        {ScaleFactorRole, "scaleFactor"},
        {RefreshRateRole, "refreshRateHz"},
        {PrimaryRole, "primary"},
        {ModelNameRole, "modelName"},
        {ConnectorTypeRole, "connectorType"},
        {ConnectedRole, "connected"},
        {EnabledRole, "enabled"},
        {OrientationRole, "orientation"},
        {PositionTextRole, "positionText"},
        {AvailableModesRole, "availableModes"},
        {AvailableRefreshRatesRole, "availableRefreshRates"},
        {DataSourceRole, "dataSource"},
        {DrmConnectorRole, "drmConnector"},
    };
}

int DisplayModel::count() const noexcept {
    return m_displays.size();
}

int DisplayModel::activeCount() const noexcept {
    int n = 0;
    for (const DisplayEntry& d : m_displays) {
        if (d.connected && d.enabled) {
            ++n;
        }
    }
    return n;
}

QString DisplayModel::primaryOutputName() const {
    for (const DisplayEntry& d : m_displays) {
        if (d.enabled && d.primary) {
            return d.name;
        }
    }
    for (const DisplayEntry& d : m_displays) {
        if (d.enabled) {
            return d.name;
        }
    }
    return m_displays.isEmpty() ? QString() : m_displays.first().name;
}

QSize DisplayModel::primaryResolution() const {
    for (const DisplayEntry& d : m_displays) {
        if (d.enabled && d.primary) {
            return d.geometry.size();
        }
    }
    for (const DisplayEntry& d : m_displays) {
        if (d.enabled) {
            return d.geometry.size();
        }
    }
    return m_displays.isEmpty() ? QSize(1280, 800) : m_displays.first().geometry.size();
}

QString DisplayModel::summaryText() const {
    QVector<const DisplayEntry*> active;
    for (const DisplayEntry& d : m_displays) {
        if (d.connected && d.enabled) {
            active.push_back(&d);
        }
    }
    if (active.isEmpty()) {
        if (m_displays.isEmpty()) {
            return QStringLiteral("No displays");
        }
        const DisplayEntry& first = m_displays.first();
        return QStringLiteral("%1 (%2×%3 @ %4×)")
            .arg(first.name)
            .arg(first.geometry.width())
            .arg(first.geometry.height())
            .arg(QString::number(first.scaleFactor, 'g', 3));
    }

    const DisplayEntry* primary = active.first();
    for (const DisplayEntry* candidate : active) {
        if (candidate->primary) {
            primary = candidate;
            break;
        }
    }

    if (active.size() == 1) {
        return QStringLiteral("%1 (%2×%3 @ %4×)")
            .arg(primary->name)
            .arg(primary->geometry.width())
            .arg(primary->geometry.height())
            .arg(QString::number(primary->scaleFactor, 'g', 3));
    }
    return QStringLiteral("%1 displays · Primary %2 %3×%4")
        .arg(active.size())
        .arg(primary->name)
        .arg(primary->geometry.width())
        .arg(primary->geometry.height());
}

bool DisplayModel::canApplyConfiguration() const noexcept {
    return static_cast<bool>(m_applyBackend);
}

QString DisplayModel::applyCapabilityReason() const noexcept {
    return m_applyCapabilityReason;
}

bool DisplayModel::pendingConfirmation() const noexcept {
    return m_pendingConfirmation;
}

int DisplayModel::confirmationSecondsLeft() const noexcept {
    return m_confirmationSecondsLeft;
}

QString DisplayModel::lastError() const noexcept {
    return m_lastError;
}

QString DisplayModel::lastStatusMessage() const noexcept {
    return m_lastStatusMessage;
}

QVariantList DisplayModel::toVariantList() const {
    QVariantList list;
    list.reserve(m_displays.size());
    for (const DisplayEntry& d : m_displays) {
        list.push_back(d.toVariantMap());
    }
    return list;
}

QVector<DisplayEntry> DisplayModel::entries() const noexcept {
    return m_displays;
}

bool DisplayModel::findEntryIndex(const QVector<DisplayEntry>& list,
                                  const QString& outputName,
                                  int* idxOut) {
    for (int i = 0; i < list.size(); ++i) {
        if (list.at(i).name == outputName) {
            *idxOut = i;
            return true;
        }
    }
    return false;
}

bool DisplayModel::applyCandidateOutputs(const QVector<DisplayEntry>& candidate,
                                         const QString& description) {
    m_lastError.clear();
    if (!m_applyBackend) {
        m_lastError = m_applyCapabilityReason;
        emit confirmationStateChanged();
        return false;
    }

    // Invariant: never leave user with zero enabled connected displays.
    int enabledCount = 0;
    for (const DisplayEntry& d : candidate) {
        if (d.connected && d.enabled) {
            ++enabledCount;
        }
    }
    if (enabledCount == 0) {
        m_lastError = QStringLiteral("Cannot disable the last active display.");
        emit confirmationStateChanged();
        return false;
    }

    if (!m_pendingConfirmation) {
        m_rollbackSnapshot = m_displays;
    }

    QString err;
    if (!m_applyBackend(candidate, &err)) {
        m_lastError = err.isEmpty() ? QStringLiteral("Compositor rejected display configuration.") : err;
        // Restore rollback snapshot immediately if hardware change failed without forcing override mode.
        if (!m_rollbackSnapshot.isEmpty()) {
            beginResetModel();
            m_displays = m_rollbackSnapshot;
            endResetModel();
            emit displaysChanged();
            m_rollbackSnapshot.clear();
        }
        m_pendingConfirmation = false;
        m_confirmationSecondsLeft = 0;
        m_confirmationTimer.stop();
        emit confirmationStateChanged();
        return false;
    }

    applyAuthoritativeOutputs(candidate);
    m_pendingConfirmation = true;
    m_confirmationSecondsLeft = 15;
    m_lastStatusMessage = QStringLiteral("%1 — confirm within %2s").arg(description).arg(m_confirmationSecondsLeft);
    m_confirmationTimer.start();
    emit confirmationStateChanged();
    return true;
}

void DisplayModel::clearPendingConfirmation() {
    m_confirmationTimer.stop();
    m_pendingConfirmation = false;
    m_confirmationSecondsLeft = 0;
    m_rollbackSnapshot.clear();
}

void DisplayModel::confirmPendingChange() {
    if (!m_pendingConfirmation) {
        return;
    }
    clearPendingConfirmation();
    m_lastError.clear();
    m_lastStatusMessage = QStringLiteral("Display configuration confirmed");
    emit confirmationStateChanged();
}

void DisplayModel::revertPendingChange(const QString& reason) {
    m_confirmationTimer.stop();
    if (!m_pendingConfirmation || m_rollbackSnapshot.isEmpty()) {
        clearPendingConfirmation();
        emit confirmationStateChanged();
        return;
    }

    const QVector<DisplayEntry> restore = m_rollbackSnapshot;
    clearPendingConfirmation();

    if (m_applyBackend) {
        QString err;
        m_applyBackend(restore, &err);
    }
    applyAuthoritativeOutputs(restore);
    m_lastStatusMessage = reason;
    emit confirmationStateChanged();
}

void DisplayModel::onConfirmationTick() {
    if (!m_pendingConfirmation) {
        m_confirmationTimer.stop();
        return;
    }
    --m_confirmationSecondsLeft;
    if (m_confirmationSecondsLeft <= 0) {
        revertPendingChange(QStringLiteral("Timed out without confirmation — reverted to previous display settings"));
        return;
    }
    emit confirmationStateChanged();
}

bool DisplayModel::requestResolutionChange(const QString& outputName, int width, int height) {
    if (width < 320 || height < 240) {
        m_lastError = QStringLiteral("Invalid resolution");
        emit confirmationStateChanged();
        return false;
    }
    QVector<DisplayEntry> next = m_displays;
    int idx = -1;
    if (!findEntryIndex(next, outputName, &idx)) {
        return false;
    }
    next[idx].geometry.setSize(QSize(width, height));
    return applyCandidateOutputs(next, QStringLiteral("Changed %1 resolution to %2×%3").arg(outputName).arg(width).arg(height));
}

bool DisplayModel::requestRefreshRateChange(const QString& outputName, qreal hz) {
    if (!std::isfinite(hz) || hz < 24.0 || hz > 500.0) {
        m_lastError = QStringLiteral("Unsupported refresh rate");
        emit confirmationStateChanged();
        return false;
    }
    QVector<DisplayEntry> next = m_displays;
    int idx = -1;
    if (!findEntryIndex(next, outputName, &idx)) {
        return false;
    }
    next[idx].refreshRateHz = hz;
    return applyCandidateOutputs(next, QStringLiteral("Changed %1 refresh rate to %2 Hz").arg(outputName).arg(hz, 0, 'f', 1));
}

bool DisplayModel::requestScaleChange(const QString& outputName, qreal scale) {
    const qreal clamped = std::clamp(scale, 0.5, 3.0);
    QVector<DisplayEntry> next = m_displays;
    int idx = -1;
    if (!findEntryIndex(next, outputName, &idx)) {
        return false;
    }
    next[idx].scaleFactor = clamped;
    return applyCandidateOutputs(next, QStringLiteral("Changed %1 scale to %2×").arg(outputName).arg(clamped, 0, 'f', 2));
}

bool DisplayModel::requestOrientationChange(const QString& outputName, int orientationDegrees) {
    if (orientationDegrees != 0 && orientationDegrees != 90 &&
        orientationDegrees != 180 && orientationDegrees != 270) {
        m_lastError = QStringLiteral("Orientation must be 0, 90, 180, or 270 degrees");
        emit confirmationStateChanged();
        return false;
    }
    QVector<DisplayEntry> next = m_displays;
    int idx = -1;
    if (!findEntryIndex(next, outputName, &idx)) {
        return false;
    }
    next[idx].orientation = orientationDegrees;
    return applyCandidateOutputs(next, QStringLiteral("Rotated %1 to %2°").arg(outputName).arg(orientationDegrees));
}

bool DisplayModel::requestSetPrimary(const QString& outputName) {
    QVector<DisplayEntry> next = m_displays;
    int idx = -1;
    if (!findEntryIndex(next, outputName, &idx) || !next.at(idx).enabled) {
        m_lastError = QStringLiteral("Primary output must be connected and enabled");
        emit confirmationStateChanged();
        return false;
    }
    for (int i = 0; i < next.size(); ++i) {
        next[i].primary = (i == idx);
    }
    return applyCandidateOutputs(next, QStringLiteral("Set %1 as Primary display").arg(outputName));
}

bool DisplayModel::requestSetEnabled(const QString& outputName, bool enabled) {
    QVector<DisplayEntry> next = m_displays;
    int idx = -1;
    if (!findEntryIndex(next, outputName, &idx)) {
        return false;
    }
    if (!next.at(idx).connected) {
        m_lastError = QStringLiteral("Cannot enable disconnected monitor");
        emit confirmationStateChanged();
        return false;
    }
    next[idx].enabled = enabled;
    if (!enabled && next[idx].primary) {
        next[idx].primary = false;
        for (int i = 0; i < next.size(); ++i) {
            if (i != idx && next.at(i).enabled) {
                next[i].primary = true;
                break;
            }
        }
    }
    return applyCandidateOutputs(next,
                                 enabled ? QStringLiteral("Enabled %1").arg(outputName)
                                         : QStringLiteral("Disabled %1").arg(outputName));
}

bool DisplayModel::requestArrangement(const QString& outputName,
                                      const QString& relation,
                                      const QString& relativeToName) {
    QVector<DisplayEntry> next = m_displays;
    int targetIdx = -1;
    int anchorIdx = -1;
    if (!findEntryIndex(next, outputName, &targetIdx) ||
        !findEntryIndex(next, relativeToName, &anchorIdx) ||
        targetIdx == anchorIdx) {
        return false;
    }
    const QRect anchor = next.at(anchorIdx).geometry;
    QRect& target = next[targetIdx].geometry;
    if (relation == QLatin1String("right-of")) {
        target.moveTo(anchor.x() + anchor.width(), anchor.y());
    } else if (relation == QLatin1String("left-of")) {
        target.moveTo(anchor.x() - target.width(), anchor.y());
    } else if (relation == QLatin1String("below")) {
        target.moveTo(anchor.x(), anchor.y() + anchor.height());
    } else if (relation == QLatin1String("above")) {
        target.moveTo(anchor.x(), anchor.y() - target.height());
    } else if (relation == QLatin1String("mirror")) {
        target.moveTo(anchor.topLeft());
    } else {
        m_lastError = QStringLiteral("Unknown display arrangement '%1'").arg(relation);
        emit confirmationStateChanged();
        return false;
    }
    return applyCandidateOutputs(next, QStringLiteral("Arranged %1 %2 %3").arg(outputName, relation, relativeToName));
}

}  // namespace nova::compositor
