#include "PreviewController.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMimeDatabase>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

namespace nova::preview {

namespace {
constexpr qint64 kMaxTextPreviewBytes = 1500 * 1024;
}

PreviewController::PreviewController(QObject* parent) : QObject(parent) {}

int PreviewController::parsePdfPageCount(const QString& pdfInfoOutput) {
    const QRegularExpression re(QStringLiteral("^Pages:\\s+(\\d+)"), QRegularExpression::MultilineOption);
    const auto m = re.match(pdfInfoOutput);
    return m.hasMatch() ? std::max(1, m.captured(1).toInt()) : 1;
}

bool PreviewController::openFile(const QString& path) {
    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) {
        m_previewMode = QStringLiteral("empty");
        m_statusMessage = QStringLiteral("File not found: %1").arg(path);
        emit fileLoaded();
        return false;
    }

    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(fi);
    const QString mimeName = mime.name();

    m_filePath = fi.absoluteFilePath();
    m_fileName = fi.fileName();
    m_textContent.clear();
    m_imageSourceUrl.clear();
    m_pageCount = 0;
    m_currentPage = 1;
    m_zoomFactor = 1.0;

    m_metadata.clear();
    m_metadata.insert(QStringLiteral("name"), fi.fileName());
    m_metadata.insert(QStringLiteral("path"), m_filePath);
    m_metadata.insert(QStringLiteral("mimeType"), mimeName);
    m_metadata.insert(QStringLiteral("sizeBytes"), fi.size());
    m_metadata.insert(QStringLiteral("modified"), fi.lastModified().toString(QStringLiteral("yyyy-MM-dd hh:mm:ss")));

    // 1. Images
    if (mimeName.startsWith(QLatin1String("image/"))) {
        const QImage img(m_filePath);
        if (!img.isNull() || mimeName == QLatin1String("image/svg+xml")) {
            m_previewMode = QStringLiteral("image");
            m_imageSourceUrl = QUrl::fromLocalFile(m_filePath).toString();
            if (!img.isNull()) {
                m_metadata.insert(QStringLiteral("dimensions"), QStringLiteral("%1 × %2 px").arg(img.width()).arg(img.height()));
            }
            m_statusMessage = QStringLiteral("Image preview: %1 (%2)").arg(m_fileName, mimeName);
            emit fileLoaded();
            emit pageChanged();
            emit zoomChanged();
            return true;
        }
    }

    // 2. PDF Documents (via poppler-utils pdfinfo + pdftoppm)
    if (mimeName == QLatin1String("application/pdf")) {
        if (loadPdfMetadataAndFirstPage(m_filePath)) {
            emit fileLoaded();
            emit pageChanged();
            emit zoomChanged();
            return true;
        }
        m_previewMode = QStringLiteral("unsupported");
        emit fileLoaded();
        return false;
    }

    // 3. Text & Source Code
    if (mime.inherits(QStringLiteral("text/plain")) ||
        mimeName.startsWith(QLatin1String("text/")) ||
        mimeName == QLatin1String("application/json") ||
        mimeName == QLatin1String("application/xml") ||
        mimeName == QLatin1String("application/x-shellscript")) {
        QFile f(m_filePath);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray raw = f.read(kMaxTextPreviewBytes);
            m_textContent = QString::fromUtf8(raw);
            if (fi.size() > kMaxTextPreviewBytes) {
                m_textContent.append(QStringLiteral("\n\n--- Preview truncated at 1.5 MB ---"));
            }
            m_previewMode = QStringLiteral("text");
            m_metadata.insert(QStringLiteral("lines"), m_textContent.count(QLatin1Char('\n')) + 1);
            m_statusMessage = QStringLiteral("Text preview: %1 (%2)").arg(m_fileName, mimeName);
            emit fileLoaded();
            emit zoomChanged();
            return true;
        }
    }

    // 4. Explicit Unsupported Format
    m_previewMode = QStringLiteral("unsupported");
    m_statusMessage = QStringLiteral("Unsupported preview format: %1 (%2). Supports images, PDF, and text/code.")
                          .arg(m_fileName, mimeName);
    emit fileLoaded();
    return false;
}

bool PreviewController::loadPdfMetadataAndFirstPage(const QString& path) {
    const QString pdfinfo = QStandardPaths::findExecutable(QStringLiteral("pdfinfo"));
    const QString pdftoppm = QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));
    if (pdfinfo.isEmpty() || pdftoppm.isEmpty()) {
        m_statusMessage = QStringLiteral("PDF rendering tools (pdfinfo/pdftoppm) not installed.");
        return false;
    }

    QProcess infoProc;
    infoProc.start(pdfinfo, {path});
    if (!infoProc.waitForFinished(4000) || infoProc.exitCode() != 0) {
        m_statusMessage = QStringLiteral("Failed to read PDF metadata via pdfinfo.");
        return false;
    }

    const QString infoOut = QString::fromUtf8(infoProc.readAllStandardOutput());
    m_pageCount = parsePdfPageCount(infoOut);
    m_currentPage = 1;
    m_metadata.insert(QStringLiteral("pages"), m_pageCount);

    if (!renderPdfPage(1)) {
        return false;
    }

    m_previewMode = QStringLiteral("pdf");
    m_statusMessage = QStringLiteral("PDF preview: %1 (%2 pages)").arg(m_fileName).arg(m_pageCount);
    return true;
}

bool PreviewController::renderPdfPage(int pageNumber) {
    if (!m_tempDir.isValid()) {
        return false;
    }
    const QString pdftoppm = QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));
    if (pdftoppm.isEmpty()) {
        return false;
    }

    const QString prefix = m_tempDir.filePath(QStringLiteral("page_%1").arg(pageNumber));
    const QString pageStr = QString::number(pageNumber);

    QProcess ppm;
    ppm.start(pdftoppm, {
        QStringLiteral("-png"),
        QStringLiteral("-singlefile"),
        QStringLiteral("-r"), QStringLiteral("140"),
        QStringLiteral("-f"), pageStr,
        QStringLiteral("-l"), pageStr,
        m_filePath,
        prefix
    });
    if (!ppm.waitForFinished(8000) || ppm.exitCode() != 0) {
        m_statusMessage = QStringLiteral("Failed to render PDF page %1").arg(pageNumber);
        return false;
    }

    const QString pngPath = prefix + QStringLiteral(".png");
    if (!QFileInfo::exists(pngPath)) {
        return false;
    }
    m_imageSourceUrl = QUrl::fromLocalFile(pngPath).toString();
    return true;
}

void PreviewController::nextPage() {
    if (m_previewMode == QLatin1String("pdf") && m_currentPage < m_pageCount) {
        goToPage(m_currentPage + 1);
    }
}

void PreviewController::previousPage() {
    if (m_previewMode == QLatin1String("pdf") && m_currentPage > 1) {
        goToPage(m_currentPage - 1);
    }
}

void PreviewController::goToPage(int pageNumber) {
    if (m_previewMode != QLatin1String("pdf")) {
        return;
    }
    const int clamped = std::clamp(pageNumber, 1, std::max(1, m_pageCount));
    if (clamped == m_currentPage && !m_imageSourceUrl.isEmpty()) {
        return;
    }
    if (renderPdfPage(clamped)) {
        m_currentPage = clamped;
        emit pageChanged();
    }
}

void PreviewController::setZoomFactor(qreal zoom) {
    const qreal clamped = std::clamp(zoom, 0.25, 3.0);
    if (qFuzzyCompare(m_zoomFactor, clamped)) return;
    m_zoomFactor = clamped;
    emit zoomChanged();
}

void PreviewController::zoomIn() {
    setZoomFactor(m_zoomFactor + 0.2);
}

void PreviewController::zoomOut() {
    setZoomFactor(m_zoomFactor - 0.2);
}

void PreviewController::resetZoom() {
    setZoomFactor(1.0);
}

}  // namespace nova::preview
