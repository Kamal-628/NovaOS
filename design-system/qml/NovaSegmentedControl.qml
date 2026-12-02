import QtQuick
import Nova.DesignSystem

NovaGlassSurface {
    id: root

    property var model: []
    property int currentIndex: 0

    signal activated(int index)

    cornerRadius: NovaTheme.cornerRadiusSmall
    implicitWidth: row.implicitWidth + 6
    implicitHeight: NovaTheme.scaled(32)

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 2

        Repeater {
            model: root.model
            delegate: Rectangle {
                required property string modelData
                required property int index

                width: segText.implicitWidth + NovaTheme.scaled(22)
                height: root.implicitHeight - 6
                radius: NovaTheme.cornerRadiusSmall - 2
                color: root.currentIndex === index ? NovaTheme.accentColor : (segMa.containsMouse ? NovaTheme.glassHighlight : "transparent")

                Behavior on color {
                    enabled: !NovaTheme.reducedMotion
                    ColorAnimation { duration: NovaTheme.animationFast }
                }

                Text {
                    id: segText
                    anchors.centerIn: parent
                    text: modelData
                    font.family: NovaTheme.fontFamilySans
                    font.pixelSize: NovaTheme.scaled(12)
                    font.weight: root.currentIndex === index ? Font.DemiBold : Font.Medium
                    color: root.currentIndex === index ? "#FFFFFF" : NovaTheme.textPrimary
                }

                MouseArea {
                    id: segMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.currentIndex = index
                        root.activated(index)
                    }
                }
            }
        }
    }
}
