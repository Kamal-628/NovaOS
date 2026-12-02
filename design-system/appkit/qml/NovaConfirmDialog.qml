import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

Item {
    id: root

    property bool open: false
    property string heading: "Confirm Action"
    property string message: ""
    property string confirmText: "Confirm"
    property bool destructive: true

    signal confirmed()
    signal cancelled()

    anchors.fill: parent
    visible: open
    z: 95

    function ask(titleText, bodyText, actionText, isDestructive) {
        heading = titleText
        message = bodyText
        confirmText = actionText || "Confirm"
        destructive = (isDestructive !== undefined) ? isDestructive : true
        open = true
        dialogCard.forceActiveFocus()
    }

    Keys.onEscapePressed: {
        open = false
        cancelled()
    }

    Rectangle {
        anchors.fill: parent
        color: "#88000000"
        MouseArea {
            anchors.fill: parent
            onClicked: {
                root.open = false
                root.cancelled()
            }
        }
    }

    NovaGlassSurface {
        id: dialogCard
        width: Math.min(parent.width - 60, 420)
        height: col.implicitHeight + 36
        anchors.centerIn: parent
        elevated: true
        dropShadow: true
        cornerRadius: NovaTheme.cornerRadiusLarge

        ColumnLayout {
            id: col
            anchors.fill: parent
            anchors.margins: 18
            spacing: 14

            Text {
                Layout.fillWidth: true
                text: root.heading
                font.family: NovaTheme.fontFamilySans
                font.pixelSize: 16
                font.weight: Font.Bold
                color: NovaTheme.textPrimary
            }

            Text {
                Layout.fillWidth: true
                text: root.message
                wrapMode: Text.WordWrap
                font.family: NovaTheme.fontFamilySans
                font.pixelSize: 13
                color: NovaTheme.textSecondary
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Item { Layout.fillWidth: true }

                NovaButton {
                    text: "Cancel"
                    onClicked: {
                        root.open = false
                        root.cancelled()
                    }
                }

                NovaButton {
                    text: root.confirmText
                    primary: true
                    onClicked: {
                        root.open = false
                        root.confirmed()
                    }
                }
            }
        }
    }
}
