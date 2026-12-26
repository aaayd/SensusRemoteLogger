// an on/off switch; it shows what the service says, not what was touched
import QtQuick 2.0

Rectangle {
    id: sw
    property bool on: false
    signal clicked()
    width: 104; height: 54; radius: 27; color: on ? "#ffffff" : "#40000000"; border.width: 2; border.color: "#b0ffffff"
    Rectangle { width: 40; height: 40; radius: 20; y: 7; x: sw.on ? sw.width - 47 : 7; color: sw.on ? "#1f6db3" : "#ffffff"; Behavior on x { NumberAnimation { duration: 120 } } }
    MouseArea { anchors.fill: parent; anchors.margins: -10; onClicked: sw.clicked() }
}
