// the service does not run: the unit opened the app again by itself when the car started, or it was stopped. The user can start it
import QtQuick 2.0

Column {
    property string text: ""
    signal start()
    anchors.centerIn: parent; width: parent.width - 80; spacing: 24
    T { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: parent.text }
    Btn { objectName: "start"; anchors.horizontalCenter: parent.horizontalCenter; width: 260; kind: "fill"; label: "Start"; onClicked: parent.start() }
}
