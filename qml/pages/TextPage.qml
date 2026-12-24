import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

Page {
    id: page
    property string path
    property bool wrap: true
    property bool loading: true
    property string content
    property bool truncated
    property bool binary
    property string error

    allowedOrientations: Orientation.All

    Connections {
        target: Archive
        onTextReady: {
            if (path !== page.path)
                return
            page.loading = false
            page.content = text
            page.truncated = truncated
            page.binary = binary
            page.error = error
        }
    }

    // the archive may still be busy with something else
    Timer {
        id: start
        interval: 200
        repeat: true
        running: true
        triggeredOnStart: true
        onTriggered: {
            if (Archive.busy)
                return
            stop()
            Archive.loadText(page.path)
        }
    }

    SilicaFlickable {
        id: flick
        anchors.fill: parent
        contentWidth: page.wrap ? width : Math.max(width, textLabel.implicitWidth + 2 * Theme.horizontalPageMargin)
        contentHeight: column.height + Theme.paddingLarge

        PullDownMenu {
            MenuItem {
                text: page.wrap ? qsTr("Zeilenumbruch aus") : qsTr("Zeilenumbruch an")
                onClicked: page.wrap = !page.wrap
            }
            MenuItem {
                text: qsTr("Mit App öffnen")
                onClicked: Archive.openExternally(page.path)
            }
        }

        Column {
            id: column
            width: flick.contentWidth

            PageHeader {
                width: flick.width
                title: app.lastPart(page.path)
                description: page.binary ? (page.truncated ? qsTr("Binärdatei, Hexansicht der ersten 16 KB") : qsTr("Binärdatei, Hexansicht"))
                             : page.truncated ? qsTr("Nur die ersten 512 KB") : ""
            }
            Label {
                id: textLabel
                x: Theme.horizontalPageMargin
                width: page.wrap ? flick.width - 2 * Theme.horizontalPageMargin : implicitWidth
                text: page.content
                textFormat: Text.PlainText
                wrapMode: page.wrap ? Text.WrapAnywhere : Text.NoWrap
                font.family: "monospace"
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.primaryColor
            }
        }
        HorizontalScrollDecorator {}
        VerticalScrollDecorator {}
    }

    BusyLabel {
        running: page.loading
        text: qsTr("Lade …")
    }
    ViewPlaceholder {
        enabled: !page.loading && (page.error !== "" || page.content === "")
        text: page.error !== "" ? page.error : qsTr("Leere Datei")
    }
}
