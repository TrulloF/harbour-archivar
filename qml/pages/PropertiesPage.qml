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
                description: page.entryPath ? "Eintrag im Archiv" : "Archiv"
            }

            // ------------------------------------------------ archive
            DetailItem {
                visible: !page.entryPath
                label: "Ordner"
                value: Archive.folderOf(Archive.path)
            }
            DetailItem {
                visible: !page.entryPath
                label: "Format"
                value: Archive.formatName
            }
            DetailItem {
                visible: !page.entryPath && Archive.formatDetail !== ""
                label: "Genauer"
                value: Archive.formatDetail
            }
            DetailItem {
                visible: !page.entryPath
                label: "Inhalt"
                value: Archive.fileCount + " Dateien, " + Archive.folderCount + " Ordner"
            }
            DetailItem {
                visible: !page.entryPath
                label: "Entpackt"
                value: app.sizeText(Archive.totalSize)
            }
            DetailItem {
                visible: !page.entryPath
                label: "Archivgröße"
                value: app.sizeText(Archive.fileSize)
            }
            DetailItem {
                visible: !page.entryPath && Archive.totalSize > 0
                label: "Verhältnis"
                value: Math.round(Archive.fileSize * 100 / Archive.totalSize) + " %"
            }
            DetailItem {
                visible: !page.entryPath
                label: "Verschlüsselt"
                value: Archive.encrypted ? "ja" : "nein"
            }
            DetailItem {
                visible: !page.entryPath
                label: "Änderbar"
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
                label: "Pfad"
                value: page.entryPath
            }
            DetailItem {
                visible: !!page.entryPath
                label: "Art"
                value: page.e.dir ? "Ordner" : page.e.link ? "Verknüpfung" : "Datei"
            }
            DetailItem {
                visible: !!page.entryPath && !page.e.dir
                label: "Größe"
                value: app.sizeText(page.e.size || 0)
            }
            DetailItem {
                visible: !!page.entryPath && page.e.dir
                label: "Inhalt"
                value: (page.e.count || 0) + " Einträge"
            }
            DetailItem {
                visible: !!page.entryPath && !!page.e.mtime
                label: "Geändert"
                value: page.e.mtime ? Format.formatDate(page.e.mtime, Formatter.DateFull) + " " + Format.formatDate(page.e.mtime, Formatter.TimeValue) : ""
            }
            DetailItem {
                visible: !!page.entryPath && !!page.e.mode
                label: "Rechte"
                value: page.e.mode || ""
            }
            DetailItem {
                visible: !!page.entryPath && !!page.e.link
                label: "Ziel"
                value: page.e.link || ""
            }
            DetailItem {
                visible: !!page.entryPath && !page.e.dir
                label: "Verschlüsselt"
                value: page.e.encrypted ? "ja" : "nein"
            }
            DetailItem {
                visible: !!page.entryPath && !!page.e.implicit
                label: "Hinweis"
                value: "Ordner ohne eigenen Eintrag im Archiv"
            }
        }
        VerticalScrollDecorator {}
    }
}
