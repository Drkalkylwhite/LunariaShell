import QtQuick
import QtQuick.Window

Item {
    id: edges
    readonly property bool available: !bar.fullscreen && !systemBridge.preview && bar.visible
    readonly property int widthLeft: bar.x + bar.width
    readonly property int thickness: 7
    readonly property int overlay: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    function osd() { hideTimer.restart() }
    function announce(message) {
        if (!available) return
        banner.message = message
        visibleTime.restart()
    }
    Timer { id: visibleTime; interval: 3800 }
    Window {
        id: banner
        property string message
        property real reveal: visibleTime.running && !bar.fullscreen && !panel.visible ? 1 : 0
        Behavior on reveal { NumberAnimation { duration: services.state.motion ? 270 : 0; easing.type: Easing.OutCubic } }
        visible: edges.available && reveal > 0
        color: "transparent"; width: 370; height: 92
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        x: Screen.width-width-16; y: bar.y+18
        Rectangle {
            x: (1-banner.reveal)*width; opacity: banner.reveal
            width: parent.width; height: parent.height; radius: 26; color: theme.bg
            Icon { x: 20; y: 32; text: "notifications"; color: theme.tertiary }
            Label { x: 58; y: 16; text: "Caelestia"; color: theme.primary; font.pixelSize: 13 }
            Label { x: 58; y: 40; width: 268; text: banner.message; maximumLineCount: 2; wrapMode: Text.Wrap }
            MouseArea { anchors.fill: parent; onClicked: { visibleTime.stop(); bar.showPage("notifications") } }
            Action { x: parent.width-46; y: 8; glyph: "close"; hint: "Скрыть"; onClicked: visibleTime.stop() }
        }
    }

    component Rim: Window {
        id: rim
        property bool bottom: false
        visible: edges.available && services.state.frame
        x: edges.widthLeft
        y: bar.y + (bottom ? bar.height-height : 0)
        width: Screen.width - x
        height: 34
        color: "transparent"
        flags: edges.overlay
        Canvas {
            anchors.fill: parent
            transform: Scale { origin.y: 17; yScale: rim.bottom ? -1 : 1 }
            property color ink: theme.bg
            onInkChanged: requestPaint()
            onWidthChanged: requestPaint()
            onPaint: {
                const c=getContext("2d"), t=edges.thickness
                c.reset(); c.fillStyle=ink
                c.beginPath(); c.moveTo(0,0); c.lineTo(width,0); c.lineTo(width,height)
                c.lineTo(width-t,height); c.quadraticCurveTo(width-t,t,width-t-27,t)
                c.lineTo(27,t); c.quadraticCurveTo(0,t,0,height); c.closePath(); c.fill()
            }
        }
    }
    Rim {}
    Rim { bottom: true
    }
    Window {
        flags: edges.overlay
        x: Screen.width-width; width: edges.thickness; y: bar.y; height: bar.height
        color: theme.bg; visible: edges.available && services.state.frame
    }
    Window {
        id: sensor
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        width: 300; height: 3
        x: Math.round((Screen.width+edges.widthLeft-width)/2); y: bar.y+bar.height-height
        color: services.state.frame ? theme.bg : "#01000000"
        visible: edges.available && services.state.dock && !panel.visible
        MouseArea {
            anchors.fill: parent; hoverEnabled: true
            onEntered: dwell.restart()
            onExited: dwell.stop()
            Timer {
                id: dwell; interval: 180
                onTriggered: if(sensor.visible) { bar.showPage("dock"); timeout.restart() }
            }
        }
    }
    Timer { id: timeout; interval: 1400; onTriggered: if (panel.page === "dock" && !panel.pointerOver) panel.dismiss() }
    Timer { id: hideTimer; interval: 1300 }
    Window {
        flags: edges.overlay
        visible: edges.available && hideTimer.running
        color: "transparent"; width: 280; height: 60
        x: Math.round((Screen.width+edges.widthLeft-width)/2); y: bar.y+bar.height-140
        Rectangle {
            anchors.fill: parent; radius: 30; color: theme.bg
            Icon { x: 18; anchors.verticalCenter: parent.verticalCenter; text: bar.speaker }
            Rectangle {
                x: 56; y: 24; width: 150; height: 12; radius: 6; color: theme.hover
                Rectangle { width: parent.width*Math.max(0,bar.stats.volume)/100; height: 12; radius: 6; color: theme.primary }
            }
            Label { x: 218; height: 60; text: bar.stats.volume+"%" }
        }
    }
}
