import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

Page {
    id: page

    property var recent: Archive.recent()

    Connections {
        target: Archive
        onRecentChanged: page.recent = Archive.recent()
    }
    onStatusChanged: if (status === PageStatus.Activating) recent = Archive.recent()

    SilicaListView {
        id: list
        anchors.fill: parent
        model: page.recent

        header: Column {
            width: parent.width
            PageHeader { title: "Archivar" }
            SectionHeader {
                text: "Zuletzt geöffnet"
                visible: list.count > 0
            }
        }

        PullDownMenu {
            busy: Archive.rootStarting
            MenuItem {
                visible: !Archive.rootMode && !Archive.rootStarting && !Archive.busy
                text: "Root-Modus starten"
                onClicked: pageStack.push(Qt.resolvedUrl("RootDialog.qml"))
            }
            MenuItem {
                visible: Archive.rootMode && !Archive.busy
                text: "Root-Modus beenden"
                onClicked: Archive.stopRoot()
            }
            MenuItem {
                text: "Neues Archiv erstellen"
                onClicked: pageStack.push(Qt.resolvedUrl("PickDialog.qml"), {
                    mode: "files",
                    acceptLabel: "Weiter",
                    title: "Was soll ins Archiv?",
                    action: function(paths) {
                        app.pushWhenIdle(Qt.resolvedUrl("CreateDialog.qml"), { sources: paths })
                    }
                })
            }
            MenuItem {
                text: "Archiv öffnen"
                onClicked: pageStack.push(Qt.resolvedUrl("BrowserPage.qml"))
            }
        }

        delegate: ListItem {
            id: item
            contentHeight: Theme.itemSizeMedium
            menu: Component {
                ContextMenu {
                    MenuItem {
                        visible: modelData.exists
                        text: "Kopieren"
                        enabled: !Archive.busy
                        onClicked: app.transferDialog(modelData.path, false)
                    }
                    MenuItem {
                        visible: modelData.exists
                        text: "Verschieben"
                        enabled: !Archive.busy
                        onClicked: app.transferDialog(modelData.path, true)
                    }
                    MenuItem {
                        visible: modelData.exists
                        text: "Löschen"
                        enabled: !Archive.busy
                        onClicked: app.remorseDelete(page, modelData.path)
                    }
                    MenuItem {
                        text: "Aus der Liste entfernen"
                        onClicked: Archive.forgetRecent(modelData.path)
                    }
                }
            }
            onClicked: {
                if (!modelData.exists) {
                    Notices.show("Die Datei gibt es nicht mehr", Notice.Short, Notice.Bottom)
                    return
                }
                app.openArchive(modelData.path)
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
                    text: (modelData.exists ? app.sizeText(modelData.size) + " · " : "nicht mehr vorhanden · ") + modelData.folder
                    font.pixelSize: Theme.fontSizeExtraSmall
                    truncationMode: TruncationMode.Fade
                    color: item.highlighted ? Theme.secondaryHighlightColor : Theme.secondaryColor
                }
            }
        }

        ViewPlaceholder {
            enabled: list.count === 0
            text: "Noch keine Archive geöffnet"
            hintText: "Zum Öffnen oder Erstellen nach unten ziehen"
        }
        VerticalScrollDecorator {}
    }
    RootLabel { view: list }
}
