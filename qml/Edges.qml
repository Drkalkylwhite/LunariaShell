import QtQuick
import QtQuick.Window

Item {
    id: edges
    readonly property bool available: !bar.fullscreen && !bar.locked && !captureBridge.active && !systemBridge.preview && bar.visible
    readonly property int widthLeft: bar.x + bar.width
    readonly property int thickness: 10
    readonly property int overlay: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    property string osdMode: "volume"
    property int toastSeq: 0
    property var toasts: []

    function osd(mode) {
        osdMode = mode || "volume"
        hideTimer.restart()
    }
    function announce(message) {
        if (!available) return
        const id = ++toastSeq
        toasts = [{ id: id, message: message, stamp: Date.now() }].concat(toasts).slice(0, 4)
        toastTick.restart()
    }
    function dismissToast(id) {
        toasts = toasts.filter(t => t.id !== id)
    }

    Timer {
        id: toastTick
        interval: 250; repeat: true; running: edges.toasts.length > 0
        onTriggered: {
            const now = Date.now()
            const next = edges.toasts.filter(t => (now - t.stamp) < 4200)
            if (next.length !== edges.toasts.length) edges.toasts = next
        }
    }

    // Stacked interactive notification toasts (up to 4 simultaneously, swipe or click to dismiss)
    Window {
        id: toastStack
        visible: edges.available && !panel.visible && edges.toasts.length > 0
        color: "transparent"
        width: 382
        height: Math.max(96, edges.toasts.length * 98)
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        x: Screen.width - width - 16
        y: bar.y + 18

        Column {
            width: parent.width; spacing: 8
            Repeater {
                model: edges.toasts
                Rectangle {
                    id: toastCard
                    required property var modelData
                    property real dragOffset: 0
                    width: 382; height: 88; radius: 24; color: theme.bg
                    border.width: 1; border.color: Qt.alpha(theme.primary, 0.22)
                    x: dragOffset
                    opacity: Math.max(0, 1 - Math.abs(dragOffset) / 220)
                    Behavior on x { enabled: !dragArea.pressed; Motion { kind: Motion.Fast } }

                    Icon { x: 18; y: 31; text: "notifications"; color: theme.tertiary }
                    Label { x: 52; y: 14; text: "LunariaShell"; color: theme.primary; font.pixelSize: 12; font.weight: Font.DemiBold }
                    Label { x: 52; y: 35; width: 278; text: toastCard.modelData.message; maximumLineCount: 2; wrapMode: Text.Wrap; font.pixelSize: 14 }
                    // Auto-dismiss progress bar
                    Rectangle {
                        x: 18; anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                        width: parent.width - 36; height: 3; radius: 1.5; color: theme.hover
                        Rectangle {
                            id: progBar
                            height: parent.height; radius: 1.5; color: theme.primary; width: parent.width
                            NumberAnimation on width { from: parent.width; to: 0; duration: 4200; running: true }
                        }
                    }
                    MouseArea {
                        id: dragArea; anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                        property real startX: 0
                        property bool dragged: false
                        onPressed: mouse => { startX = mouse.x; dragged = false }
                        onPositionChanged: mouse => {
                            if (!pressed) return
                            const dx = mouse.x - startX
                            if (Math.abs(dx) > 8) dragged = true
                            toastCard.dragOffset = Math.max(0, dx)
                        }
                        onReleased: {
                            if (toastCard.dragOffset > 90) edges.dismissToast(toastCard.modelData.id)
                            else if (!dragged) { edges.toasts = []; bar.showPage("notifications") }
                            else toastCard.dragOffset = 0
                        }
                    }
                    Action {
                        x: parent.width - 44; y: 8; glyph: "close"; hint: "Скрыть"
                        onClicked: edges.dismissToast(toastCard.modelData.id)
                    }
                }
            }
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

    // Top-center hover sensor -> opens Dashboard
    Window {
        id: topSensor
        objectName: "edge-dash"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        width: Math.min(520, Math.round((Screen.width - edges.widthLeft) * 0.42))
        height: 4
        x: Math.round((Screen.width + edges.widthLeft - width) / 2)
        y: bar.y
        color: services.state.frame ? theme.bg : "#01000000"
        visible: edges.available && !panel.visible && !panel.hoverCooldown
        MouseArea {
            anchors.fill: parent; hoverEnabled: true
            onEntered: topDwell.restart()
            onExited: topDwell.stop()
            Timer { id: topDwell; interval: 110; onTriggered: if (topSensor.visible) bar.openByHover("dash") }
        }
    }

    // Right-center hover sensor -> opens Session power menu
    Window {
        id: rightSensor
        objectName: "edge-session"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        width: 4
        height: Math.min(440, Math.round(bar.height * 0.50))
        x: Screen.width - width
        y: bar.y + Math.round((bar.height - height) / 2)
        color: services.state.frame ? theme.bg : "#01000000"
        visible: edges.available && !panel.visible && !panel.hoverCooldown
        MouseArea {
            anchors.fill: parent; hoverEnabled: true
            onEntered: rightDwell.restart()
            onExited: rightDwell.stop()
            Timer { id: rightDwell; interval: 120; onTriggered: if (rightSensor.visible) bar.openByHover("session") }
        }
    }

    // Bottom-center hover sensor -> opens Dock
    Window {
        id: sensor
        objectName: "edge-dock"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        width: Math.min(280, Math.max(180, 190 + Math.min(10, systemBridge.windows.length) * 54))
        height: 4
        x: Math.round((Screen.width+edges.widthLeft-width)/2); y: bar.y+bar.height-height
        color: services.state.frame ? theme.bg : "#01000000"
        visible: edges.available && services.state.dock && !panel.visible && !panel.hoverCooldown
        MouseArea {
            anchors.fill: parent; hoverEnabled: true
            onEntered: dwell.restart()
            onExited: dwell.stop()
            Timer { id: dwell; interval: 140; onTriggered: if (sensor.visible) bar.openByHover("dock") }
        }
    }

    // Bottom-right edge hover sensor -> opens Utilities drawer (aligned inside utilities body)
    Window {
        id: utilitiesSensor
        objectName: "edge-utilities"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        width: 4
        height: Math.min(140, Math.round(bar.height * 0.16))
        x: Screen.width - width
        y: bar.y + bar.height - height - 24
        color: services.state.frame ? theme.bg : "#01000000"
        visible: edges.available && !panel.visible && !panel.hoverCooldown
        MouseArea {
            anchors.fill: parent; hoverEnabled: true
            onEntered: utilDwell.restart()
            onExited: utilDwell.stop()
            Timer { id: utilDwell; interval: 140; onTriggered: if (utilitiesSensor.visible) bar.openByHover("utilities") }
        }
    }

    Timer { id: hideTimer; interval: 1300 }
    // Right-edge OSD supporting both Volume and Brightness
    Window {
        id: levelPanel
        flags: edges.overlay
        readonly property bool bright: edges.osdMode === "brightness"
        readonly property int value: bright ? Math.max(0, bar.stats.brightness ?? 0) : Math.max(0, bar.stats.volume ?? 0)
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
                    height: levelPanel.value * parent.height / 100
                    radius: 17; color: levelPanel.bright ? theme.tertiary : theme.primary
                    Behavior on height { Motion { kind: Motion.Standard } }
                }
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter; y: 145
                    text: levelPanel.bright ? "brightness_medium" : bar.speaker
                    color: levelPanel.value > 15 ? theme.bg : (levelPanel.bright ? theme.tertiary : theme.primary)
                }
            }
            Label { x: 5; y: 202; width: 52; horizontalAlignment: Text.AlignHCenter; text: levelPanel.value + "%"; font.pixelSize: 14 }
        }
    }
}
