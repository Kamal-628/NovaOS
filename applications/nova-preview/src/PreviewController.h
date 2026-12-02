#pragma once

#include <QObject>
#include <QString>
#include <QTemporaryDir>
#include <QVariantMap>

namespace nova::preview {

/**
 * @brief Backend controller for Nova Preview supporting images, PDFs (`poppler-utils`),
 *        text/code files, file metadata, zoom, and page navigation.
 */
class PreviewController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QString filePath READ filePath NOTIFY fileLoaded)
    Q_PROPERTY(QString fileName READ fileName NOTIFY fileLoaded)
    Q_PROPERTY(QString previewMode READ previewMode NOTIFY fileLoaded)
    Q_PROPERTY(QString imageSourceUrl READ imageSourceUrl NOTIFY pageChanged)
    Q_PROPERTY(QString textContent READ textContent NOTIFY fileLoaded)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY fileLoaded)
    Q_PROPERTY(int currentPage READ currentPage NOTIFY pageChanged)
    Q_PROPERTY(qreal zoomFactor READ zoomFactor WRITE setZoomFactor NOTIFY zoomChanged)
    Q_PROPERTY(QVariantMap metadata READ metadata NOTIFY fileLoaded)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY fileLoaded)

public:
    explicit PreviewController(QObject* parent = nullptr);

    QString filePath() const noexcept { return m_filePath; }
    QString fileName() const noexcept { return m_fileName; }
    QString previewMode() const noexcept { return m_previewMode; }
    QString imageSourceUrl() const noexcept { return m_imageSourceUrl; }
    QString textContent() const noexcept { return m_textContent; }
    int pageCount() const noexcept { return m_pageCount; }
    int currentPage() const noexcept { return m_currentPage; }
    qreal zoomFactor() const noexcept { return m_zoomFactor; }
    QVariantMap metadata() const noexcept { return m_metadata; }
    QString statusMessage() const noexcept { return m_statusMessage; }

    Q_INVOKABLE bool openFile(const QString& path);
    Q_INVOKABLE void nextPage();
    Q_INVOKABLE void previousPage();
    Q_INVOKABLE void goToPage(int pageNumber);
    Q_INVOKABLE void setZoomFactor(qreal zoom);
    Q_INVOKABLE void zoomIn();
    Q_INVOKABLE void zoomOut();
    Q_INVOKABLE void resetZoom();

    static int parsePdfPageCount(const QString& pdfInfoOutput);

signals:
    void fileLoaded();
    void pageChanged();
    void zoomChanged();

private:
    bool loadPdfMetadataAndFirstPage(const QString& path);
    bool renderPdfPage(int pageNumber);

    QTemporaryDir m_tempDir;
    QString m_filePath;
    QString m_fileName{QStringLiteral("No File Selected")};
    QString m_previewMode{QStringLiteral("empty")};
    QString m_imageSourceUrl;
    QString m_textContent;
    int m_pageCount = 0;
    int m_currentPage = 1;
    qreal m_zoomFactor = 1.0;
    QVariantMap m_metadata;
    QString m_statusMessage{QStringLiteral("Open an image, PDF, or text file to preview.")};
};

}  // namespace nova::preview
