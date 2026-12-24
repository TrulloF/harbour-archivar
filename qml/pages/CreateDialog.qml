import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

Dialog {
    id: dialog
    property var sources: []

    property string targetFolder: sources.length > 0 ? Archive.folderOf(sources[0]) : ""
    readonly property var formats: ["zip", "7z", "tar.gz", "tar.xz", "tar.bz2", "tar.zst", "tar"]
    readonly property string format: formats[formatBox.currentIndex]
    readonly property string dest: targetFolder + "/" + nameField.text.trim() + "." + format
    readonly property bool exists: Archive.fileExists(dest)
    readonly property bool passwordOk: format !== "zip" || pw1.text === pw2.text

    canAccept: nameField.text.trim().length > 0 && nameField.text.indexOf("/") < 0 && !exists && passwordOk

    SilicaFlickable {
        anchors.fill: parent
        contentHeight: column.height

        Column {
            id: column
            width: parent.width

            DialogHeader {
                acceptText: qsTr("Erstellen")
                title: qsTr("Neues Archiv")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                color: Theme.highlightColor
                text: dialog.sources.length === 1 ? qsTr("„%1“").arg(Archive.fileNameOf(dialog.sources[0]))
                                                  : qsTr("%1 Einträge").arg(dialog.sources.length)
            }
            Item { width: 1; height: Theme.paddingMedium }
            TextField {
                id: nameField
                width: parent.width
                label: dialog.exists ? qsTr("Diese Datei gibt es schon") : qsTr("Name")
                errorHighlight: dialog.exists
                placeholderText: qsTr("Name")
                text: dialog.sources.length === 1 ? Archive.baseNameOf(dialog.sources[0]) : qsTr("Archiv")
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                EnterKey.iconSource: "image://theme/icon-m-enter-accept"
                EnterKey.enabled: dialog.canAccept
                EnterKey.onClicked: dialog.accept()
            }
            ComboBox {
                id: formatBox
                label: "Format"
                menu: ContextMenu {
                    MenuItem { text: "ZIP" }
                    MenuItem { text: "7z" }
                    MenuItem { text: "tar.gz" }
                    MenuItem { text: "tar.xz" }
                    MenuItem { text: "tar.bz2" }
                    MenuItem { text: "tar.zst" }
                    MenuItem { text: qsTr("tar (ohne Kompression)") }
                }
                description: [qsTr("Überall lesbar"), qsTr("Kleinste Dateien, langsamer"),
                              qsTr("Üblich unter Linux"), qsTr("Klein, langsamer"), qsTr("Älter, mittel"),
                              qsTr("Schnell und klein"), qsTr("Nur zusammengefasst")][currentIndex]
            }
            ValueButton {
                label: qsTr("Speichern in")
                value: dialog.targetFolder
                onClicked: pageStack.push(Qt.resolvedUrl("PickDialog.qml"), {
                    mode: "folder", folder: dialog.targetFolder, title: qsTr("Speicherort"), acceptLabel: qsTr("Hierhin"),
                    action: function(f) { dialog.targetFolder = f }
                })
            }
            SectionHeader {
                visible: dialog.format === "zip"
                text: qsTr("Verschlüsselung (optional)")
            }
            PasswordField {
                id: pw1
                visible: dialog.format === "zip"
                width: parent.width
                label: qsTr("Passwort (leer = ohne)")
                placeholderText: qsTr("Passwort (leer = ohne)")
                EnterKey.iconSource: text.length > 0 ? "image://theme/icon-m-enter-next" : "image://theme/icon-m-enter-close"
                EnterKey.onClicked: if (text.length > 0) pw2.focus = true; else focus = false
            }
            PasswordField {
                id: pw2
                visible: dialog.format === "zip" && pw1.text.length > 0
                width: parent.width
                label: dialog.passwordOk ? qsTr("Passwort wiederholen") : qsTr("Die Passwörter stimmen nicht überein")
                placeholderText: qsTr("Passwort wiederholen")
                errorHighlight: !dialog.passwordOk
                EnterKey.iconSource: "image://theme/icon-m-enter-accept"
                EnterKey.enabled: dialog.canAccept
                EnterKey.onClicked: dialog.accept()
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                visible: dialog.format === "zip" && pw1.text.length > 0
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: qsTr("AES-256. Die Dateinamen bleiben lesbar, nur die Inhalte sind verschlüsselt.")
            }
            Label {
                x: Theme.horizontalPageMargin
                width: parent.width - 2 * x
                wrapMode: Text.Wrap
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.secondaryColor
                text: dialog.dest
            }
        }
        VerticalScrollDecorator {}
    }

    onAccepted: Archive.create(dest, format, sources, format === "zip" ? pw1.text : "")
}
