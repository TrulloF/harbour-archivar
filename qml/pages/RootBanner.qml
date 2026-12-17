import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

// Marks every page while root mode is on
Rectangle {
    anchors {
        top: parent.top
        left: parent.left
        topMargin: Theme.paddingSmall
        leftMargin: Theme.paddingSmall
    }
    z: 100
    visible: Archive.rootMode || Archive.rootStarting
    width: label.width + 2 * Theme.paddingMedium
    height: label.height + Theme.paddingSmall
    radius: height / 2
    color: Archive.rootStarting ? Theme.rgba(Theme.highlightBackgroundColor, 0.6) : Theme.rgba("#c0392b", 0.9)

    Label {
        id: label
        anchors.centerIn: parent
        text: Archive.rootStarting ? "root …" : "ROOT"
        font.pixelSize: Theme.fontSizeExtraSmall
        font.bold: true
        color: "white"
    }
}
