// the whole screen of the unit, see-through, with the app inside the area it was given. The same for RemoteLogger and TLS Test.
//
// The window always covers all 768 x 1024 pixels and never moves (view/shell.cpp). The unit says where on it the app may
// draw: 748 x 576 on the home screen (the half screen), 748 x 856 in full screen. On the home screen the unit's own banner
// lies over the top 179 pixels of that and takes the touches there; touchY tells where the free part starts, and the
// background goes on behind it. The view process sets the safe... and touchY properties; until then the app fills the window.
import QtQuick 2.0

Item {
    id: plane
    width: 768; height: 1024

    property int safeX: 0
    property int safeY: 0
    property int safeWidth: 0
    property int safeHeight: 0
    property int touchY: 0
    property int banner: (layoutState === 3 && touchY > safeY && touchY < safeY + safeHeight - 100) ? touchY - safeY : 0
    property int layoutState: 0                   // 3: a place on the home screen, 4: full screen, 0: not told
    signal fullScreenAsked()                      // the view process passes it on to the unit
    property int asleep: 0                        // 1: the unit opened this by itself when the car started, so the service is not running
    signal awakeAsked()                           // the user wants it: the view process starts the service

    Rectangle {
        x: plane.safeX; y: plane.safeY
        width: core.width; height: core.height + plane.banner
        gradient: Gradient { GradientStop { position: 0; color: "#1d4468" } GradientStop { position: 1; color: "#0e2236" } }
        Banner { visible: plane.banner > 0; width: parent.width; height: plane.banner; title: core.title; summary: core.summary }
    }
    App {
        id: core
        x: plane.safeX; y: plane.safeY + plane.banner
        width: plane.safeWidth > 0 ? plane.safeWidth : plane.width
        height: plane.safeHeight > 0 ? plane.safeHeight - plane.banner : plane.height
        tile: plane.layoutState === 3
        named: plane.banner > 0
        onScreen: plane.layoutState === 0 || plane.layoutState === 3 || plane.layoutState === 4
        asleep: plane.asleep !== 0
        onFullScreenAsked: plane.fullScreenAsked()
        onAwakeAsked: plane.awakeAsked()
    }
}
