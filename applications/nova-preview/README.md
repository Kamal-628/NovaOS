# Nova Preview / Quick Look (`nova-preview`)

Multi-format file previewer built with C++20, Qt 6, QML, `Nova.DesignSystem`, and `Nova.AppKit`.

## Supported Formats
- **Images:** PNG, JPEG, WebP, BMP, GIF, SVG (native `QImage` / `QtQuick.Image` with pixel dimensions, zoom, and pan).
- **PDF Documents:** Rendered per-page via `pdfinfo` + `pdftoppm` (`poppler-utils`) into isolated temporary PNGs with page navigation (`Previous`/`Next`), metadata extraction, and zoom.
- **Text & Code:** Plain text, Markdown, JSON, XML, YAML, C++/QML/Rust/shell source files detected via `QMimeDatabase` (bounded 1.5 MB preview).

## Unsupported Formats (Documented)
- Audio/video streams, proprietary Office documents (`.docx`, `.xlsx`, `.pptx`), and compressed archives are intentionally reported as unsupported (`previewMode = "unsupported"`) with MIME metadata rather than faked.
