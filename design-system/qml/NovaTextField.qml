import QtQuick
import Nova.DesignSystem

NovaGlassSurface {
    id: root

    property alias text: input.text
    property alias echoMode: input.echoMode
    property string placeholderText: ""

    onActiveFocusChanged: if (activeFocus) input.forceActiveFocus()

    implicitWidth: 240
    implicitHeight: 36
    cornerRadius: NovaTheme.cornerRadiusSmall
    border.color: input.activeFocus ? NovaTheme.accentColor : NovaTheme.glassBorder
    border.width: input.activeFocus ? 1.5 : 1

    TextInput {
        id: input
        anchors.fill: parent
        anchors.leftMargin: 12
        anchors.rightMargin: 12
        verticalAlignment: TextInput.AlignVCenter
        color: NovaTheme.textPrimary
        selectionColor: NovaTheme.accentColor
        font.pixelSize: 13
        clip: true
    }

    Text {
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: 12
        visible: input.text.length === 0
        text: root.placeholderText
        font.pixelSize: 13
        color: NovaTheme.textMuted
    }
}
