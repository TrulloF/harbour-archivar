import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

Dialog {
    id: dialog
    property var paths: []        // empty = everything
    property string strip: ""     // archive folder the user is in

    property string targetFolder: Archive.folderOf(Archive.path)
    readonly property string subName: paths.length !== 1 ? Archive.baseNameOf(Archive.path)
                                      : Archive.entry(paths[0]).dir ? app.lastPart(paths[0])
                                      : app.lastPart(paths[0]).replace(/\.[^.]+$/, "")
    readonly property string dest: sub.checked ? targetFolder + "/" + subName : targetFolder
    readonly property int conflictCount: overwrite.checked ? 0 : Archive.conflicts(paths, strip, dest)

    canAccept: targetFolder.length > 0

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height

        Column {
            id: column
            width: parent.width

            DialogHeader {
                acceptText: "Entpacken"
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.highlightColor
                text: dialog.paths.length === 0 ? "Alles aus „" + Archive.name + "“"
                      : dialog.paths.length === 1 ? "„" + app.lastPart(dialog.paths[0]) + "“"
                      : dialog.paths.length + " Einträge"
            }
            Item { width: 1; height: Theme.paddingLarge }

            ValueButton {
                label: "Ziel"
                value: dialog.targetFolder
                onClicked: pageStack.push(Qt.resolvedUrl("PickDialog.qml"), {
                    mode: "folder", folder: dialog.targetFolder, title: "Ziel wählen", acceptLabel: "Hierhin",
                    action: function(f) { dialog.targetFolder = f }
                })
            }
            TextSwitch {
                id: sub
                // one single file needs no folder of its own
                checked: !(dialog.paths.length === 1 && !Archive.entry(dialog.paths[0]).dir)
                text: "In einen eigenen Ordner"
                description: "„" + dialog.subName + "“"
            }
            TextSwitch {
                id: overwrite
                text: "Vorhandene Dateien ersetzen"
                description: "Aus: Dateien, die es am Ziel schon gibt, bleiben unverändert"
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: dialog.conflictCount > 0
                wrapMode: Text.Wrap
                color: Theme.secondaryHighlightColor
                font.pixelSize: Theme.fontSizeSmall
                text: dialog.conflictCount === 1 ? "1 Datei gibt es am Ziel schon, sie wird übersprungen."
                                                 : dialog.conflictCount + " Dateien gibt es am Ziel schon, sie werden übersprungen."
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeExtraSmall
                text: "Ergebnis: " + dialog.dest
            }
        }
        VerticalScrollDecorator {}
    }

    onAccepted: Archive.extract(paths, strip, dest, overwrite.checked)
}
