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
                acceptText: qsTr("Entpacken")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.highlightColor
                text: dialog.paths.length === 0 ? qsTr("Alles aus „%1“").arg(Archive.name)
                      : dialog.paths.length === 1 ? qsTr("„%1“").arg(app.lastPart(dialog.paths[0]))
                      : qsTr("%1 Einträge").arg(dialog.paths.length)
            }
            Item { width: 1; height: Theme.paddingLarge }

            ValueButton {
                label: qsTr("Ziel")
                value: dialog.targetFolder
                onClicked: pageStack.push(Qt.resolvedUrl("PickDialog.qml"), {
                    mode: "folder", folder: dialog.targetFolder, title: qsTr("Ziel wählen"), acceptLabel: qsTr("Hierhin"),
                    action: function(f) { dialog.targetFolder = f }
                })
            }
            TextSwitch {
                id: sub
                // one single file needs no folder of its own
                checked: !(dialog.paths.length === 1 && !Archive.entry(dialog.paths[0]).dir)
                text: qsTr("In einen eigenen Ordner")
                description: qsTr("„%1“").arg(dialog.subName)
            }
            TextSwitch {
                id: overwrite
                text: qsTr("Vorhandene Dateien ersetzen")
                description: qsTr("Aus: Dateien, die es am Ziel schon gibt, bleiben unverändert")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: dialog.conflictCount > 0
                wrapMode: Text.Wrap
                color: Theme.secondaryHighlightColor
                font.pixelSize: Theme.fontSizeSmall
                text: dialog.conflictCount === 1 ? qsTr("1 Datei gibt es am Ziel schon, sie wird übersprungen.")
                                                 : qsTr("%1 Dateien gibt es am Ziel schon, sie werden übersprungen.").arg(dialog.conflictCount)
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.secondaryColor
                font.pixelSize: Theme.fontSizeExtraSmall
                text: qsTr("Ergebnis: %1").arg(dialog.dest)
            }
        }
        VerticalScrollDecorator {}
    }

    onAccepted: Archive.extract(paths, strip, dest, overwrite.checked)
}
