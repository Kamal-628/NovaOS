import QtQuick
import Nova.DesignSystem

Item {
    id: root

    property var values: []
    property color strokeColor: NovaTheme.accentColor

    implicitHeight: 96
    clip: true

    onValuesChanged: canvas.requestPaint()

    Connections {
        target: NovaTheme
        function onThemeChanged() { canvas.requestPaint() }
    }

    Rectangle {
        anchors.fill: parent
        radius: NovaTheme.cornerRadiusSmall
        color: NovaTheme.darkMode ? "#260F172A" : "#18FFFFFF"
        border.width: 1
        border.color: NovaTheme.glassBorder
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        anchors.margins: 4

        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            if (width <= 8 || height <= 8) return

            // Horizontal reference lines (25%, 50%, 75%)
            ctx.strokeStyle = NovaTheme.darkMode ? "rgba(148,163,184,0.16)" : "rgba(15,23,42,0.12)"
            ctx.lineWidth = 1
            for (let g = 1; g <= 3; ++g) {
                const gy = height * (g / 4.0)
                ctx.beginPath()
                ctx.moveTo(0, gy)
                ctx.lineTo(width, gy)
                ctx.stroke()
            }

            const pts = root.values || []
            if (pts.length === 0) return

            const n = Math.max(2, pts.length)
            ctx.beginPath()
            for (let i = 0; i < pts.length; ++i) {
                const x = (pts.length === 1) ? width : (i / (n - 1)) * width
                const clamped = Math.max(0, Math.min(100, Number(pts[i])))
                const y = height - (clamped / 100.0) * (height - 4) - 2
                if (i === 0) ctx.moveTo(x, y)
                else ctx.lineTo(x, y)
            }

            ctx.strokeStyle = root.strokeColor
            ctx.lineWidth = 2.2
            ctx.stroke()

            // Soft area fill below curve
            const lastX = (pts.length === 1) ? width : width
            ctx.lineTo(lastX, height)
            ctx.lineTo(0, height)
            ctx.closePath()
            ctx.fillStyle = Qt.rgba(root.strokeColor.r, root.strokeColor.g, root.strokeColor.b, 0.16)
            ctx.fill()
        }
    }
}
