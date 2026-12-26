// the bar along the bottom of the half screen, as in Homebrew
import QtQuick 2.0

Item {
    id: bar
    signal asked()
    height: visible ? 68 : 0
    Btn { objectName: "full"; x: 16; y: 4; width: parent.width - 32; height: 56; label: "Full screen"; icon: "fullscreen"; onClicked: bar.asked() }
}
