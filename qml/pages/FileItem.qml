import QtQuick 2.0
import Sailfish.Silica 1.0

// One row of the file system browser (uses the DirModel roles)
ListItem {
    id: item
    property bool selected: false
    property bool dimmed: !model.isDir && !model.isArchive
    property bool iconSelects: false // tapping the icon is separate from tapping the row
    signal iconClicked()

    contentHeight: Theme.itemSizeSmall
    highlighted: down || selected

    Image {
        id: icon
        x: Theme.horizontalPageMargin
        anchors.verticalCenter: parent.verticalCenter
        source: app.iconFor(model.kind)
        width: Theme.iconSizeMedium
        height: width
        sourceSize.width: width
        opacity: item.dimmed ? 0.5 : 1
    }
    MouseArea {
        enabled: item.iconSelects
        width: icon.x + icon.width + Theme.paddingMedium / 2
        height: item.contentHeight
        onClicked: item.iconClicked()
        onPressAndHold: if (item.menu) item.openMenu()
    }
    Column {
        anchors {
            left: icon.right
            leftMargin: Theme.paddingMedium
            right: parent.right
            rightMargin: Theme.horizontalPageMargin
            verticalCenter: parent.verticalCenter
        }
        Label {
            width: parent.width
            text: model.name
            truncationMode: TruncationMode.Fade
            color: item.highlighted ? Theme.highlightColor : (item.dimmed ? Theme.secondaryColor : Theme.primaryColor)
        }
        Label {
            width: parent.width
            visible: !model.isDir
            text: app.sizeText(model.size) + " · " + Format.formatDate(model.modified, Formatter.DateMedium)
            font.pixelSize: Theme.fontSizeExtraSmall
            color: item.highlighted ? Theme.secondaryHighlightColor : Theme.secondaryColor
        }
    }
}
