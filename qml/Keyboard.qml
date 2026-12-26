// keys to type with: the unit gives apps none
import QtQuick 2.0

Column {
    id: keys
    property var rows: []
    property int most: 10                         // keys in the longest row; in one that is as long, DEL is no wider than the others
    property int keyH: 60
    property int gap: 8
    signal press(string key)                      // "DEL": the last letter goes
    spacing: gap
    Repeater {
        model: keys.rows
        Row {
            id: line
            property var row_: modelData
            property real unit_: (keys.width - (keys.most - 1) * keys.gap) / keys.most
            spacing: keys.gap; anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
            Repeater {
                model: line.row_
                Rectangle {
                    objectName: "key:" + modelData
                    width: modelData === "DEL" && line.row_.length < keys.most ? line.unit_ * 2 + keys.gap : line.unit_; height: keys.keyH; radius: 12
                    color: hit.pressed ? "#80ffffff" : "#30ffffff"
                    Ic { visible: modelData === "DEL"; anchors.centerIn: parent; size: 34; name: "backspace" }
                    T { visible: modelData !== "DEL"; anchors.centerIn: parent; font.pixelSize: 30; text: modelData }
                    MouseArea { id: hit; anchors.fill: parent; onClicked: keys.press(modelData) }
                }
            }
        }
    }
}
