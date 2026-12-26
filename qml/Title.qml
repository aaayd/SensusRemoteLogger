// the picture and the name along the top of the full screen, as in Homebrew
import QtQuick 2.0

Item {
    height: visible ? 96 : 0
    Image { id: logo; objectName: "logo"; source: "logo.png"; smooth: true; x: 20; anchors.verticalCenter: parent.verticalCenter; width: 72; height: 72 }
    T { objectName: "title"; anchors.left: logo.right; anchors.leftMargin: 16; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 38; text: app.title }
}
