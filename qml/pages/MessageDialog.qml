import QtQuick 2.0
import Sailfish.Silica 1.0

Dialog {
    id: dialog
    property string title
    property string text

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height

        Column {
            id: column
            width: parent.width

            DialogHeader {
                acceptText: "OK"
                cancelText: ""
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                text: dialog.title
                color: Theme.highlightColor
                font.pixelSize: Theme.fontSizeLarge
                wrapMode: Text.Wrap
            }
            Item { width: 1; height: Theme.paddingLarge }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                text: dialog.text
                wrapMode: Text.Wrap
            }
        }
        VerticalScrollDecorator {}
    }
}
