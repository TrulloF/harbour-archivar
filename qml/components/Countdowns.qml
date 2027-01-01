import QtQuick 2.0
import Sailfish.Silica 1.0

// Deletions that still count down. They live here and not in the list rows: a
// row is destroyed whenever its list is read again or it scrolls away, which
// must neither delete at once (Silica's rule for its own rows) nor cancel.
// CountdownRow shows them in the row of the file.
// Leaving the page or closing the app cancels them.
// Shared by Archivar, Flimmer, Klangfänger, Klangfont and Mattscheibe.
Item {
    id: countdowns

    property int time: 4000
    property var jobs: []

    // the page was left before the time was up
    signal aborted()

    function find(owner, path) {
        for (var i = 0; i < jobs.length; ++i)
            if (jobs[i].owner === owner && jobs[i].path === path)
                return jobs[i]
        return null
    }

    // true if path itself or a folder above it is being deleted already
    function covers(path) {
        return jobs.some(function(j) { return path === j.path || path.indexOf(j.path + "/") === 0 })
    }

    // action runs when the time is up; if it only starts the work (async), the
    // row stays hidden until finish(path)
    function start(owner, path, text, action, async) {
        var job = jobComponent.createObject(countdowns, {
            owner: owner, path: path, text: text, action: action, async: !!async, remaining: time
        })
        jobs = jobs.concat([job])
        job.ready = true
    }

    function finish(path) {
        for (var i = 0; i < jobs.length; ++i)
            if (jobs[i].path === path && jobs[i].due)
                jobs[i].finished = true
    }

    function remove(list) {
        if (list.length === 0)
            return
        jobs = jobs.filter(function(j) { return list.indexOf(j) < 0 })
        // destroy() takes effect later: until then it must not delete any more
        list.forEach(function(j) { j.due = true; j.destroy() })
    }

    function cancel(job) {
        if (!job.due)
            remove([job])
    }

    // cancels everything that still counts down on this page
    function abort(owner) {
        var list = jobs.filter(function(j) { return j.owner === owner && !j.due })
        remove(list)
        if (list.length > 0)
            aborted()
    }

    Component {
        id: jobComponent
        Item {
            id: job
            property Item owner
            property string path
            property string text
            property var action
            property bool async
            property int remaining  // ms, kept while no row shows the countdown
            // The countdowns in the rows, several if the list shows the file more
            // than once. They run side by side: a finger on one stops them all.
            property var bars: []
            readonly property bool held: bars.some(function(b) { return b.touched })
            property bool ready
            property bool due
            property bool finished

            function timeLeft() {
                return Math.max(1, bars.length > 0 ? bars[0]._msRemaining : remaining)
            }

            // the row is gone: keeps the time left
            function drop(bar) {
                remaining = timeLeft()
                bars = bars.filter(function(b) { return b !== bar })
            }

            function expire() {
                if (due)
                    return
                due = true
                action()
                if (!async)
                    finished = true
            }

            Timer {
                interval: Math.max(1, job.remaining)
                running: job.ready && job.bars.length === 0 && !job.due
                onTriggered: job.expire()
            }
            // a little later, so that the list has dropped the row by then
            Timer {
                interval: 200
                running: job.finished
                onTriggered: countdowns.remove([job])
            }
            Connections {
                target: job.owner
                onStatusChanged: if (job.owner.status === PageStatus.Deactivating) countdowns.abort(job.owner)
            }
        }
    }
}
