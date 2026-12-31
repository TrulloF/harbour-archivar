import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0
import "components"
import "pages"

ApplicationWindow {
    id: app

    initialPage: Component { StartPage {} }
    cover: Qt.resolvedUrl("cover/CoverPage.qml")
    allowedOrientations: defaultAllowedOrientations
    _defaultPageOrientations: Orientation.All

    property var pending: []
    property var deletions: []
    property string deleting // the file Archive deletes right now
    property alias countdowns: countdowns // deletions still counting down

    function iconFor(kind) {
        // "-dark" is the white icon for dark ambiences, "-light" the black one
        var s = Theme.colorScheme === Theme.LightOnDark ? "-dark" : "-light"
        switch (kind) {
        case "folder": return "image://theme/icon-m-file-folder"
        case "image": return "image://theme/icon-m-file-image"
        case "audio": return "image://theme/icon-m-file-audio"
        case "video": return "image://theme/icon-m-file-video"
        case "archive": return "image://theme/icon-m-file-archive-folder"
        case "pdf": return "image://theme/icon-m-file-pdf" + s
        case "document": return "image://theme/icon-m-file-document" + s
        case "text": return "image://theme/icon-m-file-note" + s
        case "apk": return "image://theme/icon-m-file-apk"
        case "rpm": return "image://theme/icon-m-file-rpm"
        default: return "image://theme/icon-m-file-other" + s
        }
    }

    function lastPart(path) {
        var i = path.lastIndexOf("/")
        return i < 0 ? path : path.substring(i + 1)
    }

    function sizeText(bytes) {
        return Format.formatFileSize(bytes)
    }

    // pushes a page as soon as the page stack is idle (after a dialog closed)
    function pushWhenIdle(url, props) {
        var list = pending
        list.push({ url: url, props: props || {} })
        pending = list
        idleTimer.start()
    }

    // copy or move a file or folder on disk: choose the destination
    function transferDialog(path, move) {
        pageStack.push(Qt.resolvedUrl("pages/PickDialog.qml"), {
            mode: "folder",
            folder: Archive.folderOf(path),
            title: (move ? qsTr("„%1“ verschieben nach") : qsTr("„%1“ kopieren nach")).arg(lastPart(path)),
            acceptLabel: move ? qsTr("Verschieben") : qsTr("Kopieren"),
            action: function(folder) { Archive.transferFile(path, folder, move) }
        })
    }

    // The remorse time is the only safety net, there is no dialog before it. A
    // CountdownRow in the row of the file shows the time.
    function remorseDelete(page, path) {
        if (countdowns.covers(path)) {
            Notices.show(qsTr("Wird schon gelöscht"), Notice.Short, Notice.Bottom)
            return
        }
        countdowns.start(page, path, qsTr("Lösche „%1“").arg(lastPart(path)), function() { deleteFile(path) }, true)
    }

    // after the remorse time; waits while another job runs (an archive opened meanwhile)
    function deleteFile(path) {
        var list = deletions
        list.push(path)
        deletions = list
        if (Archive.busy)
            return // onBusyChanged goes on
        runDeletion()
    }

    function runDeletion() {
        var list = deletions
        if (Archive.busy || list.length === 0)
            return
        var path = list.shift()
        deletions = list
        deleting = path
        Archive.deleteFile(path)
    }

    function openArchive(path) {
        if (!Archive.open(path)) {
            Notices.show(qsTr("Bitte warten: %1").arg(Archive.busyText), Notice.Short, Notice.Bottom)
            return
        }
        pushWhenIdle(Qt.resolvedUrl("pages/ArchivePage.qml"), { folder: "" })
    }

    Timer {
        id: idleTimer
        interval: 50
        repeat: true
        onTriggered: {
            if (pageStack.busy)
                return
            var list = pending
            if (list.length === 0) {
                stop()
                return
            }
            var p = list.shift()
            pending = list
            pageStack.push(p.url, p.props)
        }
    }

    Countdowns {
        id: countdowns
        onAborted: Notices.show(qsTr("Löschen abgebrochen"), Notice.Short, Notice.Bottom)
    }

    // not directly in onBusyChanged: the finished job may start a follow-up first
    Timer {
        id: deletionTimer
        interval: 50
        onTriggered: runDeletion()
    }

    // a progress page for longer work; quick jobs finish before it appears
    Timer {
        id: progressTimer
        interval: 400
        onTriggered: if (Archive.busy && Archive.cancellable) pushWhenIdle(Qt.resolvedUrl("pages/ProgressPage.qml"))
    }

    Connections {
        target: Archive
        onBusyChanged: {
            if (Archive.busy && Archive.cancellable)
                progressTimer.restart()
            if (!Archive.busy && deletions.length > 0)
                deletionTimer.restart()
        }
        onRootFailed: pushWhenIdle(Qt.resolvedUrl("pages/MessageDialog.qml"), { title: qsTr("Root-Modus"), text: message })
        onRootModeChanged: {
            if (!Archive.rootStarting)
                Notices.show(Archive.rootMode ? qsTr("Root-Modus an") : qsTr("Root-Modus aus"), Notice.Short, Notice.Bottom)
        }
        onPasswordRequested: pushWhenIdle(Qt.resolvedUrl("pages/PasswordDialog.qml"), { wrong: wrong })
        onJobFinished: {
            if (kind === "filedelete")
                countdowns.finish(deleting)
            // list, text, unlock and password are handled by the pages
            if (kind === "list" || kind === "unlock" || kind === "password" || (kind === "root" && ok))
                return
            if (!ok) {
                pushWhenIdle(Qt.resolvedUrl("pages/MessageDialog.qml"), { title: qsTr("Fehler"), text: message })
                return
            }
            if (kind === "note") {
                pushWhenIdle(Qt.resolvedUrl("pages/MessageDialog.qml"), { title: qsTr("Hinweis"), text: message })
                return
            }
            if (kind === "create") {
                openArchive(message)
                return
            }
            if (message)
                Notices.show(message, Notice.Long, Notice.Bottom)
        }
    }

    Component.onCompleted: {
        if (startFile)
            openArchive(startFile)
    }
}
