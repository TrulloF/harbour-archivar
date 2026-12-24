import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

Dialog {
    id: dialog
    property bool wrong: false

    canAccept: field.text.length > 0

    Column {
        width: parent.width
        spacing: Theme.paddingMedium

        DialogHeader {
            acceptText: qsTr("Öffnen")
            title: qsTr("Passwort")
        }
        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            wrapMode: Text.Wrap
            color: dialog.wrong ? Theme.errorColor : Theme.highlightColor
            text: dialog.wrong ? qsTr("Das Passwort stimmt nicht. Bitte noch einmal versuchen.")
                               : qsTr("„%1“ ist verschlüsselt.").arg(Archive.name)
        }
        PasswordField {
            id: field
            width: parent.width
            focus: true
            EnterKey.iconSource: "image://theme/icon-m-enter-accept"
            EnterKey.onClicked: if (dialog.canAccept) dialog.accept()
        }
    }

    onAccepted: Archive.setPassword(field.text)
    onRejected: Archive.dropPassword()
}
