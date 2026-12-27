import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

// Properties of the archive, or of one entry when entryPath is set
Page {
    id: page
    property string entryPath: ""
    readonly property var e: entryPath ? Archive.entry(entryPath) : ({})

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        Column {
            id: column
            width: parent.width

            PageHeader {
                title: page.entryPath ? page.e.name : Archive.name
                description: page.entryPath ? qsTr("Eintrag im Archiv") : qsTr("Archiv")
            }

            // ------------------------------------------------ archive
            DetailItem {
                visible: !page.entryPath
                label: qsTr("Ordner")
                value: Archive.folderOf(Archive.path)
            }
            DetailItem {
                visible: !page.entryPath
                label: "Format"
                value: Archive.formatName
            }
            DetailItem {
                visible: !page.entryPath && Archive.formatDetail !== ""
                label: qsTr("Genauer")
                value: Archive.formatDetail
            }
            DetailItem {
                visible: !page.entryPath
                label: qsTr("Inhalt")
                value: qsTr("%1 Dateien, %2 Ordner").arg(Archive.fileCount).arg(Archive.folderCount)
            }
            DetailItem {
                visible: !page.entryPath
                label: qsTr("Entpackt")
                value: app.sizeText(Archive.totalSize)
            }
            DetailItem {
                visible: !page.entryPath
                label: qsTr("Archivgröße")
                value: app.sizeText(Archive.fileSize)
            }
            DetailItem {
                visible: !page.entryPath && Archive.totalSize > 0
                label: qsTr("Verhältnis")
                value: Math.round(Archive.fileSize * 100 / Archive.totalSize) + " %"
            }
            DetailItem {
                visible: !page.entryPath
                label: qsTr("Verschlüsselt")
                value: Archive.encrypted ? "ja" : "nein"
            }
            DetailItem {
                visible: !page.entryPath
                label: qsTr("Änderbar")
                value: Archive.writable ? "ja" : "nein"
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: !page.entryPath && !Archive.writable
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryHighlightColor
                text: Archive.readOnlyReason
            }

            // ------------------------------------------------ entry
            DetailItem {
                visible: !!page.entryPath
                label: qsTr("Pfad")
                value: page.entryPath
            }
            DetailItem {
                visible: !!page.entryPath
                label: qsTr("Art")
                value: page.e.dir ? qsTr("Ordner") : page.e.link ? qsTr("Verknüpfung") : qsTr("Datei")
            }
            DetailItem {
                visible: !!page.entryPath && !page.e.dir
                label: qsTr("Größe")
                value: app.sizeText(page.e.size || 0)
            }
            DetailItem {
                visible: !!page.entryPath && page.e.dir
                label: qsTr("Inhalt")
                value: qsTr("%1 Einträge").arg(page.e.count || 0)
            }
            DetailItem {
                visible: !!page.entryPath && !!page.e.mtime
                label: qsTr("Geändert")
                value: page.e.mtime ? Format.formatDate(page.e.mtime, Formatter.DateFull) + " " + Format.formatDate(page.e.mtime, Formatter.TimeValue) : ""
            }
            DetailItem {
                visible: !!page.entryPath && !!page.e.mode
                label: qsTr("Rechte")
                value: page.e.mode || ""
            }
            DetailItem {
                visible: !!page.entryPath && !!page.e.link
                label: qsTr("Ziel")
                value: page.e.link || ""
            }
            DetailItem {
                visible: !!page.entryPath && !page.e.dir
                label: qsTr("Verschlüsselt")
                value: page.e.encrypted ? "ja" : "nein"
            }
            DetailItem {
                visible: !!page.entryPath && !!page.e.implicit
                label: qsTr("Hinweis")
                value: qsTr("Ordner ohne eigenen Eintrag im Archiv")
            }

            Item { width: 1; height: Theme.paddingLarge; visible: actions.visible }

            // a tap in the list previews images and texts and opens the rest with
            // an app; here is the other way
            ButtonLayout {
                id: actions
                readonly property bool previewed: page.e.kind === "image" || page.e.kind === "text"
                visible: !!page.entryPath && !!page.e.path && (!page.e.dir || Archive.writable)
                Button {
                    visible: !page.e.dir
                    text: actions.previewed ? qsTr("Mit App öffnen") : qsTr("Als Text anzeigen")
                    onClicked: {
                        if (actions.previewed)
                            Archive.openExternally(page.entryPath)
                        else
                            pageStack.push(Qt.resolvedUrl("TextPage.qml"), { path: page.entryPath })
                    }
                }
                Button {
                    visible: Archive.writable
                    text: qsTr("Umbenennen")
                    // back to the list: this page shows the old name
                    onClicked: pageStack.push(Qt.resolvedUrl("NameDialog.qml"), {
                        title: qsTr("Umbenennen"), acceptText: qsTr("Umbenennen"),
                        folder: Archive.parentOf(page.entryPath), initial: page.e.name, except: page.entryPath,
                        acceptDestination: pageStack.previousPage(page), acceptDestinationAction: PageStackAction.Pop,
                        action: function(name) { Archive.rename(page.entryPath, name) }
                    })
                }
            }
        }
        VerticalScrollDecorator {}
    }
}
