import QtQuick 2.0

Item {
    id: pg
    Head { id: head; title: "Settings"; onBack: app.page = "" }
    Flickable {
        y: head.height; width: parent.width; height: parent.height - y; clip: true; boundsBehavior: Flickable.StopAtBounds
        contentWidth: width; contentHeight: col.height + 30; flickableDirection: Flickable.VerticalFlick
        Column {
            id: col
            x: 24; width: parent.width - 48; spacing: 22
            Item {
                width: parent.width; height: 72
                T { kind: "head"; text: "Log server" }
                T { objectName: "address"; y: 38; kind: "small"; width: parent.width - 180; text: app.st && app.st.server !== "" ? app.serverShown() + (app.st.home ? ", at home, not encrypted" : "") : "Not set. Everybody uses an own server." }
                Btn { objectName: "server"; anchors.right: parent.right; y: 2; width: 132; kind: app.st && app.st.server === "" ? "fill" : "soft"; label: app.st && app.st.server === "" ? "Enter" : "Change"; onClicked: { app.serverNote = ""; app.page = "server" } }
            }
            Item {
                width: parent.width; height: 72
                T { kind: "head"; text: "Token" }
                T { y: 38; kind: "small"; width: parent.width - 180; text: !app.st || app.st.token === "none" ? (app.st && app.st.home ? "None. A server at home can do without" : "Not set") : app.st.token === "bad" ? "Set, but the server does not accept it" : app.st.token === "ok" ? "Set, and accepted by the server" : "Set, not tried yet" }
                Btn { objectName: "token"; anchors.right: parent.right; y: 2; width: 132; on: app.st !== null && app.st.server !== ""; kind: app.st && app.st.server !== "" && app.st.token === "none" && !app.st.home ? "fill" : "soft"; label: app.st && app.st.token === "none" ? "Enter" : "Change"; onClicked: { app.tokenNote = ""; app.page = "token" } }
            }
            Item {
                width: parent.width; height: about.y + about.height
                T { kind: "head"; text: "Start with the car" }
                T { id: about; y: 38; kind: "small"; width: parent.width - 150; wrapMode: Text.Wrap
                    text: "Off: nothing of this app runs until you open it. On: its service starts about a minute after the car, without a screen. The car may then still block the internet until you open the app. Changes count from the car's next start." }
                Toggle { objectName: "boot"; anchors.right: parent.right; y: 14; on: app.st !== null && app.st.boot; onClicked: app.send("boot?on=" + (on ? 0 : 1)) }
            }
            Item {
                width: parent.width; height: Math.max(stop.height, why.y + why.height)
                T { kind: "head"; text: "Stop the service" }
                T { id: why; y: 38; kind: "small"; width: parent.width - 180; wrapMode: Text.Wrap; text: "Until you open the app again. Do this before removing the app." }
                Btn { id: stop; objectName: "stop"; anchors.right: parent.right; y: 6; label: "Stop"; onClicked: app.send("stop", function (r) { if (r && r.ok) { app.stopped = true; app.page = ""; app.st = null } }) }
            }
            T {
                width: parent.width; kind: "small"; wrapMode: Text.Wrap; lineHeight: 1.15
                text: "RemoteLogger " + (app.st ? app.st.version + "\nSends the logs of all homebrew apps, and those on a USB stick, as they are, to your log server only. It never changes them." : "")
            }
        }
    }
}
