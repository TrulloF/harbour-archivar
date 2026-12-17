import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

Dialog {
    id: dialog
    canAccept: field.text.length > 0

    Column {
        width: parent.width
        spacing: Theme.paddingMedium

        DialogHeader {
            acceptText: "Starten"
            title: "Root-Modus"
        }
        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            wrapMode: Text.Wrap
            color: Theme.highlightColor
            text: "Archivar kann dann alle Dateien lesen und ändern, auch die des Systems. Bitte mit Bedacht verwenden."
        }
        PasswordField {
            id: field
            width: parent.width
            label: "Root-Passwort (Entwicklermodus)"
            placeholderText: "Root-Passwort (Entwicklermodus)"
            focus: true
            EnterKey.iconSource: "image://theme/icon-m-enter-accept"
            EnterKey.onClicked: if (dialog.canAccept) dialog.accept()
        }
        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeExtraSmall
            color: Theme.secondaryColor
            text: "Das Passwort wird nicht gespeichert, nur einmal an devel-su übergeben. "
                  + "Neue Dateien bekommen den Besitzer des Ordners, in dem sie entstehen; geänderte Archive behalten ihren Besitzer. "
                  + "Der Root-Modus endet mit Archivar oder über das Menü."
        }
    }

    onAccepted: {
        Archive.startRoot(field.text)
        field.text = ""
    }
}
