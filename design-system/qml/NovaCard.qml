import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

NovaGlassSurface {
    id: root

    property string heading: ""
    default property alias cardContent: innerColumn.data

    implicitHeight: layout.implicitHeight + 28
    cornerRadius: NovaTheme.cornerRadiusMedium

    ColumnLayout {
        id: layout
        anchors.fill: parent
        anchors.margins: 14
        spacing: 10

        Text {
            visible: root.heading.length > 0
            text: root.heading
            font.family: NovaTheme.fontFamilySans
            font.pixelSize: NovaTheme.scaled(14)
            font.weight: Font.DemiBold
            color: NovaTheme.textPrimary
        }

        ColumnLayout {
            id: innerColumn
            Layout.fillWidth: true
            spacing: 8
        }
    }
}
