import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

// One folder inside the open archive ("" = top level)
Page {
    id: page
    property string folder: ""

    property var items: Archive.revision >= 0 && Archive.isOpen ? Archive.folder(folder) : []
    property bool selecting: false
    property var selected: ({})
    property int selectedCount: 0
    property int selectionRevision: 0
    property var pendingEntry: null   // waiting for the password

    function toggle(path) {
        var s = selected
        if (s[path])
            delete s[path]
        else
            s[path] = true
        selected = s
        selectedCount = Object.keys(s).length
        selectionRevision++
    }

    // the icon of a row selects it, without the menu; the last one ends the selection
    function toggleByIcon(path) {
        selecting = true
        toggle(path)
        if (selectedCount === 0)
            endSelection()
    }

    function clearSelection() {
        selected = {}
        selectedCount = 0
        selectionRevision++
    }

    function endSelection() {
        selecting = false
        selected = {}
        selectedCount = 0
        selectionRevision++
    }

    function selectAll() {
        var s = {}
        for (var i = 0; i < items.length; ++i)
            s[items[i].path] = true
        selected = s
        selectedCount = items.length
        selectionRevision++
    }

    function preview(e) {
        if (e.encrypted && !Archive.hasPassword) {
            // ask for the password first, then come back here
            pendingEntry = e
            Archive.unlock(e.path)
            return
        }
        if (e.kind === "image") {
            var imgs = Archive.imagesIn(folder)
            pageStack.push(Qt.resolvedUrl("ImagePage.qml"), { paths: imgs, startIndex: Math.max(0, imgs.indexOf(e.path)) })
        } else if (e.kind === "text") {
            pageStack.push(Qt.resolvedUrl("TextPage.qml"), { path: e.path })
        } else {
            Archive.openExternally(e.path)
        }
    }

    function extractDialog(paths) {
        pageStack.push(Qt.resolvedUrl("ExtractDialog.qml"), { paths: paths, strip: folder })
    }

    function confirmDelete(paths) {
        var one = paths.length === 1
        pageStack.push(Qt.resolvedUrl("ConfirmDialog.qml"), {
            title: one ? qsTr("„%1“ aus dem Archiv löschen?").arg(app.lastPart(paths[0]))
                       : qsTr("%1 Einträge aus dem Archiv löschen?").arg(paths.length),
            text: qsTr("Ordner werden mit ihrem ganzen Inhalt gelöscht. Das Archiv wird dazu neu geschrieben; das Original bleibt unverändert, bis die neue Fassung geprüft ist."),
            acceptText: qsTr("Löschen"),
            action: function() { Archive.remove(paths); page.endSelection() }
        })
    }

    function addFiles() {
        pageStack.push(Qt.resolvedUrl("PickDialog.qml"), {
            mode: "files",
            title: qsTr("Hinzufügen nach „%1“").arg(folder || Archive.name),
            acceptLabel: qsTr("Hinzufügen"),
            action: function(paths) {
                var n = Archive.addConflicts(paths, page.folder)
                if (n > 0) {
                    app.pushWhenIdle(Qt.resolvedUrl("ConfirmDialog.qml"), {
                        title: n === 1 ? qsTr("1 Eintrag wird ersetzt") : qsTr("%1 Einträge werden ersetzt").arg(n),
                        text: qsTr("Im Archiv gibt es schon Einträge mit diesen Namen. Sie werden durch die gewählten Dateien ersetzt."),
                        acceptText: qsTr("Ersetzen"),
                        action: function() { Archive.addFiles(paths, page.folder) }
                    })
                } else {
                    Archive.addFiles(paths, page.folder)
                }
            }
        })
    }

    Connections {
        target: Archive
        onJobFinished: {
            if (kind === "unlock" && page.pendingEntry) {
                var e = page.pendingEntry
                page.pendingEntry = null
                if (ok)
                    page.preview(e)
            }
            if (kind === "password")
                page.pendingEntry = null
        }
    }

    SilicaListView {
        id: list
        anchors.fill: parent
        anchors.bottomMargin: panel.visibleSize
        clip: panel.expanded
        model: page.items

        header: PageHeader {
            title: page.folder ? app.lastPart(page.folder) : (Archive.name || qsTr("Archiv"))
            description: page.selecting ? qsTr("%1 ausgewählt").arg(page.selectedCount)
                         : page.folder ? Archive.name + "/" + page.folder
                         : Archive.isOpen ? Archive.formatName + " · " + qsTr("%1 Dateien").arg(Archive.fileCount) + " · " + app.sizeText(Archive.totalSize)
                         : ""
        }

        PullDownMenu {
            busy: Archive.busy
            visible: Archive.isOpen
            MenuItem {
                visible: Archive.isOpen && !Archive.writable && !Archive.rootMode && Archive.rootWouldHelp
                text: qsTr("Im Root-Modus bearbeiten")
                onClicked: pageStack.push(Qt.resolvedUrl("RootDialog.qml"))
            }
            MenuItem {
                text: qsTr("Eigenschaften")
                onClicked: pageStack.push(Qt.resolvedUrl("PropertiesPage.qml"))
            }
            MenuItem {
                visible: Archive.writable
                text: qsTr("Neuer Ordner")
                onClicked: pageStack.push(Qt.resolvedUrl("NameDialog.qml"), {
                    title: qsTr("Neuer Ordner"), acceptText: qsTr("Anlegen"), folder: page.folder,
                    action: function(name) { Archive.makeFolder(page.folder, name) }
                })
            }
            MenuItem {
                visible: Archive.writable
                text: qsTr("Dateien hinzufügen")
                onClicked: page.addFiles()
            }
            MenuItem {
                visible: list.count > 0 && !page.selecting
                text: page.folder ? qsTr("Diesen Ordner entpacken") : qsTr("Alles entpacken")
                onClicked: page.extractDialog(page.folder ? [page.folder] : [])
            }
        }

        delegate: ListItem {
            id: item
            property var e: modelData
            contentHeight: Theme.itemSizeMedium
            highlighted: down || (page.selectionRevision >= 0 && page.selected[e.path] === true)
            menu: page.selecting ? null : contextMenu

            onClicked: {
                if (page.selecting)
                    page.toggle(e.path)
                else if (e.dir)
                    pageStack.push(Qt.resolvedUrl("ArchivePage.qml"), { folder: e.path })
                else
                    page.preview(e)
            }

            Item {
                id: iconBox
                x: Theme.horizontalPageMargin
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.iconSizeMedium
                height: width

                Image {
                    anchors.fill: parent
                    source: app.iconFor(item.e.kind)
                    sourceSize.width: width
                    visible: thumb.status !== Image.Ready
                }
                Image {
                    id: thumb
                    anchors.fill: parent
                    // thumbnails only where single entries are cheap to read
                    source: Archive.fastAccess && item.e.kind === "image" && !item.e.encrypted && item.e.size < 8000000
                            ? Archive.imageSource(item.e.path) : ""
                    sourceSize.width: width * 2
                    sourceSize.height: height * 2
                    fillMode: Image.PreserveAspectCrop
                    asynchronous: true
                    clip: true
                }
                Image {
                    visible: item.e.encrypted
                    anchors { right: parent.right; bottom: parent.bottom }
                    source: "image://theme/icon-s-secure"
                }
            }
            MouseArea {
                width: iconBox.x + iconBox.width + Theme.paddingMedium / 2
                height: item.contentHeight
                onClicked: page.toggleByIcon(item.e.path)
                onPressAndHold: if (!page.selecting) item.openMenu()
            }
            Column {
                anchors {
                    left: iconBox.right
                    leftMargin: Theme.paddingMedium
                    right: parent.right
                    rightMargin: Theme.horizontalPageMargin
                    verticalCenter: parent.verticalCenter
                }
                Label {
                    width: parent.width
                    text: item.e.name
                    truncationMode: TruncationMode.Fade
                    color: item.highlighted ? Theme.highlightColor : Theme.primaryColor
                }
                Label {
                    width: parent.width
                    text: item.e.dir ? (item.e.count === 1 ? qsTr("1 Eintrag") : qsTr("%1 Einträge").arg(item.e.count))
                                     : app.sizeText(item.e.size)
                                       + (item.e.mtime ? " · " + Format.formatDate(item.e.mtime, Formatter.DateMedium) : "")
                                       + (item.e.link ? " → " + item.e.link : "")
                    font.pixelSize: Theme.fontSizeExtraSmall
                    truncationMode: TruncationMode.Fade
                    color: item.highlighted ? Theme.secondaryHighlightColor : Theme.secondaryColor
                }
            }

            Component {
                id: contextMenu
                ContextMenu {
                    MenuItem {
                        visible: !item.e.dir
                        text: item.e.kind === "image" || item.e.kind === "text" ? qsTr("Vorschau") : qsTr("Mit App öffnen")
                        onClicked: page.preview(item.e)
                    }
                    MenuItem {
                        visible: !item.e.dir && item.e.kind !== "text" && item.e.kind !== "image"
                        text: qsTr("Als Text anzeigen")
                        onClicked: pageStack.push(Qt.resolvedUrl("TextPage.qml"), { path: item.e.path })
                    }
                    MenuItem {
                        visible: !item.e.dir && (item.e.kind === "text" || item.e.kind === "image")
                        text: qsTr("Mit App öffnen")
                        onClicked: Archive.openExternally(item.e.path)
                    }
                    MenuItem {
                        text: qsTr("Auswählen")
                        onClicked: page.toggleByIcon(item.e.path)
                    }
                    MenuItem {
                        text: qsTr("Entpacken …")
                        onClicked: page.extractDialog([item.e.path])
                    }
                    MenuItem {
                        visible: Archive.writable
                        text: qsTr("Umbenennen")
                        onClicked: pageStack.push(Qt.resolvedUrl("NameDialog.qml"), {
                            title: qsTr("Umbenennen"), acceptText: qsTr("Umbenennen"), folder: page.folder,
                            initial: item.e.name, except: item.e.path,
                            action: function(name) { Archive.rename(item.e.path, name) }
                        })
                    }
                    MenuItem {
                        visible: Archive.writable
                        text: qsTr("Löschen")
                        onClicked: page.confirmDelete([item.e.path])
                    }
                    MenuItem {
                        text: qsTr("Eigenschaften")
                        onClicked: pageStack.push(Qt.resolvedUrl("PropertiesPage.qml"), { entryPath: item.e.path })
                    }
                }
            }
        }

        ViewPlaceholder {
            enabled: !Archive.loading && list.count === 0
            text: !Archive.isOpen ? (Archive.error || qsTr("Das Archiv ist nicht geöffnet"))
                  : page.folder && !Archive.exists(page.folder) ? qsTr("Diesen Ordner gibt es nicht mehr")
                  : qsTr("Leerer Ordner")
            hintText: !Archive.isOpen && Archive.error ? qsTr("Zurück wischen, um eine andere Datei zu wählen") : ""
        }
        VerticalScrollDecorator {}
    }

    BusyLabel {
        running: Archive.loading
        text: qsTr("Lese Archiv …")
    }

    RootLabel { view: list }

    DockedPanel {
        id: panel
        width: parent.width
        height: Theme.itemSizeLarge
        dock: Dock.Bottom
        open: page.selecting

        Row {
            anchors.centerIn: parent
            spacing: Theme.paddingLarge

            IconButton {
                icon.source: "image://theme/icon-m-select-all"
                onClicked: page.selectedCount === page.items.length ? page.clearSelection() : page.selectAll()
            }
            IconButton {
                icon.source: "image://theme/icon-m-device-download"
                enabled: page.selectedCount > 0
                onClicked: page.extractDialog(Object.keys(page.selected))
            }
            IconButton {
                visible: Archive.writable
                icon.source: "image://theme/icon-m-delete"
                enabled: page.selectedCount > 0
                onClicked: page.confirmDelete(Object.keys(page.selected))
            }
            IconButton {
                icon.source: "image://theme/icon-m-cancel"
                onClicked: page.endSelection()
            }
        }
    }
}
