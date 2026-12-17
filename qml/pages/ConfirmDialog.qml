import QtQuick 2.0
import Sailfish.Silica 1.0

Dialog {
    id: dialog
    property string title
    property string text
    property string acceptText: "OK"
    property var action

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height

        Column {
            id: column
            width: parent.width
            spacing: Theme.paddingMedium

            DialogHeader {
                acceptText: dialog.acceptText
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                text: dialog.title
                color: Theme.highlightColor
                font.pixelSize: Theme.fontSizeLarge
                wrapMode: Text.Wrap
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                text: dialog.text
                wrapMode: Text.Wrap
            }
        }
        VerticalScrollDecorator {}
    }

    onAccepted: if (action) action()
}
