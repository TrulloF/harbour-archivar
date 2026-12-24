import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

// A name inside the archive: rename an entry or create a folder
Dialog {
    id: dialog
    property string title
    property string acceptText: "OK"
    property string folder        // archive folder the name lives in
    property string initial
    property string except        // path that may keep its name (rename)
    property var action

    readonly property string problem: Archive.checkName(folder, field.text, except)
    canAccept: problem === "" && field.text.trim() !== initial

    Column {
        width: parent.width

        DialogHeader {
            acceptText: dialog.acceptText
            title: dialog.title
        }
        TextField {
            id: field
            width: parent.width
            text: dialog.initial
            label: dialog.problem !== "" && text !== dialog.initial ? dialog.problem : qsTr("Name")
            placeholderText: qsTr("Name")
            focus: true
            errorHighlight: dialog.problem !== "" && text !== dialog.initial
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            EnterKey.iconSource: "image://theme/icon-m-enter-accept"
            EnterKey.onClicked: if (dialog.canAccept) dialog.accept()
            Component.onCompleted: {
                // select the name without its extension
                var dot = text.lastIndexOf(".")
                select(0, dot > 0 ? dot : text.length)
            }
        }
        Label {
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeExtraSmall
            color: Theme.secondaryColor
            text: qsTr("Das Archiv wird dazu neu geschrieben. Das Original bleibt unverändert, bis die neue Fassung geprüft ist.")
        }
    }

    onAccepted: if (action) action(field.text.trim())
}
