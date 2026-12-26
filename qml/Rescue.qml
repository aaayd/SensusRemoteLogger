// shown when main.qml cannot be loaded on this unit (view/main.cpp), so that there is never just a black tile.
// It uses no other file and only the plainest items.
import QtQuick 2.0

Item {
    id: plane
    width: 768; height: 1024
    property int safeX: 0
    property int safeY: 0
    property int safeWidth: 0
    property int safeHeight: 0
    property int touchY: 0
    property int layoutState: 0
    signal fullScreenAsked()
    property int asleep: 0
    signal awakeAsked()
    property int freeY: touchY > safeY && layoutState === 3 ? touchY : safeY
    Rectangle {
        x: plane.safeX; y: plane.safeY; color: "#24507e"
        width: plane.safeWidth > 0 ? plane.safeWidth : plane.width
        height: plane.safeHeight > 0 ? plane.safeHeight : plane.height
    }
    Column {
        x: plane.safeX + 40; y: plane.freeY + 40; spacing: 24
        width: (plane.safeWidth > 0 ? plane.safeWidth : plane.width) - 80
        Text { text: "This screen does not work"; color: "#e6e9ea"; font.pixelSize: 40 }
        Text { width: parent.width; wrapMode: Text.WordWrap; color: "#dfe9f3"; font.pixelSize: 28
               text: "Something in this app does not fit this unit. Its service still runs. What went wrong is in this app's view.log in the folder homebrew/logs; Homebrew can copy logs to a USB stick." }
    }
}
