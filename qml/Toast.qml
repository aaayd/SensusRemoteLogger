// a message at the bottom that goes away by itself
import QtQuick 2.0

Rectangle {
    id: toast
    property string text: ""
    function say(t) { text = t; time.restart() }
    visible: text !== ""; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 20
    width: Math.min(parent.width - 40, said.implicitWidth + 56); height: said.height + 32; radius: 16; color: "#f0101820"
    T { id: said; anchors.centerIn: parent; width: Math.min(implicitWidth, toast.parent.width - 96); wrapMode: Text.Wrap; maximumLineCount: 4; horizontalAlignment: Text.AlignHCenter; text: toast.text }
    MouseArea { anchors.fill: parent; onClicked: toast.text = "" }
    Timer { id: time; interval: 6000; onTriggered: toast.text = "" }
}
