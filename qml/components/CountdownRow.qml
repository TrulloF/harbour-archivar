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
    property Item leaving   // the previous one while it fades out

    onJobChanged: update()
    Component.onCompleted: update()

    function update() {
        if (bar && bar.job !== job) {
            leaving = bar
            bar = null
            leaving.leave()
        }
        if (!job || bar || job.due || !target)
            return
        // still fading: the new one would take the hidden row for its normal state
        if (leaving)
            leaving.finish()
        bar = barComponent.createObject(target.parent, { job: job })
        // no room for the name in a grid tile
        bar.execute(target, target.width > Screen.width / 2 ? job.text : undefined, undefined, job.timeLeft())
        job.bars = job.bars.concat([bar])
    }

    Component {
        id: barComponent
        RemorseItem {
            id: bar
            property var job
            readonly property bool touched: down || drag.active
            readonly property bool due: !!job && job.due
            property Item content

            _seconds: Math.ceil(row.countdowns.time / 1000)

            // Time is up or swiped away. Silica also executes when the row is
            // destroyed or the page is left, but not through this function.
            function _trigger() {
                if (job)
                    job.expire()
            }

            // also when another row of the same file was swiped away
            onDueChanged: {
                if (due) {
                    _countdown.stop()
                    state = "activePending"
                }
            }

            // a finger on another row of the same file
            Binding {
                target: bar._countdown
                property: "paused"
                value: true
                when: !!bar.job && bar.job.held && !bar.touched && bar._countdown.running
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

            // gives the row back
            function leave() {
                job = null
                content = row.target
                _countdown.stop()
                if ("__silica_remorse_item" in parent)
                    parent.__silica_remorse_item = null
                state = ""
                destroy(500)
            }

            // ends the fading of leave() at once
            function finish() {
                state = "destroying"
                visible = false
                if (content)
                    content.opacity = 1
            }

            Component.onDestruction: {
                if (job && !job.due)
                    job.drop(bar)
            }
        }
    }
}
