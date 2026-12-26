// the part of the half screen that lies under the unit's own banner, as in Homebrew: the picture, the name, and how things are in one line.
// The unit takes the touches there, so there is nothing to press. All stands at the bottom, clear of what the unit draws on top.
import QtQuick 2.0

Item {
    id: banner
    property string title: ""
    property string summary: ""
    Image { id: logo; objectName: "logo"; source: "logo.png"; smooth: true; x: 20; anchors.bottom: parent.bottom; anchors.bottomMargin: 14; width: 96; height: 96 }
    Column {
        anchors.left: logo.right; anchors.leftMargin: 18; anchors.right: parent.right; anchors.rightMargin: 20
        anchors.verticalCenter: logo.verticalCenter; spacing: 2
        T { objectName: "bannerTitle"; width: parent.width; font.pixelSize: 44; font.bold: true; text: banner.title }
        T { objectName: "summary"; width: parent.width; font.pixelSize: 22; color: "#d8ffffff"; text: banner.summary }
    }
}
