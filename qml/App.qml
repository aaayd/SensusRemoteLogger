// RemoteLogger: asks the service, keeps what the screens show, and says which screen that is
import QtQuick 2.0

Item {
    id: app
    property string title: "RemoteLogger"
    property bool tile: false                     // the half screen
    property bool named: false                    // the unit's banner is above, with the name and the summary
    property bool compact: height < 250           // too small for anything but the summary
    property bool onScreen: true
    property string summary: resting ? "Not running" : !st ? "Starting..." : headline() + (st.server !== "" && st.last_ok ? ", last upload " + ago(st.last_ok) : "")
    signal fullScreenAsked()
    property bool asleep: false                   // opened by the car, not by the user: nothing runs yet
    signal awakeAsked()
    property bool stopped: false                  // from the settings
    property bool resting: !st && (stopped || asleep || silent >= 30)

    property var st: null                         // the service's state, null until it answers
    property int silent: 0                        // how often the service did not answer
    property string page: ""                      // "" the overview; settings, server, token
    property bool trying: false                   // a token was sent, its result is awaited
    property bool giving: false                   // one of them is on its way to the service
    property bool moving: false                   // the server was
    property string serverNote: ""
    property bool ready: st !== null && st.server !== "" && (st.token !== "none" || st.home) && st.token !== "bad"      // both are set
    property string tokenNote: ""

    Service { id: service; base: "http://127.0.0.1:47140/api/" }

    function send(path, done, quiet) {               // quiet: the page itself says what was wrong; a toast would lie over its keys
        service.request("POST", path, function (r) {
            if (!r) toast.say("The app's service did not answer.")
            else if (!r.ok && !quiet) toast.say(r.error)
            if (done) done(r)
            poll()
        })
    }
    function poll() {
        service.request("GET", "state", function (s) {
            if (stopped) return
            if (!s) { if (++silent >= 5) st = null; return }
            silent = 0
            st = s
            if (moving && !s.testing) { moving = false; page = s.home ? "" : s.token === "none" ? "token" : "settings" }
            if (trying && !s.testing) {
                trying = false
                if (s.token === "ok" && s.token_error === "") { page = ""; toast.say("The token is right. Uploads begin.") }
                else if (s.token_error.indexOf("Saved") === 0) { page = ""; toast.say(s.token_error) }
                else tokenNote = s.token_error
            }
        })
    }
    // Only once the service has said that it took it is its state looked at for the result: one asked for just before says nothing about it.
    function useServer(a) { serverNote = ""; giving = true; send("server?value=" + encodeURIComponent(a), function (r) { giving = false; moving = r !== null && r.ok; if (r && !r.ok) serverNote = r.error }, true) }
    function serverShown() { return st ? st.server.replace(/^https?:\/\//, "").replace(/\/files\/$/, "") : "" }
    function useToken(t) { tokenNote = ""; giving = true; send("token?value=" + t, function (r) { giving = false; trying = r !== null && r.ok; if (r && !r.ok) tokenNote = r.error }, true) }

    function ago(t) {
        if (!st || !t) return "never"
        var a = st.now - t
        return a < 0 ? "just now" : a < 60 ? "just now" : a < 3600 ? Math.floor(a / 60) + " min ago" : a < 172800 ? Math.floor(a / 3600) + " h ago" : Math.floor(a / 86400) + " days ago"
    }
    function size(n) { return n < 1024 ? n + " bytes" : n < 1048576 ? Math.round(n / 1024) + " KB" : (n / 1048576).toFixed(1) + " MB" }
    function waiting() { var n = 0; if (st) for (var i = 0; i < st.apps.length; i++) if (st.apps[i].on) n += st.apps[i].waiting; return n }

    // in one line, how things are
    function headline() {
        if (!st.ready || !st.drive) return "Waiting for the car's disk"
        if (st.server === "") return "Set up your log server"
        if (st.token === "none" && !st.home) return "Token needed"
        if (st.token === "bad") return st.home ? "The server wants a token" : "The token is not accepted"
        if (st.connected) return waiting() > 0 ? "Connected, uploading" : "Connected, all uploaded"
        return st.problem !== "" ? "Not connected" : "Connecting"
    }
    function detail() {
        if (st.ready && st.server === "") return "Enter its address and token in Settings. Nothing is sent before."
        if (st.ready && st.token === "none" && !st.home) return "Enter it in Settings."
        if (st.problem !== "") return st.problem + (st.retry > 5 ? ". Next try in " + (st.retry < 90 ? st.retry + " s" : Math.round(st.retry / 60) + " min") : "")
        return st.last_error !== "" ? "Last problem, " + ago(st.last_error_at) + ": " + st.last_error : ""
    }

    Timer { interval: app.trying || app.moving || !app.st ? 500 : 2000; repeat: true; triggeredOnStart: true; running: app.onScreen; onTriggered: app.poll() }

    Item {
        id: area                                      // all but the bar for the full screen
        width: parent.width; height: parent.height - bar.height; visible: !app.compact
        Loader { anchors.fill: parent; visible: app.page === ""; source: app.st ? "Home.qml" : "" }
        Loader { anchors.fill: parent; source: app.page === "settings" ? "Settings.qml" : "" }
        Loader { anchors.fill: parent; sourceComponent: app.page === "token" ? tokenPage : undefined }
        Loader { anchors.fill: parent; sourceComponent: app.page === "server" ? serverPage : undefined }
        Component {
            id: serverPage
            Address { text: app.serverShown(); busy: app.moving || app.giving; note: app.serverNote; onBack: app.page = "settings"; onEdited: app.serverNote = ""; onEntered: app.useServer(address) }
        }
        Component {
            id: tokenPage
            Token { title: app.st && app.st.token !== "none" ? "Change token" : "Enter token"; busy: app.trying || app.giving; note: app.tokenNote; onBack: app.page = "settings"; onEdited: app.tokenNote = ""; onEntered: app.useToken(token) }
        }

        T {
            visible: !app.st && !app.resting; anchors.centerIn: parent; width: parent.width - 80; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: "Starting..."
        }
        Asleep {
            visible: app.resting
            text: app.stopped ? "Stopped." : app.asleep ? "Not running. The car may have opened this screen by itself." : "The app's service does not answer."
            onStart: { app.silent = 0; app.stopped = false; app.awakeAsked() }
        }
        Toast { id: toast }
    }
    FullBar { id: bar; visible: app.tile && !app.compact && app.page !== "server" && app.page !== "token"; anchors.bottom: parent.bottom; width: parent.width; onAsked: app.fullScreenAsked() }
    T { visible: app.compact && !app.named; anchors.centerIn: parent; width: parent.width - 40; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: app.summary }
}
