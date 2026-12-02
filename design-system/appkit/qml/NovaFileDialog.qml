import QtQuick
import QtQuick.Dialogs

Item {
    id: root

    property alias title: fileDialog.title
    property alias nameFilters: fileDialog.nameFilters
    property alias fileMode: fileDialog.fileMode

    signal fileSelected(string localPath)

    function openPicker() {
        fileDialog.open()
    }

    FileDialog {
        id: fileDialog
        onAccepted: {
            const urlStr = selectedFile.toString()
            const localPath = urlStr.startsWith("file://") ? decodeURIComponent(urlStr.slice(7)) : urlStr
            root.fileSelected(localPath)
        }
    }
}
