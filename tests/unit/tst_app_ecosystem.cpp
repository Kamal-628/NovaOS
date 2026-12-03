#include <QtTest>

#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QMetaObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>

#include "nova/appkit/NovaNotificationClient.h"
#include "nova/appkit/NovaPreferences.h"
#include "nova/appkit/NovaThemeController.h"
#include "nova/appkit/NovaWallpaperController.h"
#include "nova/designsystem/NovaTheme.h"

#include "FinderController.h"
#include "PreviewController.h"
#include "PtySession.h"
#include "SystemBackend.h"
#include "TerminalController.h"

class AppEcosystemTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QVERIFY(m_xdgDir.isValid());
        const QString cfgPath = m_xdgDir.filePath(QStringLiteral("config"));
        const QString dataPath = m_xdgDir.filePath(QStringLiteral("data"));
        QVERIFY(QDir().mkpath(cfgPath));
        QVERIFY(QDir().mkpath(dataPath));
        qputenv("XDG_CONFIG_HOME", cfgPath.toUtf8());
        qputenv("XDG_DATA_HOME", dataPath.toUtf8());
    }

    void preferencesAndNotifications() {
        nova::appkit::NovaPreferences prefs(QStringLiteral("nova-test-app"));
        prefs.setValue(QStringLiteral("appearance/zoom"), 1.25);
        prefs.sync();
        QVERIFY(!prefs.storagePath().isEmpty());
        QVERIFY(prefs.contains(QStringLiteral("appearance/zoom")));
        QCOMPARE(prefs.value(QStringLiteral("appearance/zoom")).toDouble(), 1.25);
        prefs.remove(QStringLiteral("appearance/zoom"));
        QVERIFY(!prefs.contains(QStringLiteral("appearance/zoom")));

        nova::appkit::NovaNotificationClient notifier(QStringLiteral("Nova Test"));
        QSignalSpy spy(&notifier, &nova::appkit::NovaNotificationClient::notificationSent);
        const bool delivered = notifier.sendNotification(
            QStringLiteral("Test Ready"),
            QStringLiteral("AppKit notification path verified"));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(notifier.lastNotificationSummary(), QStringLiteral("Test Ready"));
        if (!notifier.isDBusConnected()) {
            QVERIFY(!delivered);
        }
    }

    void systemBackendParsersAndProbes() {
        QCOMPARE(nova::settings::SystemBackend::parseCpuModel(
                     QStringLiteral("processor\t: 0\nmodel name\t: AMD Ryzen 7 7840U\ncpu MHz\t: 2200\n")),
                 QStringLiteral("AMD Ryzen 7 7840U"));
        QCOMPARE(nova::settings::SystemBackend::parseMemTotalSummary(
                     QStringLiteral("MemTotal:       16384000 kB\nMemFree: 8000 kB\n")),
                 QStringLiteral("15.6 GiB RAM"));

        const QStringList parsedInputs = nova::settings::SystemBackend::parseInputDeviceNames(
            QStringLiteral("I: Bus=0011 Vendor=0001\nN: Name=\"AT Translated Set 2 keyboard\"\n\n"
                           "N: Name=\"Nova Touchpad\"\n"));
        QCOMPARE(parsedInputs.size(), 2);
        QCOMPARE(parsedInputs.at(0), QStringLiteral("AT Translated Set 2 keyboard"));
        QCOMPARE(parsedInputs.at(1), QStringLiteral("Nova Touchpad"));

        nova::settings::SystemBackend backend;
        QVERIFY(!backend.currentUserName().isEmpty());
        QVERIFY(!backend.cpuModel().isEmpty());
        QVERIFY(!backend.mountedVolumes().isEmpty());
        QVERIFY(!backend.selinuxStatus().isEmpty());
        QVERIFY(!backend.updateSummary().isEmpty());
    }

    void finderDirectoryOpsSearchAndTrash() {
        QTemporaryDir root;
        QVERIFY(root.isValid());

        nova::finder::FinderController finder;
        QVERIFY(finder.navigateTo(root.path()));
        QCOMPARE(finder.currentPath(), QDir(root.path()).canonicalPath());

        QVERIFY(finder.createFolder(QStringLiteral("Documents")));
        QVERIFY(finder.createFile(QStringLiteral("notes.txt")));
        QVERIFY(finder.createFile(QStringLiteral(".hidden-env")));

        // Hidden files off by default.
        finder.setShowHidden(false);
        QCOMPARE(finder.model()->rowCount(), 2);

        finder.setShowHidden(true);
        QCOMPARE(finder.model()->rowCount(), 3);
        finder.setShowHidden(false);

        const QString notesPath = root.filePath(QStringLiteral("notes.txt"));
        const QString renamedPath = root.filePath(QStringLiteral("readme.txt"));
        QVERIFY(finder.renameItem(notesPath, QStringLiteral("readme.txt")));
        QVERIFY(QFileInfo::exists(renamedPath));

        finder.setSearchQuery(QStringLiteral("read"));
        QCOMPARE(finder.model()->rowCount(), 1);
        finder.setSearchQuery(QString());
        QCOMPARE(finder.model()->rowCount(), 2);

        // Copy & paste into Documents subdirectory.
        finder.copyToClipboard(renamedPath, false);
        QVERIFY(finder.hasClipboard());
        QVERIFY(finder.navigateTo(root.filePath(QStringLiteral("Documents"))));
        QVERIFY(finder.pasteIntoCurrentDir());
        QVERIFY(QFileInfo::exists(root.filePath(QStringLiteral("Documents/readme.txt"))));

        const QVariantMap props = finder.inspectProperties(
            root.filePath(QStringLiteral("Documents/readme.txt")));
        QCOMPARE(props.value(QStringLiteral("name")).toString(), QStringLiteral("readme.txt"));
        QCOMPARE(props.value(QStringLiteral("isDir")).toBool(), false);

        // Permanent delete inside temp sandbox.
        QVERIFY(finder.deletePermanently(root.filePath(QStringLiteral("Documents/readme.txt"))));
        QVERIFY(!QFileInfo::exists(root.filePath(QStringLiteral("Documents/readme.txt"))));

        // Move to Trash on temporary file.
        finder.goUp();
        QVERIFY(finder.moveToTrash(renamedPath));
        QVERIFY(!QFileInfo::exists(renamedPath));
    }

    void terminalRealPtyExecution() {
        QCOMPARE(nova::terminal::PtySession::translateQtKey(
                     Qt::Key_C, Qt::ControlModifier, QString()),
                 QByteArray(1, '\x03'));
        QCOMPARE(nova::terminal::PtySession::translateQtKey(
                     Qt::Key_Up, Qt::NoModifier, QString()),
                 QByteArray("\x1b[A"));

        nova::terminal::TerminalController terminal;
        QCOMPARE(terminal.rowCount(), 0);

        QTemporaryDir dirA;
        QTemporaryDir dirB;
        QVERIFY(dirA.isValid() && dirB.isValid());

        const int tabIdx = terminal.createTab(dirA.path(), QStringLiteral("/bin/sh"));
        QCOMPARE(tabIdx, 0);
        QCOMPARE(terminal.rowCount(), 1);
        const int pidA = terminal.currentChildPid();
        QVERIFY(pidA > 0);

        const QString canonA = QDir(dirA.path()).canonicalPath();
        const QString canonB = QDir(dirB.path()).canonicalPath();

        terminal.sendCommandLine(QStringLiteral("pwd && printf 'MARK_%s\\n' A"));
        QTRY_VERIFY_WITH_TIMEOUT(
            terminal.currentOutput().contains(canonA) &&
                terminal.currentOutput().contains(QStringLiteral("MARK_A")),
            5000);

        terminal.setSearchQuery(QStringLiteral("MARK_A"));
        QVERIFY(terminal.searchMatchCount() >= 1);

        // Second independent tab with separate CWD & resize check
        const int secondIdx = terminal.createTab(dirB.path(), QStringLiteral("/bin/sh"));
        QCOMPARE(secondIdx, 1);
        QCOMPARE(terminal.rowCount(), 2);
        const int pidB = terminal.currentChildPid();
        QVERIFY(pidB > 0 && pidB != pidA);

        terminal.resizeCurrentPty(132, 42);
        QCOMPARE(terminal.sessionAt(1)->columns(), 132);
        QCOMPARE(terminal.sessionAt(1)->rows(), 42);
        terminal.sendCommandLine(QStringLiteral("pwd && stty size && printf 'MARK_%s\\n' B"));
        QTRY_VERIFY_WITH_TIMEOUT(
            terminal.currentOutput().contains(canonB) &&
                terminal.currentOutput().contains(QStringLiteral("42 132")) &&
                terminal.currentOutput().contains(QStringLiteral("MARK_B")),
            5000);

        // Switching back preserves tab 0 process output & directory
        terminal.setCurrentTabIndex(0);
        QCOMPARE(terminal.currentChildPid(), pidA);
        QVERIFY(terminal.currentOutput().contains(QStringLiteral("MARK_A")));
        QVERIFY(!terminal.currentOutput().contains(QStringLiteral("MARK_B")));

        // Closing tab 0 must terminate only tab 0 while tab 1 keeps running
        terminal.closeTab(0);
        QCOMPARE(terminal.rowCount(), 1);
        QCOMPARE(terminal.currentChildPid(), pidB);
        terminal.sendCommandLine(QStringLiteral("printf 'ALIVE_%s\\n' AFTER_CLOSE"));
        QTRY_VERIFY_WITH_TIMEOUT(
            terminal.currentOutput().contains(QStringLiteral("ALIVE_AFTER_CLOSE")), 5000);

        // Alternate screen switch preserves primary buffer cleanly
        auto* remainingSession = terminal.sessionAt(0);
        QVERIFY(remainingSession != nullptr);
        remainingSession->processStreamBytes(QByteArrayLiteral("\x1b[?1049hALT_FULLSCREEN_UI"));
        QVERIFY(remainingSession->isAlternateScreen());
        QVERIFY(terminal.currentOutput().contains(QStringLiteral("ALT_FULLSCREEN_UI")));
        remainingSession->processStreamBytes(QByteArrayLiteral("\x1b[?1049l"));
        QVERIFY(!remainingSession->isAlternateScreen());
        QVERIFY(terminal.currentOutput().contains(QStringLiteral("ALIVE_AFTER_CLOSE")));

        // Window shutdown cleanup closes all remaining child PTYs cleanly
        terminal.closeAllTabs();
        QCOMPARE(terminal.rowCount(), 0);
        QCOMPARE(terminal.currentChildPid(), -1);
    }

    void terminalClipboardPasteAndShortcuts() {
        QClipboard* cb = QGuiApplication::clipboard();
        QVERIFY(cb != nullptr);

        nova::terminal::TerminalController terminal;
        // Unavailable/missing active session must fail gracefully.
        cb->setText(QStringLiteral("NO_SESSION"), QClipboard::Clipboard);
        QVERIFY(!terminal.pasteFromClipboard());
        QVERIFY(!terminal.copyToClipboard(QString()));

        QTemporaryDir dirA;
        QTemporaryDir dirB;
        QVERIFY(dirA.isValid() && dirB.isValid());

        QCOMPARE(terminal.createTab(dirA.path(), QStringLiteral("/bin/sh")), 0);
        QCOMPARE(terminal.createTab(dirB.path(), QStringLiteral("/bin/sh")), 1);

        // Empty clipboard must be a safe no-op.
        cb->clear(QClipboard::Clipboard);
        QVERIFY(!terminal.pasteFromClipboard());

        // Bracketed paste mode (?2004h / ?2004l) + embedded escape sanitization.
        auto* tab1 = terminal.sessionAt(1);
        QVERIFY(tab1 != nullptr);
        tab1->processStreamBytes(QByteArrayLiteral("\x1b[?2004h"));
        QVERIFY(tab1->isBracketedPaste());

        // Switch tab 1 into raw `cat` (without bracketed paste) and verify multiline CRLF + large paste.
        terminal.sendCommandLine(QStringLiteral("stty -echo && cat"));
        QTRY_VERIFY_WITH_TIMEOUT(terminal.currentOutput().contains(QStringLiteral("stty -echo")), 3000);
        tab1->processStreamBytes(QByteArrayLiteral("\x1b[?2004l"));
        QVERIFY(!tab1->isBracketedPaste());

        cb->setText(QStringLiteral("PASTE_LINE_1\r\nPASTE_LINE_2\rPASTE_LINE_3\n"), QClipboard::Clipboard);
        QVERIFY(terminal.pasteFromClipboard());
        QTRY_VERIFY_WITH_TIMEOUT(
            terminal.currentOutput().contains(QStringLiteral("PASTE_LINE_1")) &&
                terminal.currentOutput().contains(QStringLiteral("PASTE_LINE_2")) &&
                terminal.currentOutput().contains(QStringLiteral("PASTE_LINE_3")),
            5000);

        // Tab 0 must remain isolated from pastes sent to focused Tab 1.
        QVERIFY(!terminal.sessionAt(0)->outputText().contains(QStringLiteral("PASTE_LINE_1")));

        // Large (>4 KiB) multiline paste must not truncate on O_NONBLOCK PTY.
        const QString bigChunk = QStringLiteral("ROW_ITEM_0123456789ABCDEF\n").repeated(200);
        const QString taggedBig = QStringLiteral("BIG_START\n") + bigChunk + QStringLiteral("BIG_END\n");
        cb->setText(taggedBig, QClipboard::Clipboard);
        QVERIFY(terminal.pasteFromClipboard());
        QTRY_VERIFY_WITH_TIMEOUT(
            terminal.currentOutput().contains(QStringLiteral("BIG_START")) &&
                terminal.currentOutput().contains(QStringLiteral("BIG_END")),
            5000);

        // copyToClipboard writes selected text and handles empty input safely.
        QVERIFY(!terminal.copyToClipboard(QString()));
        QCOMPARE(cb->text(QClipboard::Clipboard), taggedBig);
        QVERIFY(terminal.copyToClipboard(QStringLiteral("COPIED_SELECTION")));
        QCOMPARE(cb->text(QClipboard::Clipboard), QStringLiteral("COPIED_SELECTION"));

        terminal.handleKeyInput(Qt::Key_D, Qt::ControlModifier, QString());
        terminal.closeAllTabs();
    }

    void terminalQmlPasteButtonShortcutsAndContextMenu() {
        QClipboard* cb = QGuiApplication::clipboard();
        QVERIFY(cb != nullptr);

        nova::appkit::NovaPreferences prefs(QStringLiteral("nova-terminal-test"));
        nova::appkit::NovaThemeController theme(nova::designsystem::NovaTheme::instance(), true);
        nova::appkit::NovaWallpaperController wallpaper(false);
        nova::appkit::NovaNotificationClient notifications(QStringLiteral("Nova Terminal Test"));
        nova::terminal::TerminalController terminal;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QCOMPARE(terminal.createTab(dir.path(), QStringLiteral("/bin/sh")), 0);

        // Start a clean cat reader so pasted lines echo verbatim regardless of bash readline mode.
        terminal.sendCommandLine(QStringLiteral("stty -echo && cat"));
        QTRY_VERIFY_WITH_TIMEOUT(terminal.currentOutput().contains(QStringLiteral("stty -echo")), 3000);
        terminal.sessionAt(0)->processStreamBytes(QByteArrayLiteral("\x1b[?2004l"));

        QQmlApplicationEngine engine;
        engine.addImportPath(QStringLiteral(NOVA_QML_IMPORT_DIR));
        engine.rootContext()->setContextProperty(QStringLiteral("novaPreferences"), &prefs);
        engine.rootContext()->setContextProperty(QStringLiteral("novaThemeController"), &theme);
        engine.rootContext()->setContextProperty(QStringLiteral("novaWallpaperController"), &wallpaper);
        engine.rootContext()->setContextProperty(QStringLiteral("novaNotifications"), &notifications);
        engine.rootContext()->setContextProperty(QStringLiteral("novaCompositorDecorated"), false);
        engine.rootContext()->setContextProperty(QStringLiteral("terminal"), &terminal);
        engine.load(QUrl::fromLocalFile(
            QStringLiteral(NOVA_SOURCE_DIR "/applications/nova-terminal/qml/Main.qml")));
        QVERIFY(!engine.rootObjects().isEmpty());

        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        QVERIFY(window != nullptr);
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowExposed(window));

        auto findItem = [&](const QString& name) -> QQuickItem* {
            return window->findChild<QQuickItem*>(name);
        };

        QQuickItem* pasteBtn = findItem(QStringLiteral("pasteToolbarButton"));
        QQuickItem* termArea = findItem(QStringLiteral("termArea"));
        QQuickItem* rightClickArea = findItem(QStringLiteral("termRightClickArea"));
        QQuickItem* contextMenu = findItem(QStringLiteral("termContextMenu"));
        QVERIFY(pasteBtn && termArea && rightClickArea && contextMenu);

        // 1. Clicking Paste on empty clipboard fails gracefully.
        cb->clear(QClipboard::Clipboard);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          pasteBtn->mapToScene(QPointF(pasteBtn->width() / 2, pasteBtn->height() / 2)).toPoint());
        QCoreApplication::processEvents();
        QVERIFY(terminal.sessionAt(0)->isRunning());

        // 2. Clicking Paste toolbar button sends clipboard text to focused PTY.
        cb->setText(QStringLiteral("BTN_PASTE_OK\n"), QClipboard::Clipboard);
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          pasteBtn->mapToScene(QPointF(pasteBtn->width() / 2, pasteBtn->height() / 2)).toPoint());
        QTRY_VERIFY_WITH_TIMEOUT(terminal.currentOutput().contains(QStringLiteral("BTN_PASTE_OK")), 5000);
        QVERIFY(termArea->hasActiveFocus());

        // 3. Ctrl+Shift+V sends clipboard text exactly once.
        cb->setText(QStringLiteral("CSV_PASTE_ONCE\n"), QClipboard::Clipboard);
        QTest::keyClick(window, Qt::Key_V, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY_WITH_TIMEOUT(terminal.currentOutput().contains(QStringLiteral("CSV_PASTE_ONCE")), 5000);
        QCOMPARE(terminal.currentOutput().count(QStringLiteral("CSV_PASTE_ONCE")), 1);

        // 4. Shift+Insert sends clipboard text exactly once.
        cb->setText(QStringLiteral("SHIFT_INS_ONCE\n"), QClipboard::Clipboard);
        QTest::keyClick(window, Qt::Key_Insert, Qt::ShiftModifier);
        QTRY_VERIFY_WITH_TIMEOUT(terminal.currentOutput().contains(QStringLiteral("SHIFT_INS_ONCE")), 5000);
        QCOMPARE(terminal.currentOutput().count(QStringLiteral("SHIFT_INS_ONCE")), 1);

        // 5. Right-click opens context menu with Copy and Paste, and both actions work.
        QVERIFY(QMetaObject::invokeMethod(termArea, "selectAll"));
        QCoreApplication::processEvents();
        QVERIFY(!termArea->property("selectedText").toString().isEmpty());

        QTest::mouseClick(window, Qt::RightButton, Qt::NoModifier,
                          rightClickArea->mapToScene(QPointF(60, 60)).toPoint());
        QCoreApplication::processEvents();
        QVERIFY(contextMenu->property("open").toBool());
        const QVariantList items = contextMenu->property("menuItems").toList();
        QCOMPARE(items.size(), 2);
        QCOMPARE(items.at(0).toMap().value(QStringLiteral("actionId")).toString(), QStringLiteral("copy"));
        QCOMPARE(items.at(0).toMap().value(QStringLiteral("enabled")).toBool(), true);
        QCOMPARE(items.at(1).toMap().value(QStringLiteral("actionId")).toString(), QStringLiteral("paste"));
        QCOMPARE(items.at(1).toMap().value(QStringLiteral("enabled")).toBool(), true);

        QMetaObject::invokeMethod(contextMenu, "triggered", Q_ARG(QString, QStringLiteral("copy")));
        QMetaObject::invokeMethod(contextMenu, "hideMenu");
        QCoreApplication::processEvents();
        QVERIFY(cb->text(QClipboard::Clipboard).contains(QStringLiteral("SHIFT_INS_ONCE")));

        cb->setText(QStringLiteral("MENU_PASTE_OK\n"), QClipboard::Clipboard);
        QMetaObject::invokeMethod(contextMenu, "triggered", Q_ARG(QString, QStringLiteral("paste")));
        QTRY_VERIFY_WITH_TIMEOUT(terminal.currentOutput().contains(QStringLiteral("MENU_PASTE_OK")), 5000);

        terminal.closeAllTabs();
    }

    void previewImageTextUnsupportedAndPdf() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());

        nova::preview::PreviewController preview;

        // 1. Image preview + zoom controls
        const QString imgPath = temp.filePath(QStringLiteral("sample.png"));
        QImage img(32, 24, QImage::Format_ARGB32);
        img.fill(Qt::darkCyan);
        QVERIFY(img.save(imgPath, "PNG"));

        QVERIFY(preview.openFile(imgPath));
        QCOMPARE(preview.previewMode(), QStringLiteral("image"));
        QVERIFY(!preview.imageSourceUrl().isEmpty());
        QCOMPARE(preview.metadata().value(QStringLiteral("dimensions")).toString(),
                 QStringLiteral("32 × 24 px"));

        preview.zoomIn();
        QVERIFY(preview.zoomFactor() > 1.0);
        preview.resetZoom();
        QCOMPARE(preview.zoomFactor(), 1.0);

        // 2. Text preview
        const QString txtPath = temp.filePath(QStringLiteral("hello.txt"));
        QFile txtFile(txtPath);
        QVERIFY(txtFile.open(QIODevice::WriteOnly | QIODevice::Text));
        txtFile.write("Nova OS Native Preview\nLine 2\n");
        txtFile.close();

        QVERIFY(preview.openFile(txtPath));
        QCOMPARE(preview.previewMode(), QStringLiteral("text"));
        QVERIFY(preview.textContent().contains(QStringLiteral("Nova OS Native Preview")));

        // 3. Unsupported binary format
        const QString binPath = temp.filePath(QStringLiteral("archive.bin"));
        QFile binFile(binPath);
        QVERIFY(binFile.open(QIODevice::WriteOnly));
        binFile.write(QByteArray("\x00\x01\x02\x03\xff\xfe\xfd", 7));
        binFile.close();

        QVERIFY(!preview.openFile(binPath));
        QCOMPARE(preview.previewMode(), QStringLiteral("unsupported"));

        // 4. PDF parser + real poppler-utils rendering when pdfinfo/pdftoppm exist
        QCOMPARE(nova::preview::PreviewController::parsePdfPageCount(
                     QStringLiteral("Title: Spec\nPages:          14\nEncrypted: no\n")),
                 14);

        if (!QStandardPaths::findExecutable(QStringLiteral("pdfinfo")).isEmpty() &&
            !QStandardPaths::findExecutable(QStringLiteral("pdftoppm")).isEmpty()) {
            const QString pdfPath = temp.filePath(QStringLiteral("tiny.pdf"));
            QFile pdfFile(pdfPath);
            QVERIFY(pdfFile.open(QIODevice::WriteOnly));
            const QByteArray minimalPdf =
                "%PDF-1.4\n"
                "1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj\n"
                "2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 >> endobj\n"
                "3 0 obj << /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] >> endobj\n"
                "xref\n"
                "0 4\n"
                "0000000000 65535 f \n"
                "0000000009 00000 n \n"
                "0000000058 00000 n \n"
                "0000000115 00000 n \n"
                "trailer << /Size 4 /Root 1 0 R >>\n"
                "startxref\n"
                "188\n"
                "%%EOF\n";
            pdfFile.write(minimalPdf);
            pdfFile.close();

            QVERIFY(preview.openFile(pdfPath));
            QCOMPARE(preview.previewMode(), QStringLiteral("pdf"));
            QCOMPARE(preview.pageCount(), 1);
            QVERIFY(!preview.imageSourceUrl().isEmpty());
        }
    }

private:
    QTemporaryDir m_xdgDir;
};

QTEST_MAIN(AppEcosystemTest)
#include "tst_app_ecosystem.moc"
