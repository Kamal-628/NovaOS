#pragma once

#include <QAbstractListModel>
#include <QByteArray>
#include <QFileSystemWatcher>
#include <QList>
#include <QRect>
#include <QScreen>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVector>

#include <functional>

namespace nova::compositor {

struct EdidInfo {
    bool valid = false;
    QString manufacturer;
    QString modelName;
    qreal maxVerticalHz = 0.0;
};

struct DrmConnectorInfo {
    QString sysfsName;
    QString connectorName;
    QString connectorType;
    bool connected = false;
    bool enabled = false;
    QStringList availableModes;
    QList<qreal> availableRefreshRates;
    EdidInfo edid;
};

struct DisplayEntry {
    QString name;
    QString drmConnector;
    QString modelName;
    QString manufacturer;
    QString connectorType;
    bool connected = true;
    bool enabled = true;
    QRect geometry;
    qreal scaleFactor = 1.0;
    qreal refreshRateHz = 60.0;
    int orientation = 0;  // 0, 90, 180, 270
    bool primary = false;
    QStringList availableModes;
    QList<qreal> availableRefreshRates;
    QString dataSource;

    QVariantMap toVariantMap() const;
    static DisplayEntry fromVariantMap(const QVariantMap& map);
};

/**
 * @brief Authoritative single-source-of-truth multi-monitor display model.
 *        Combines live compositor / Qt screen state, DRM/EDID connector metadata,
 *        optional nested Nova Shell D-Bus output mirroring, and safe confirmation/rollback.
 */
class DisplayModel : public QAbstractListModel {
    Q_OBJECT

    Q_PROPERTY(int count READ count NOTIFY displaysChanged)
    Q_PROPERTY(int activeCount READ activeCount NOTIFY displaysChanged)
    Q_PROPERTY(QString summaryText READ summaryText NOTIFY displaysChanged)
    Q_PROPERTY(QString primaryOutputName READ primaryOutputName NOTIFY displaysChanged)
    Q_PROPERTY(bool canApplyConfiguration READ canApplyConfiguration NOTIFY displaysChanged)
    Q_PROPERTY(QString applyCapabilityReason READ applyCapabilityReason NOTIFY displaysChanged)
    Q_PROPERTY(bool pendingConfirmation READ pendingConfirmation NOTIFY confirmationStateChanged)
    Q_PROPERTY(int confirmationSecondsLeft READ confirmationSecondsLeft NOTIFY confirmationStateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY confirmationStateChanged)
    Q_PROPERTY(QString lastStatusMessage READ lastStatusMessage NOTIFY confirmationStateChanged)

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        ManufacturerRole,
        GeometryRole,
        ResolutionTextRole,
        ScaleFactorRole,
        RefreshRateRole,
        PrimaryRole,
        ModelNameRole,
        ConnectorTypeRole,
        ConnectedRole,
        EnabledRole,
        OrientationRole,
        PositionTextRole,
        AvailableModesRole,
        AvailableRefreshRatesRole,
        DataSourceRole,
        DrmConnectorRole
    };
    Q_ENUM(Roles)

    using ApplyBackendFn = std::function<bool(const QVector<DisplayEntry>& desired, QString* errorOut)>;

    explicit DisplayModel(QObject* parent = nullptr);

    static EdidInfo parseEdid(const QByteArray& raw);
    static QString normalizeWaylandConnectorName(const QString& drmSubdirName);
    static QString inferConnectorType(const QString& connectorName);
    static qreal parseRefreshRateHz(const QString& text, qreal fallback = 60.0);
    static QVector<DrmConnectorInfo> scanDrmSysfs(const QString& drmRootPath = QStringLiteral("/sys/class/drm"));

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const noexcept;
    int activeCount() const noexcept;
    QString summaryText() const;
    QString primaryOutputName() const;
    QSize primaryResolution() const;

    bool canApplyConfiguration() const noexcept;
    QString applyCapabilityReason() const noexcept;
    bool pendingConfirmation() const noexcept;
    int confirmationSecondsLeft() const noexcept;
    QString lastError() const noexcept;
    QString lastStatusMessage() const noexcept;

    Q_INVOKABLE QVariantList toVariantList() const;
    Q_INVOKABLE void refresh();

    // Testability & backend hooks (never touches real host displays unless a real backend is attached)
    void setDrmRootOverride(const QString& drmRootPath);
    void setVirtualScreenFallbackAllowed(bool allow) noexcept;
    void setApplyBackend(ApplyBackendFn backend, const QString& capabilityLabel = QStringLiteral("Compositor Output Management"));
    void applyAuthoritativeOutputs(const QVector<DisplayEntry>& outputs, bool skipSignalEmit = false);
    Q_INVOKABLE void applyCompositorOutputsVariantList(const QVariantList& outputs);

    // Safe interactive display mutation workflows (with 15s countdown confirmation + auto-rollback)
    Q_INVOKABLE bool requestResolutionChange(const QString& outputName, int width, int height);
    Q_INVOKABLE bool requestRefreshRateChange(const QString& outputName, qreal hz);
    Q_INVOKABLE bool requestScaleChange(const QString& outputName, qreal scale);
    Q_INVOKABLE bool requestOrientationChange(const QString& outputName, int orientationDegrees);
    Q_INVOKABLE bool requestSetPrimary(const QString& outputName);
    Q_INVOKABLE bool requestSetEnabled(const QString& outputName, bool enabled);
    Q_INVOKABLE bool requestArrangement(const QString& outputName,
                                        const QString& relation,
                                        const QString& relativeToName);
    Q_INVOKABLE void confirmPendingChange();
    Q_INVOKABLE void revertPendingChange(const QString& reason = QStringLiteral("Reverted to previous working display configuration"));

    QVector<DisplayEntry> entries() const noexcept;

signals:
    void displaysChanged();
    void confirmationStateChanged();

private slots:
    void onShellDisplayOutputsChanged();
    void onHostScreenPropertyChanged();
    void onConfirmationTick();

private:
    void hookScreenSignals(QScreen* screen);
    void fetchShellDisplayOutputsAsync();
    void probeBackendCapabilities();
    bool applyCandidateOutputs(const QVector<DisplayEntry>& candidate, const QString& description);
    void clearPendingConfirmation();
    static bool findEntryIndex(const QVector<DisplayEntry>& list, const QString& outputName, int* idxOut);

    QVector<DisplayEntry> m_displays;
    QVector<DisplayEntry> m_rollbackSnapshot;
    bool m_usingAuthoritativeOverride = false;
    bool m_virtualFallbackAllowed = true;
    QString m_drmRootPath{QStringLiteral("/sys/class/drm")};
    ApplyBackendFn m_applyBackend;
    QString m_applyCapabilityReason{QStringLiteral("Read-only inspection (no active KWin/KScreen OutputManagement backend)")};
    bool m_pendingConfirmation = false;
    int m_confirmationSecondsLeft = 0;
    QString m_lastError;
    QString m_lastStatusMessage;
    QTimer m_confirmationTimer;
    QFileSystemWatcher m_drmWatcher;
};

}  // namespace nova::compositor
