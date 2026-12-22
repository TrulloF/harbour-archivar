import QtQuick 2.0
import Sailfish.Silica 1.0

// The same layout in all of our apps (github/CLAUDE.md, "About pages"): icon,
// name and version, what the app does, notes, then license and components.
Page {
    id: page

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height + Theme.paddingLarge

        Column {
            id: column
            width: parent.width
            spacing: Theme.paddingLarge

            PageHeader { title: "Über Archivar" }

            Image {
                anchors.horizontalCenter: parent.horizontalCenter
                source: "/usr/share/icons/hicolor/172x172/apps/harbour-archivar.png"
                width: Theme.iconSizeExtraLarge
                height: width
            }

            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Archivar" + " " + appVersion
                font.pixelSize: Theme.fontSizeLarge
                color: Theme.highlightColor
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.highlightColor
                text: "Zeigt, entpackt, ändert und erstellt Archive (ZIP, 7z, tar, tar.gz, tar.xz, tar.bz2, tar.zst). RAR und ISO lassen sich nur lesen. Bilder und Texte im Archiv gibt es als Vorschau."
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryHighlightColor
                text: "Tipp: Ein Tipp auf das Symbol eines Eintrags im Archiv wählt ihn aus, langes Drücken zeigt alle Aktionen."
            }

            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeSmall
                color: Theme.secondaryColor
                text: "Lizenz: MIT\nBenutzt " + libarchiveVersion + " (BSD-Lizenz)."
            }
        }

        VerticalScrollDecorator {}
    }
}
