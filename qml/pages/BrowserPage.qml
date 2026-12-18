import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

// Browse the file system and open an archive
Page {
    id: page
    property alias folder: dirModel.folder

    DirModel { id: dirModel }

    Connections {
        target: Archive
        onRootModeChanged: dirModel.refresh()
        onJobFinished: if (kind.indexOf("file") === 0) dirModel.refresh()
    }

    function transfer(path, move) {
        pageStack.push(Qt.resolvedUrl("PickDialog.qml"), {
            mode: "folder",
            folder: dirModel.folder,
            title: "„" + app.lastPart(path) + "“ " + (move ? "verschieben nach" : "kopieren nach"),
            acceptLabel: move ? "Verschieben" : "Kopieren",
            action: function(folder) { Archive.transferFile(path, folder, move) }
        })
    }

    function confirmDelete(path, isDir) {
        pageStack.push(Qt.resolvedUrl("ConfirmDialog.qml"), {
            title: "„" + app.lastPart(path) + "“ löschen?",
            text: (isDir ? "Der Ordner wird mit seinem ganzen Inhalt endgültig gelöscht."
                         : "Die Datei wird endgültig gelöscht.") + "\n\n" + path,
            acceptText: "Löschen",
            action: function() {
                Remorse.popupAction(page, "Lösche „" + app.lastPart(path) + "“",
                                    function() { app.deleteFile(path) })
            }
        })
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
                    text: "Übergeordneter Ordner"
                    color: parent.highlighted ? Theme.highlightColor : Theme.primaryColor
                }
            }
        }

        PullDownMenu {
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
                text: dirModel.showHidden ? "Versteckte Dateien ausblenden" : "Versteckte Dateien zeigen"
                onClicked: dirModel.showHidden = !dirModel.showHidden
            }
            Repeater {
                model: dirModel.places()
                MenuItem {
                    text: modelData.name
                    onClicked: dirModel.folder = modelData.path
                }
            }
        }

        delegate: FileItem {
            menu: fileMenu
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
                        text: "Kopieren"
                        enabled: !Archive.busy
                        onClicked: page.transfer(model.path, false)
                    }
                    MenuItem {
                        text: "Verschieben"
                        enabled: !Archive.busy
                        onClicked: page.transfer(model.path, true)
                    }
                    MenuItem {
                        text: "Löschen"
                        enabled: !Archive.busy
                        onClicked: page.confirmDelete(model.path, model.isDir)
                    }
                }
            }
        }

        ViewPlaceholder {
            enabled: list.count === 0
            text: !dirModel.readable ? "Kein Zugriff auf diesen Ordner"
                  : dirModel.onlyHidden ? "Nur versteckte Dateien" : "Leerer Ordner"
            hintText: !dirModel.readable ? (Archive.rootMode ? "" : "Im Root-Modus geht es (Menü)")
                      : dirModel.onlyHidden ? "Im Menü „Versteckte Dateien zeigen“ wählen" : ""
        }
        VerticalScrollDecorator {}
    }
    RootLabel { view: list }
}
