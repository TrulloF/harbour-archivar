import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0
import "../components"

Page {
    id: page

    property var recent: Archive.recent()

    Connections {
        target: Archive
        onRecentChanged: page.recent = Archive.recent()
    }
    onStatusChanged: {
        if (status === PageStatus.Activating) {
            recent = Archive.recent()
            places = dirModel.places()
        }
    }
    // a memory card or network drive may have come or gone meanwhile, and
    // other apps may have deleted archives
    Connections {
        target: Qt.application
        onActiveChanged: {
            if (Qt.application.active) {
                page.places = dirModel.places()
                page.recent = Archive.recent()
            }
        }
    }

    DirModel { id: dirModel } // only for its list of places
    RemorsePopup { id: clearRemorse }
    property var places: dirModel.places()

    SilicaListView {
        id: list
        anchors.fill: parent
        model: page.recent

        header: Column {
            width: parent.width
            PageHeader { title: "Archivar" }
            SectionHeader { text: qsTr("Archiv öffnen aus") }
            Repeater {
                model: page.places
                BackgroundItem {
                    id: place
                    width: list.width
                    height: Theme.itemSizeSmall
                    onClicked: pageStack.push(Qt.resolvedUrl("BrowserPage.qml"), { folder: modelData.path })
                    Icon {
                        id: placeIcon
                        x: Theme.horizontalPageMargin
                        anchors.verticalCenter: parent.verticalCenter
                        source: modelData.icon
                        highlighted: place.highlighted
                    }
                    Label {
                        anchors {
                            left: placeIcon.right
                            leftMargin: Theme.paddingMedium
                            right: parent.right
                            rightMargin: Theme.horizontalPageMargin
                            verticalCenter: parent.verticalCenter
                        }
                        text: modelData.name
                        truncationMode: TruncationMode.Fade
                        color: place.highlighted ? Theme.highlightColor : Theme.primaryColor
                    }
                }
            }
            SectionHeader {
                text: qsTr("Zuletzt geöffnet")
                visible: list.count > 0
            }
        }

        PullDownMenu {
            busy: Archive.rootStarting
            MenuItem {
                text: qsTr("Über Archivar")
                onClicked: pageStack.push(Qt.resolvedUrl("AboutPage.qml"))
            }
            MenuItem {
                visible: !Archive.rootMode && !Archive.rootStarting && !Archive.busy
                text: qsTr("Root-Modus starten")
                onClicked: pageStack.push(Qt.resolvedUrl("RootDialog.qml"))
            }
            MenuItem {
                visible: Archive.rootMode && !Archive.busy
                text: qsTr("Root-Modus beenden")
                onClicked: Archive.stopRoot()
            }
            MenuItem {
                visible: list.count > 0
                text: qsTr("Verlauf löschen")
                onClicked: clearRemorse.execute(qsTr("Verlauf wird gelöscht"), function() { Archive.clearRecent() })
            }
            MenuItem {
                text: qsTr("Neues Archiv erstellen")
                onClicked: pageStack.push(Qt.resolvedUrl("PickDialog.qml"), {
                    mode: "files",
                    acceptLabel: qsTr("Weiter"),
                    title: qsTr("Was soll ins Archiv?"),
                    action: function(paths) {
                        app.pushWhenIdle(Qt.resolvedUrl("CreateDialog.qml"), { sources: paths })
                    }
                })
            }
        }

        delegate: ListItem {
            id: item
            contentHeight: Theme.itemSizeMedium
            CountdownRow {
                countdowns: app.countdowns
                owner: page
                path: modelData.path
                target: item.contentItem
            }
            menu: Component {
                ContextMenu {
                    MenuItem {
                        visible: modelData.exists
                        text: qsTr("Kopieren")
                        enabled: !Archive.busy
                        onClicked: app.transferDialog(modelData.path, false)
                    }
                    MenuItem {
                        visible: modelData.exists
                        text: qsTr("Verschieben")
                        enabled: !Archive.busy
                        onClicked: app.transferDialog(modelData.path, true)
                    }
                    MenuItem {
                        visible: modelData.exists
                        text: qsTr("Löschen")
                        enabled: !Archive.busy
                        onClicked: app.remorseDelete(page, modelData.path)
                    }
                    MenuItem {
                        text: qsTr("Aus der Liste entfernen")
                        onClicked: Archive.forgetRecent(modelData.path)
                    }
                }
            }
            onClicked: {
                if (Archive.fileExists(modelData.path)) {
                    app.openArchive(modelData.path)
                    return
                }
                Notices.show(modelData.exists ? qsTr("Die Datei gibt es nicht mehr")
                                              : qsTr("Die Datei ist derzeit nicht erreichbar"), Notice.Short, Notice.Bottom)
                page.recent = Archive.recent() // last: this deletes the item
            }

            Image {
                id: icon
                x: Theme.horizontalPageMargin
                anchors.verticalCenter: parent.verticalCenter
                source: app.iconFor("archive")
                width: Theme.iconSizeMedium
                height: width
                opacity: modelData.exists ? 1 : 0.4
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
                    text: modelData.name
                    truncationMode: TruncationMode.Fade
                    color: item.highlighted ? Theme.highlightColor : (modelData.exists ? Theme.primaryColor : Theme.secondaryColor)
                }
                Label {
                    width: parent.width
                    text: (modelData.exists ? app.sizeText(modelData.size) + " · " : qsTr("derzeit nicht erreichbar · ")) + modelData.folder
                    font.pixelSize: Theme.fontSizeExtraSmall
                    truncationMode: TruncationMode.Fade
                    color: item.highlighted ? Theme.secondaryHighlightColor : Theme.secondaryColor
                }
            }
        }

        VerticalScrollDecorator {}
    }
    RootLabel { view: list }
}
