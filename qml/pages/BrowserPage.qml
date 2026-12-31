import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0
import "../components"

// Browse the file system and open an archive
Page {
    id: page
    property alias folder: dirModel.folder
    onFolderChanged: app.countdowns.abort(page)

    DirModel { id: dirModel }

    Connections {
        target: Archive
        onRootModeChanged: dirModel.refresh()
        onJobFinished: if (kind.indexOf("file") === 0) dirModel.refresh()
    }

    onStatusChanged: if (status === PageStatus.Activating) dirModel.refresh()

    SilicaListView {
        id: list
        anchors.fill: parent
        model: dirModel

        header: Column {
            width: parent.width
            PageHeader {
                title: app.lastPart(dirModel.folder) || "/"
                description: dirModel.folder
            }
            BackgroundItem {
                visible: dirModel.folder !== "/"
                height: Theme.itemSizeSmall
                onClicked: dirModel.folder = dirModel.parentFolder()
                Image {
                    id: upIcon
                    x: Theme.horizontalPageMargin
                    anchors.verticalCenter: parent.verticalCenter
                    source: "image://theme/icon-m-up"
                }
                Label {
                    anchors {
                        left: upIcon.right
                        leftMargin: Theme.paddingMedium
                        verticalCenter: parent.verticalCenter
                    }
                    text: qsTr("Übergeordneter Ordner")
                    color: parent.highlighted ? Theme.highlightColor : Theme.primaryColor
                }
            }
        }

        PullDownMenu {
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
                text: dirModel.showHidden ? qsTr("Versteckte Dateien ausblenden") : qsTr("Versteckte Dateien zeigen")
                onClicked: dirModel.showHidden = !dirModel.showHidden
            }
        }

        delegate: FileItem {
            id: item
            menu: fileMenu
            CountdownRow {
                countdowns: app.countdowns
                owner: page
                path: model.path
                target: item.contentItem
            }
            onClicked: {
                if (model.isDir)
                    dirModel.folder = model.path
                else
                    app.openArchive(model.path)
            }
            Component {
                id: fileMenu
                ContextMenu {
                    MenuItem {
                        text: qsTr("Kopieren")
                        enabled: !Archive.busy
                        onClicked: app.transferDialog(model.path, false)
                    }
                    MenuItem {
                        text: qsTr("Verschieben")
                        enabled: !Archive.busy
                        onClicked: app.transferDialog(model.path, true)
                    }
                    MenuItem {
                        text: qsTr("Löschen")
                        enabled: !Archive.busy
                        onClicked: app.remorseDelete(page, model.path)
                    }
                }
            }
        }

        ViewPlaceholder {
            enabled: list.count === 0
            text: !dirModel.readable ? qsTr("Kein Zugriff auf diesen Ordner")
                  : dirModel.onlyHidden ? qsTr("Nur versteckte Dateien") : qsTr("Leerer Ordner")
            hintText: !dirModel.readable ? (Archive.rootMode ? "" : qsTr("Im Root-Modus geht es (Menü)"))
                      : dirModel.onlyHidden ? qsTr("Im Menü „Versteckte Dateien zeigen“ wählen") : ""
        }
        VerticalScrollDecorator {}
    }
    RootLabel { view: list }
}
