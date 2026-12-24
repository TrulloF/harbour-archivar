import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

CoverBackground {
    Image {
        anchors.centerIn: parent
        source: "image://theme/icon-m-file-archive-folder"
        width: parent.width * 0.6
        height: width
        sourceSize.width: width
        opacity: 0.15
    }

    Column {
        anchors.centerIn: parent
        width: parent.width - 2 * Theme.paddingLarge
        spacing: Theme.paddingMedium

        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: Archive.isOpen ? Archive.name : "Archivar"
            wrapMode: Text.WrapAnywhere
            maximumLineCount: 3
            truncationMode: TruncationMode.Fade
            color: Theme.highlightColor
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: Archive.isOpen && !Archive.busy
            text: qsTr("%1 Dateien").arg(Archive.fileCount) + (Archive.rootMode ? " · ROOT" : "")
            font.pixelSize: Theme.fontSizeSmall
            color: Theme.secondaryColor
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            visible: Archive.busy && Archive.cancellable
            text: Archive.busyText + "\n" + Math.round(Archive.progress * 100) + " %"
            font.pixelSize: Theme.fontSizeSmall
            wrapMode: Text.Wrap
        }
    }
}
