import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

Page {
    id: page
    backNavigation: false

    // closes itself once the work is done
    Timer {
        interval: 100
        repeat: true
        running: true
        onTriggered: {
            if (!Archive.busy && !pageStack.busy && page.status === PageStatus.Active) {
                stop()
                pageStack.pop()
            }
        }
    }

    Column {
        anchors.centerIn: parent
        width: parent.width - 2 * Theme.horizontalPageMargin
        spacing: Theme.paddingLarge

        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: Archive.busyText || "Bitte warten …"
            color: Theme.highlightColor
            font.pixelSize: Theme.fontSizeLarge
            wrapMode: Text.Wrap
        }
        ProgressBar {
            width: parent.width
            minimumValue: 0
            maximumValue: 1
            value: Archive.progress
            valueText: Math.round(Archive.progress * 100) + " %"
            label: Archive.fileJob ? "" : Archive.name
        }
        Button {
            anchors.horizontalCenter: parent.horizontalCenter
            text: "Abbrechen"
            enabled: Archive.cancellable
            onClicked: Archive.cancel()
        }
        Label {
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: "Beim Ändern bleibt das Original unverändert, bis die neue Fassung vollständig geprüft ist."
            visible: !Archive.fileJob && Archive.busyText.indexOf("Entpacke") !== 0 && Archive.busyText.indexOf("Bereite") !== 0
            wrapMode: Text.Wrap
            font.pixelSize: Theme.fontSizeExtraSmall
            color: Theme.secondaryColor
        }
    }
}
