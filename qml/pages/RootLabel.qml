import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

// Marks every page while root mode is on: small text in the upper left corner, above the title line
Label {
    // Set on pages whose header scrolls away, so the text moves with it instead of covering the list
    property Item view

    x: Theme.horizontalPageMargin
    y: Theme.paddingSmall + (view && view.headerItem ? view.headerItem.y - view.contentY : 0)
    z: 100
    visible: Archive.rootMode || Archive.rootStarting
    text: Archive.rootStarting ? qsTr("Root …") : "Root"
    font.pixelSize: Theme.fontSizeExtraSmall
    color: Archive.rootStarting ? Theme.secondaryHighlightColor : Theme.errorColor
}
