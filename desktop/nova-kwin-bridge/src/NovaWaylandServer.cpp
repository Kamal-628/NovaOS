#include "nova/compositor/NovaWaylandServer.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QMimeData>
#include <QProcess>
#include <QProcessEnvironment>
#include <QWaylandOutputMode>
#include <QWaylandQuickCompositor>
#include <QWaylandQuickOutput>
#include <QWaylandXdgDecorationManagerV1>
#include <QWaylandXdgOutputManagerV1>
#include <QWaylandXdgOutputV1>
#include <QWaylandXdgShell>
#include <QWindow>

namespace nova::compositor {

NovaWaylandServer::NovaWaylandServer(QObject* parent) : QObject(parent) {}

NovaWaylandServer::~NovaWaylandServer() {
    for (QProcess* proc : findChildren<QProcess*>()) {
        // Prevent finished() signals from firing into half-destroyed ShellController slots
        // when shutting down child Wayland clients during destructor teardown.
        proc->disconnect(this);
        if (proc->state() != QProcess::NotRunning) {
            proc->terminate();
            if (!proc->waitForFinished(500)) {
                proc->kill();
                proc->waitForFinished(500);
            }
        }
    }
}

bool NovaWaylandServer::start(QWindow* hostWindow, const QString& preferredSocketName) {
    if (m_running) {
        return true;
    }

    m_compositor = std::make_unique<QWaylandQuickCompositor>();
    const QString sock = preferredSocketName.isEmpty()
                             ? QStringLiteral("nova-wayland-%1").arg(QCoreApplication::applicationPid())
                             : preferredSocketName;
    m_compositor->setSocketName(sock.toUtf8());

    m_output = std::make_unique<QWaylandQuickOutput>(m_compositor.get(), hostWindow);
    QSize initialSize = (hostWindow != nullptr && hostWindow->size().isValid())
                            ? hostWindow->size()
                            : QSize(1280, 800);
    const QSize authoritativeSize = m_displayModel.primaryResolution();
    if (hostWindow == nullptr && authoritativeSize.isValid() && !authoritativeSize.isEmpty()) {
        initialSize = authoritativeSize;
    }
    m_output->addMode(QWaylandOutputMode(initialSize, 60000), true);
    m_output->setSizeFollowsWindow(hostWindow != nullptr);
    m_output->setManufacturer(QStringLiteral("NovaOS"));
    m_output->setModel(QStringLiteral("Nova Compositor Output"));

    m_compositor->setDefaultOutput(m_output.get());
    // Sync host/parent compositor clipboard (e.g. KWin + spice-vdagent) with nested clients.
    m_compositor->setRetainedSelectionEnabled(true);
    m_compositor->create();

    if (!m_compositor->isCreated()) {
        m_output.reset();
        m_compositor.reset();
        return false;
    }

    if (QClipboard* cb = QGuiApplication::clipboard(); cb != nullptr) {
        connect(cb,
                &QClipboard::changed,
                m_compositor.get(),
                [this, cb](QClipboard::Mode mode) {
                    if (mode == QClipboard::Clipboard && m_compositor != nullptr && !cb->ownsClipboard()) {
                        if (const QMimeData* md = cb->mimeData(QClipboard::Clipboard); md != nullptr) {
                            m_compositor->overrideSelection(md);
                        }
                    }
                });
    }

    m_xdgShell = std::make_unique<QWaylandXdgShell>(m_compositor.get());
    m_decorationManager = std::make_unique<QWaylandXdgDecorationManagerV1>();
    m_decorationManager->setExtensionContainer(m_compositor.get());
    m_decorationManager->initialize();
    m_decorationManager->setPreferredMode(QWaylandXdgToplevel::ServerSideDecoration);

    m_xdgOutputManager = std::make_unique<QWaylandXdgOutputManagerV1>(m_compositor.get());
    m_xdgOutput = std::make_unique<QWaylandXdgOutputV1>(m_output.get(), m_xdgOutputManager.get());
    const QString primaryOutName = m_displayModel.primaryOutputName();
    m_xdgOutput->setName(primaryOutName.isEmpty() ? QStringLiteral("NOVA-1") : primaryOutName);
    m_xdgOutput->setDescription(m_displayModel.summaryText());
    m_xdgOutput->setLogicalPosition(QPoint(0, 0));
    m_xdgOutput->setLogicalSize(initialSize);

    m_appMenuProtocol.initialize(m_compositor.get());
    m_windowModel.setCompositor(m_compositor.get());

    connect(m_xdgShell.get(),
            &QWaylandXdgShell::toplevelCreated,
            this,
            [this](QWaylandXdgToplevel* toplevel, QWaylandXdgSurface* xdgSurface) {
                m_windowModel.addToplevelWindow(toplevel, xdgSurface, m_workArea);
            });

    connect(&m_appMenuProtocol,
            &AppMenuProtocol::appMenuAddressChanged,
            &m_windowModel,
            &WaylandWindowModel::updateAppMenuAddress);

    m_socketName = QString::fromUtf8(m_compositor->socketName());
    m_running = true;
    emit runningChanged();
    return true;
}

bool NovaWaylandServer::isRunning() const noexcept {
    return m_running;
}

QString NovaWaylandServer::socketName() const noexcept {
    return m_socketName;
}

QString NovaWaylandServer::backendDescription() const {
    if (m_kwinClient.isKWinAvailable()) {
        return QStringLiteral("%1 + Nested %2").arg(m_kwinClient.backendName(), m_socketName);
    }
    return m_running
               ? QStringLiteral("QtWaylandCompositor (%1)").arg(m_socketName)
               : QStringLiteral("Compositor Offline");
}

bool NovaWaylandServer::isAppMenuProtocolActive() const noexcept {
    return m_appMenuProtocol.isInitialized();
}

WaylandWindowModel* NovaWaylandServer::windowModel() noexcept {
    return &m_windowModel;
}

KWinDBusClient* NovaWaylandServer::kwinClient() noexcept {
    return &m_kwinClient;
}

DisplayModel* NovaWaylandServer::displayModel() noexcept {
    return &m_displayModel;
}

QString NovaWaylandServer::lastCrashMessage() const noexcept {
    return m_lastCrashMessage;
}

bool NovaWaylandServer::hasCrashBanner() const noexcept {
    return !m_lastCrashMessage.isEmpty();
}

void NovaWaylandServer::setWorkArea(const QRect& workArea) {
    if (workArea.isValid()) {
        m_workArea = workArea;
    }
}

bool NovaWaylandServer::launchWaylandApplication(const QString& appId,
                                                 const QString& program,
                                                 const QStringList& args) {
    if (program.isEmpty()) {
        return false;
    }

    auto* proc = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (m_running && !m_socketName.isEmpty()) {
        env.insert(QStringLiteral("WAYLAND_DISPLAY"), m_socketName);
        env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
        env.insert(QStringLiteral("GDK_BACKEND"), QStringLiteral("wayland"));
        env.insert(QStringLiteral("NOVA_COMPOSITOR_DECORATED"), QStringLiteral("1"));
    }
    proc->setProcessEnvironment(env);

    connect(proc,
            &QProcess::finished,
            this,
            [this, proc, appId, program, args](int exitCode, QProcess::ExitStatus exitStatus) {
                if (exitStatus == QProcess::CrashExit) {
                    m_lastCrashedAppId = appId;
                    m_lastCrashedProgram = program;
                    m_lastCrashedArgs = args;
                    m_lastCrashMessage = QStringLiteral("Application '%1' crashed (exit code %2). Shell state preserved.")
                                             .arg(appId.isEmpty() ? program : appId)
                                             .arg(exitCode);
                    emit crashStateChanged();
                    emit clientCrashed(appId, exitCode);
                }
                proc->deleteLater();
            });

    proc->start(program, args);
    if (!proc->waitForStarted(3000)) {
        proc->deleteLater();
        return false;
    }
    emit clientLaunched(appId, proc->processId());
    return true;
}

bool NovaWaylandServer::relaunchLastCrashed() {
    if (m_lastCrashedProgram.isEmpty()) {
        return false;
    }
    const QString appId = m_lastCrashedAppId;
    const QString prog = m_lastCrashedProgram;
    const QStringList args = m_lastCrashedArgs;
    dismissCrashBanner();
    return launchWaylandApplication(appId, prog, args);
}

void NovaWaylandServer::dismissCrashBanner() {
    if (m_lastCrashMessage.isEmpty()) {
        return;
    }
    m_lastCrashMessage.clear();
    emit crashStateChanged();
}

}  // namespace nova::compositor
