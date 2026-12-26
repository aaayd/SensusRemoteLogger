// a page to type one thing: its name, what is typed, a line of help or what was wrong, and the keys
import QtQuick 2.0

Item {
    id: pg
    property string title: ""
    property string shown: ""
    property string help: ""
    property string note: ""                      // what was wrong with it
    property string save: "Save"
    property bool good: false                     // it can be saved
    property bool busy: false
    property bool fixed: false                    // letters of the same width
    property alias rows: keys.rows
    property alias most: keys.most
    signal back()
    signal press(string key)
    signal done()

    Btn { objectName: "back"; x: 8; y: app.tile ? 2 : 10; height: app.tile ? 60 : 72; kind: "icon"; icon: "arrow_back"; onClicked: pg.back() }
    T { kind: "title"; x: 90; y: app.tile ? 12 : 26; width: ok.x - x - 12; text: pg.title }
    Btn { id: ok; objectName: "save"; anchors.right: parent.right; anchors.rightMargin: 16; y: app.tile ? 2 : 10; height: app.tile ? 60 : 72; kind: "fill"; label: pg.busy ? "Trying..." : pg.save; on: pg.good && !pg.busy; onClicked: pg.done() }
    Rectangle {
        id: field
        x: 16; y: app.tile ? 68 : 108; width: parent.width - 32; height: app.tile ? 56 : 92; radius: 18; color: "#40000000"; border.width: 2; border.color: pg.note !== "" ? "#ffb74d" : "#90ffffff"
        T {
            objectName: "typed"; anchors.centerIn: parent; width: parent.width - 40; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideLeft; text: pg.shown
            font.pixelSize: pg.fixed ? (app.tile ? 34 : 42) : (app.tile ? 26 : 30); font.bold: pg.fixed; font.family: pg.fixed ? "Courier New" : head.font.family
        }
        T { id: head; visible: false }
    }
    T {
        x: 24; y: field.y + field.height + (app.tile ? 4 : 24); width: parent.width - 48; kind: app.tile ? "small" : "body"; wrapMode: Text.Wrap; maximumLineCount: app.tile ? 1 : 5
        color: pg.note !== "" ? "#ffd38a" : "#d8ffffff"; text: pg.note !== "" ? pg.note : pg.help
    }
    Keyboard { id: keys; anchors.bottom: parent.bottom; anchors.bottomMargin: 10; x: 10; width: parent.width - 20; keyH: app.tile ? (rows.length > 3 ? 48 : 58) : 78; gap: app.tile ? 6 : 10; onPress: if (!pg.busy) pg.press(key) }
}
