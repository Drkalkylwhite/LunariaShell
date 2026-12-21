import QtQuick
import QtQuick.Window

Item {
    id: edges
    readonly property bool available: !bar.fullscreen && !systemBridge.preview && bar.visible
    readonly property int widthLeft: bar.x + bar.width
    readonly property int thickness: 10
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
        Behavior on reveal { NumberAnimation { duration: services.state.motion ? 240 : 0; easing.type: Easing.OutCubic } }
        visible: edges.available && !panel.visible && reveal > 0
        color: "transparent"; width: 370; height: 92
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        x: Screen.width-width-16; y: bar.y+18
        Rectangle {
            x: (1-banner.reveal)*width; opacity: banner.reveal
            width: parent.width; height: parent.height; radius: 26; color: theme.bg
            Icon { x: 20; y: 32; text: "notifications"; color: theme.tertiary }
            Label { x: 58; y: 16; text: "Caelestia"; color: theme.primary; font.pixelSize: 13 }
            Label { x: 58; y: 40; width: 264; text: banner.message; maximumLineCount: 2; wrapMode: Text.Wrap }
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
        height: 35
        color: "transparent"
        flags: edges.overlay
        Canvas {
            anchors.fill: parent
            transform: Scale { origin.y: 17.5; yScale: rim.bottom ? -1 : 1 }
            property color ink: theme.bg
            onInkChanged: requestPaint()
            onWidthChanged: requestPaint()
            onPaint: {
                const c=getContext("2d"), t=edges.thickness
                c.reset(); c.fillStyle=ink
                c.beginPath(); c.moveTo(0,0); c.lineTo(width,0); c.lineTo(width,height)
                c.lineTo(width-t,height); c.quadraticCurveTo(width-t,t,width-t-25,t)
                c.lineTo(25,t); c.quadraticCurveTo(0,t,0,height); c.closePath(); c.fill()
            }
        }
    }
    Rim {}
    Rim { bottom: true }
    Window {
        flags: edges.overlay
        x: Screen.width-width; width: edges.thickness; y: bar.y; height: bar.height
        color: theme.bg; visible: edges.available && services.state.frame
    }

    // Top-center hover sensor -> opens Dashboard (top sheet)
    Window {
        id: topSensor
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        width: Math.min(520, Math.round((Screen.width - edges.widthLeft) * 0.42))
        height: 4
        x: Math.round((Screen.width + edges.widthLeft - width) / 2)
        y: bar.y
        color: services.state.frame ? theme.bg : "#01000000"
        visible: edges.available && !panel.visible
        MouseArea {
            anchors.fill: parent; hoverEnabled: true
            onEntered: topDwell.restart()
            onExited: topDwell.stop()
            Timer {
                id: topDwell; interval: 110
                onTriggered: if (topSensor.visible) bar.openByHover("dash")
            }
        }
    }

    // Right-center hover sensor -> opens Session power menu (avoids top-right window close button)
    Window {
        id: rightSensor
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        width: 4
        height: Math.min(480, Math.round(bar.height * 0.56))
        x: Screen.width - width
        y: bar.y + Math.round((bar.height - height) / 2)
        color: services.state.frame ? theme.bg : "#01000000"
        visible: edges.available && !panel.visible
        MouseArea {
            anchors.fill: parent; hoverEnabled: true
            onEntered: rightDwell.restart()
            onExited: rightDwell.stop()
            Timer {
                id: rightDwell; interval: 120
                onTriggered: if (rightSensor.visible) bar.openByHover("session")
            }
        }
    }

    // Bottom-center hover sensor -> opens Dock
    Window {
        id: sensor
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        width: 300; height: 4
        x: Math.round((Screen.width+edges.widthLeft-width)/2); y: bar.y+bar.height-height
        color: services.state.frame ? theme.bg : "#01000000"
        visible: edges.available && services.state.dock && !panel.visible
        MouseArea {
            anchors.fill: parent; hoverEnabled: true
            onEntered: dwell.restart()
            onExited: dwell.stop()
            Timer {
                id: dwell; interval: 140
                onTriggered: if (sensor.visible) bar.openByHover("dock")
            }
        }
    }

    // Bottom-right hover sensor -> opens Utilities drawer
    Window {
        id: utilitiesSensor
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        width: 96; height: 6
        x: Screen.width - width
        y: bar.y + bar.height - height
        color: services.state.frame ? theme.bg : "#01000000"
        visible: edges.available && !panel.visible
        MouseArea {
            anchors.fill: parent; hoverEnabled: true
            onEntered: utilDwell.restart()
            onExited: utilDwell.stop()
            Timer {
                id: utilDwell; interval: 140
                onTriggered: if (utilitiesSensor.visible) bar.openByHover("utilities")
            }
        }
    }

    Timer { id: hideTimer; interval: 1300 }
    Window {
        id: levelPanel
        flags: edges.overlay
        property real reveal: hideTimer.running && !bar.fullscreen && !panel.visible ? 1 : 0
        Behavior on reveal { Motion { kind: Motion.Standard } }
        visible: edges.available && !panel.visible && reveal > 0
        color: "transparent"; width: 76; height: 270
        x: Screen.width-width; y: bar.y+Math.round((bar.height-height)/2)
        Rectangle {
            x: 8+width*(1-levelPanel.reveal); y: 15; width: 68; height: 240; radius: 25
            color: theme.bg
            Rectangle { x: 36; width: 32; height: parent.height; color: theme.bg }
            Rectangle {
                x: 14; y: 16; width: 34; height: 174; radius: 17; color: theme.card
                Rectangle {
                    anchors.bottom: parent.bottom; width: 34
                    height: Math.max(0,bar.stats.volume)*parent.height/100
                    radius: 17; color: theme.primary
                    Behavior on height { Motion { kind: Motion.Standard } }
                }
                Icon { anchors.horizontalCenter: parent.horizontalCenter; y: 145; text: bar.speaker; color: bar.stats.volume>15 ? theme.bg : theme.primary }
            }
            Label { x: 5; y: 202; width: 52; horizontalAlignment: Text.AlignHCenter; text: bar.stats.volume+"%"; font.pixelSize: 14 }
        }
    }
}
