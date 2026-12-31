// the overview: how it goes, and the apps whose logs are uploaded
import QtQuick 2.0

Item {
    id: pg
    property var st: app.st
    property bool good: st.connected && st.problem === ""

    property bool brief: app.tile && app.named    // the headline is in the banner: here only what is wrong

    Title { id: title; visible: !app.tile; width: parent.width }
    Rectangle {
        id: card
        visible: !pg.brief || app.detail() !== ""
        x: 16; y: app.tile ? 4 : title.height; width: parent.width - 32; height: !visible ? 0 : pg.brief ? 64 : app.tile ? 96 : 60 + words.height; radius: 18; color: "#30000000"
        Ic { x: 20; size: pg.brief ? 36 : app.tile ? 44 : 56; anchors.verticalCenter: parent.verticalCenter; name: pg.good ? "check_circle" : !app.ready || pg.st.problem !== "" ? "warning" : "cloud_queue" }
        Column {
            id: words
            x: pg.brief ? 72 : app.tile ? 82 : 98; width: parent.width - x - 20; anchors.verticalCenter: parent.verticalCenter; spacing: app.tile ? 2 : 6
            T { objectName: "headline"; visible: !pg.brief; kind: "head"; width: parent.width; font.pixelSize: app.tile ? 25 : 30; text: app.headline() }
            T { kind: app.tile ? "small" : "body"; width: parent.width; visible: !pg.brief && (!app.tile || app.detail() === ""); text: "Last upload: " + app.ago(pg.st.last_ok) }
            T { objectName: "detail"; kind: "small"; width: parent.width; visible: app.detail() !== ""; wrapMode: Text.Wrap; maximumLineCount: app.tile ? 2 : 4; color: pg.st.problem !== "" ? "#ffd38a" : "#d8ffffff"; text: app.detail() }
        }
    }
    Row {
        id: buttons
        x: 16; y: card.y + card.height + (!card.visible ? 0 : app.tile ? 8 : 16); spacing: 12
        Btn { objectName: "now"; height: app.tile ? 58 : 72; width: (pg.width - 44) / 2; kind: app.ready ? "fill" : "soft"; label: pg.st.busy ? "Uploading..." : "Upload now"; on: app.ready && !pg.st.busy; onClicked: app.send("now") }
        Btn { objectName: "settings"; height: app.tile ? 58 : 72; width: (pg.width - 44) / 2; kind: app.ready ? "soft" : "fill"; label: "Settings"; onClicked: app.page = "settings" }
    }
    ListView {
        id: list
        x: 16; y: buttons.y + buttons.height + (app.tile ? 8 : 18); width: parent.width - 32; height: parent.height - y - 10; clip: true; boundsBehavior: Flickable.StopAtBounds; spacing: 8
        model: pg.st.apps.length                  // a number, so that the list keeps its place when the state is new
        delegate: Rectangle {
            property var a: index < app.st.apps.length ? app.st.apps[index] : ({ name: "", usb: false, present: false, on: false, files: 0, waiting: 0, last: 0 })
            width: list.width; height: app.tile ? 72 : 92; radius: 16; color: "#2a000000"
            T { x: 20; y: app.tile ? 8 : 14; kind: "head"; width: parent.width - (a.usb && a.present ? (app.tile ? 245 : 270) : 170); text: a.usb ? "USB stick" : a.name }
            T {
                x: 20; y: app.tile ? 40 : 50; kind: "small"; width: parent.width - (a.usb && a.present ? (app.tile ? 245 : 270) : 170)
                text: a.usb && !a.present ? "No stick in the car" + (a.last ? ", last " + app.ago(a.last) : "") : a.files + (a.files === 1 ? " log" : " logs") + (a.on ? a.waiting > 0 ? ", " + app.size(a.waiting) + " waiting" : ", all uploaded" : ", not uploaded") + (a.last ? ", last " + app.ago(a.last) : "")
            }
            Btn {
                objectName: "dump"
                visible: a.usb && a.present
                anchors.right: parent.right; anchors.rightMargin: 112
                anchors.verticalCenter: parent.verticalCenter
                width: app.tile ? 110 : 132; height: app.tile ? 48 : 56
                kind: "soft"
                label: pg.st.dumping ? "Dumping..." : "Dump"
                on: !pg.st.dumping
                onClicked: app.send("dump")
            }
            Toggle { objectName: "app:" + a.name; anchors.right: parent.right; anchors.rightMargin: 20; anchors.verticalCenter: parent.verticalCenter; on: a.on; onClicked: app.send("app?name=" + encodeURIComponent(a.name) + "&on=" + (a.on ? 0 : 1)) }
        }
        T { visible: pg.st.apps.length === 0; x: 8; y: 12; width: parent.width - 16; wrapMode: Text.Wrap; color: "#d8ffffff"; text: pg.st.drive ? "No app has written a log yet. New ones appear here by themselves." : "" }
    }
}
