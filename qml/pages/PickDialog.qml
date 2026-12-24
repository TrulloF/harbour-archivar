import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

// Choose files and folders (mode "files") or one folder (mode "folder")
Dialog {
    id: dialog
    property string mode: "files"
    property string title
    property string acceptLabel: qsTr("Auswählen")
    property alias folder: dirModel.folder
    property var action

    property var selected: ({})
    property int selectedCount: 0
    property int selectionRevision: 0

    function toggle(path) {
        var s = selected
        if (s[path])
            delete s[path]
        else
            s[path] = true
        selected = s
        selectedCount = Object.keys(s).length
        selectionRevision++
    }

    canAccept: mode === "folder" ? dirModel.writable : selectedCount > 0

    DirModel {
        id: dirModel
        foldersOnly: dialog.mode === "folder"
    }

    Connections {
        target: Archive
        onRootModeChanged: dirModel.refresh()
    }
    onFolderChanged: list.scrolled = false

    SilicaListView {
        id: list
        // the header gets its full height late and grows upwards, out of view;
        // stay at the top until the user scrolls
        property bool scrolled: false
        onMovementStarted: scrolled = true
        onOriginYChanged: if (!scrolled) contentY = originY
        anchors.fill: parent
        model: dirModel

        header: Column {
            width: parent.width
            DialogHeader {
                acceptText: dialog.mode === "files" && dialog.selectedCount > 0
                            ? dialog.acceptLabel + " (" + dialog.selectedCount + ")" : dialog.acceptLabel
                title: dialog.title
            }
            ComboBox {
                id: placeBox
                readonly property var places: dirModel.places()
                readonly property int place: {
                    // the deepest place that holds the folder
                    var best = -1
                    for (var i = 0; i < places.length; i++) {
                        var p = places[i].path
                        if ((dirModel.folder + "/").indexOf(p === "/" ? p : p + "/") === 0
                                && (best < 0 || p.length > places[best].path.length))
                            best = i
                    }
                    return best
                }
                label: qsTr("Ort")
                value: place >= 0 ? places[place].name : ""
                automaticSelection: false
                currentIndex: -1
                menu: ContextMenu {
                    Repeater {
                        model: placeBox.places
                        MenuItem {
                            text: modelData.name
                            onClicked: dirModel.folder = modelData.path
                        }
                    }
                }
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                text: dirModel.folder
                color: Theme.highlightColor
                font.pixelSize: Theme.fontSizeSmall
                truncationMode: TruncationMode.Fade
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: dialog.mode === "files"
                text: qsTr("Antippen wählt eine Datei. Einen ganzen Ordner wählt ein Tipp auf sein Symbol.")
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: dialog.mode === "folder" && !dirModel.writable
                text: qsTr("In diesen Ordner kann nicht geschrieben werden")
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.errorColor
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
                visible: dialog.mode === "folder" && dirModel.writable
                text: qsTr("Neuer Ordner")
                onClicked: pageStack.push(newFolderDialog)
            }
            MenuItem {
                visible: dialog.mode === "files" && dialog.selectedCount > 0
                text: qsTr("Auswahl aufheben")
                onClicked: {
                    dialog.selected = {}
                    dialog.selectedCount = 0
                    dialog.selectionRevision++
                }
            }
            MenuItem {
                text: dirModel.showHidden ? qsTr("Versteckte Dateien ausblenden") : qsTr("Versteckte Dateien zeigen")
                onClicked: dirModel.showHidden = !dirModel.showHidden
            }
        }

        delegate: FileItem {
            dimmed: false
            selected: dialog.selectionRevision >= 0 && dialog.selected[model.path] === true
            menu: dialog.mode === "files" && model.isDir ? folderMenu : null
            iconSelects: dialog.mode === "files" && model.isDir
            onIconClicked: dialog.toggle(model.path)
            onClicked: {
                if (model.isDir)
                    dirModel.folder = model.path
                else if (dialog.mode === "files")
                    dialog.toggle(model.path)
            }
            Component {
                id: folderMenu
                ContextMenu {
                    MenuItem {
                        text: dialog.selected[model.path] ? qsTr("Ordner abwählen") : qsTr("Ganzen Ordner wählen")
                        onClicked: dialog.toggle(model.path)
                    }
                }
            }
        }

        ViewPlaceholder {
            enabled: list.count === 0
            text: !dirModel.readable ? qsTr("Kein Zugriff auf diesen Ordner")
                  : dialog.mode === "folder" ? (dirModel.onlyHidden ? qsTr("Nur versteckte Unterordner") : qsTr("Keine Unterordner"))
                  : (dirModel.onlyHidden ? qsTr("Nur versteckte Dateien") : qsTr("Leerer Ordner"))
            hintText: dirModel.onlyHidden ? qsTr("Im Menü „Versteckte Dateien zeigen“ wählen") : ""
        }
        VerticalScrollDecorator {}
    }
    RootLabel {}

    Component {
        id: newFolderDialog
        Dialog {
            id: nf
            property string problem: ""
            canAccept: nameField.text.trim().length > 0
            Column {
                width: parent.width
                DialogHeader { acceptText: qsTr("Anlegen"); title: qsTr("Neuer Ordner") }
                TextField {
                    id: nameField
                    width: parent.width
                    label: nf.problem || qsTr("Name")
                    placeholderText: qsTr("Name")
                    errorHighlight: nf.problem !== ""
                    focus: true
                    onTextChanged: nf.problem = ""
                    EnterKey.iconSource: "image://theme/icon-m-enter-accept"
                    EnterKey.enabled: nf.canAccept
                    EnterKey.onClicked: nf.accept()
                }
            }
            onAccepted: {
                var err = dirModel.makeFolder(nameField.text)
                if (err === "")
                    dirModel.folder = dirModel.folder + "/" + nameField.text.trim()
                else
                    Notices.show(err, Notice.Short, Notice.Bottom)
            }
        }
    }

    onAccepted: {
        if (!action)
            return
        if (mode === "folder")
            action(dirModel.folder)
        else
            action(Object.keys(selected))
    }
}
