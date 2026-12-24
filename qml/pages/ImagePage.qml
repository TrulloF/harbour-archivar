import QtQuick 2.0
import Sailfish.Silica 1.0
import Archivar 1.0

// Images of one archive folder, swipe for the next one, pinch or double tap to zoom
Page {
    id: page
    property var paths: []
    property int startIndex: 0
    property bool chrome: true

    allowedOrientations: Orientation.All
    // render at most this size: large enough for zooming, sharp SVG
    readonly property int renderSize: Math.min(4096, Math.max(Screen.width, Screen.height) * 2)

    Rectangle {
        anchors.fill: parent
        color: "black"
        opacity: page.chrome ? 0 : 1
        Behavior on opacity { FadeAnimator {} }
    }

    SilicaListView {
        id: view
        anchors.fill: parent
        model: page.paths
        orientation: ListView.Horizontal
        snapMode: ListView.SnapOneItem
        highlightRangeMode: ListView.StrictlyEnforceRange
        boundsBehavior: Flickable.StopAtBounds
        cacheBuffer: width
        interactive: !(currentItem && currentItem.zoomed)
        Component.onCompleted: positionViewAtIndex(page.startIndex, ListView.Beginning)
        currentIndex: page.startIndex

        delegate: Item {
            id: slide
            width: view.width
            height: view.height
            property bool zoomed: flick.contentWidth > flick.width + 1

            SilicaFlickable {
                id: flick
                anchors.fill: parent
                contentWidth: width
                contentHeight: height
                clip: true

                function resetZoom() {
                    contentWidth = width
                    contentHeight = height
                    contentX = 0
                    contentY = 0
                }
                onWidthChanged: resetZoom()
                onHeightChanged: resetZoom()

                PinchArea {
                    width: Math.max(flick.contentWidth, flick.width)
                    height: Math.max(flick.contentHeight, flick.height)
                    property real startWidth
                    property real startHeight
                    onPinchStarted: {
                        startWidth = flick.contentWidth
                        startHeight = flick.contentHeight
                    }
                    onPinchUpdated: {
                        flick.contentX += pinch.previousCenter.x - pinch.center.x
                        flick.contentY += pinch.previousCenter.y - pinch.center.y
                        var w = Math.min(Math.max(startWidth * pinch.scale, flick.width), flick.width * 8)
                        flick.resizeContent(w, w * startHeight / startWidth, pinch.center)
                    }
                    onPinchFinished: flick.returnToBounds()

                    Image {
                        id: img
                        width: flick.contentWidth
                        height: flick.contentHeight
                        fillMode: Image.PreserveAspectFit
                        source: Archive.imageSource(modelData)
                        sourceSize.width: page.renderSize
                        sourceSize.height: page.renderSize
                        asynchronous: true
                        smooth: true

                        MouseArea {
                            anchors.fill: parent
                            onClicked: page.chrome = !page.chrome
                            onDoubleClicked: {
                                if (slide.zoomed) {
                                    flick.resetZoom()
                                } else {
                                    flick.resizeContent(flick.width * 3, flick.height * 3, Qt.point(mouse.x, mouse.y))
                                    flick.returnToBounds()
                                }
                            }
                        }
                    }
                }
            }

            BusyIndicator {
                anchors.centerIn: parent
                size: BusyIndicatorSize.Large
                running: img.status === Image.Loading
            }
            Label {
                anchors.centerIn: parent
                width: parent.width - 2 * Theme.horizontalPageMargin
                visible: img.status === Image.Error
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                color: Theme.secondaryHighlightColor
                text: qsTr("Dieses Bild kann nicht angezeigt werden")
            }
        }
    }

    Rectangle {
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: info.height + 2 * Theme.paddingMedium
        visible: page.chrome
        gradient: Gradient {
            GradientStop { position: 0; color: "transparent" }
            GradientStop { position: 1; color: Theme.rgba("black", 0.7) }
        }
        Column {
            id: info
            x: Theme.horizontalPageMargin
            width: parent.width - 2 * x
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Theme.paddingMedium
            property var e: page.paths.length > 0 ? Archive.entry(page.paths[view.currentIndex]) : ({})
            property var item: view.currentItem
            Label {
                width: parent.width
                text: info.e.name || ""
                truncationMode: TruncationMode.Fade
                color: "white"
            }
            Label {
                width: parent.width
                font.pixelSize: Theme.fontSizeExtraSmall
                color: Theme.rgba("white", 0.7)
                text: (view.currentIndex + 1) + " / " + page.paths.length + " · " + app.sizeText(info.e.size || 0)
            }
        }
    }
}
