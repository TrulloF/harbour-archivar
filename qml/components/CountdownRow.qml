import QtQuick 2.0
import Sailfish.Silica 1.0

// Shows the countdown of a deletion in place of target, the content of a list
// row or grid tile: tap to undo, like in the Files app. See Countdowns.qml.
Item {
    id: row

    property Item countdowns
    property Item owner     // the page
    property string path
    property Item target    // hidden meanwhile; its parent must not be a positioner

    readonly property var job: countdowns && countdowns.jobs.length > 0 ? countdowns.find(owner, path) : null
    property Item bar

    onJobChanged: update()
    Component.onCompleted: update()

    function update() {
        if (bar && (!job || bar.job !== job)) {
            bar.leave()
            bar = null
        }
        if (!job || bar || job.due || !target)
            return
        // Another row may show it already: a list that is read again makes the new
        // row before the old one is gone, or the file is in the list twice.
        job.release()
        bar = barComponent.createObject(target.parent, { job: job })
        // no room for the name in a grid tile
        bar.execute(target, target.width > Screen.width / 2 ? job.text : undefined, undefined, Math.max(1, job.remaining))
        job.bar = bar
    }

    Component {
        id: barComponent
        RemorseItem {
            id: bar
            property var job

            _seconds: Math.ceil(row.countdowns.time / 1000)

            // Time is up or swiped away. Silica also executes when the row is
            // destroyed or the page is left, but not through this function.
            function _trigger() {
                if (!job || job.due)
                    return
                state = "activePending"
                job.expire()
            }

            // tapped; some systems also call it when the page is left
            function cancel() {
                if (!job || job.due)
                    return
                if (job.owner && job.owner.status === PageStatus.Deactivating)
                    row.countdowns.abort(job.owner)
                else
                    row.countdowns.cancel(job)
            }

            // The file is in the list twice and the other row is in charge: undo
            // here, too. Not in cancel(), which Silica also calls without a tap.
            onClicked: {
                var other = job ? null : row.countdowns.find(row.owner, row.path)
                if (other)
                    row.countdowns.cancel(other)
            }

            // gives the row back
            function leave() {
                job = null
                _countdown.stop()
                if ("__silica_remorse_item" in parent)
                    parent.__silica_remorse_item = null
                state = ""
                destroy(500)
            }

            Component.onDestruction: {
                if (job && !job.due && job.bar === bar)
                    job.release()
            }
        }
    }
}
