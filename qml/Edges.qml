import QtQuick
import QtQuick.Window

Item {
    id: edges
    readonly property bool available: !bar.fullscreen && !bar.locked && !captureBridge.active && !systemBridge.preview && bar.visible && !services.state.gameMode
    readonly property string barPos: services.state.barPosition || "left"
    readonly property int widthLeft: barPos === "left" ? (bar.x + bar.width) : bar.originX
    readonly property int widthRight: barPos === "right" ? bar.x : bar.rightEdge
    readonly property int topBound: barPos === "top" ? (bar.y + bar.height) : bar.originY
    readonly property int bottomBound: barPos === "bottom" ? bar.y : (bar.originY + bar.screen.height)
    readonly property int thickness: 10
    readonly property int overlay: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    property string osdMode: "volume"
    property int toastSeq: 0
    property var toasts: []

    function osd(mode) {
        osdMode = mode || "volume"
        hideTimer.restart()
    }
    function announce(message, sender) {
        if (!available) return
        const id = ++toastSeq
        toasts = [{ id: id, sender: sender || "LunariaShell", message: message, stamp: Date.now() }].concat(toasts).slice(0, 4)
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
        screen: bar.screen
        id: toastStack
        objectName: "toastStack"
        visible: edges.available && !panel.visible && edges.toasts.length > 0
        color: "transparent"
        width: 382
        height: Math.max(96, edges.toasts.length * 98)
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        x: edges.widthRight - width - 16
        y: edges.topBound + 18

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
                    Label { x: 52; y: 14; text: toastCard.modelData.sender || "LunariaShell"; color: theme.primary; font.pixelSize: 12; font.weight: Font.DemiBold }
                    Label { x: 52; y: 35; width: 278; text: toastCard.modelData.message; maximumLineCount: 2; wrapMode: Text.Wrap; font.pixelSize: 14 }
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
        screen: bar.screen
        id: rim
        property bool bottom: false
        visible: edges.available && services.state.frame && (edges.barPos === "left" || edges.barPos === "right")
        x: edges.widthLeft
        y: bar.y + (bottom ? bar.height-height : 0)
        width: edges.widthRight - x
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
        screen: bar.screen
        flags: edges.overlay
        x: edges.barPos === "right" ? bar.originX : (bar.rightEdge - width)
        width: edges.thickness; y: bar.y; height: bar.height
        color: theme.bg; visible: edges.available && services.state.frame && (edges.barPos === "left" || edges.barPos === "right")
    }

    property string candidate: ""
    property string consumed: ""
    property bool held: false
    function edgeAt(pos) {
        const w = edges.widthRight
        const l = edges.widthLeft
        const t = edges.topBound
        const b = edges.bottomBound
        const h = b - t
        const y = pos.y - t
        if (pos.x < l || pos.x >= w || y < 0 || pos.y >= b) return ""
        const dx = Math.abs(pos.x - (w + l) / 2)
        if (y < 6 && dx <= Math.min(260, (w - l) * 0.21)) return "dash"
        if (pos.x >= w - 6 && y < h) {
            if (Math.abs(y - h/2) <= Math.min(220, h * 0.25)) return "session"
            if (y >= h - Math.min(160, h * 0.20)) return "utilities"
        }
        if (services.state.dock && !bar.dockPinned && dx <= 140 && y >= h - 6) return "dock"
        return ""
    }
    Connections {
        target: systemBridge
        function onPointerSample(position, pressed) {
            const zone = edges.available ? edges.edgeAt(position) : ""
            const newPress = pressed && !edges.held
            edges.held = pressed
            if (zone !== edges.consumed) edges.consumed = ""
            if (panel.visible) {
                if (!panel.hoveredOpen || zone === panel.page)
                    edges.consumed = zone
                panel.trackPointer(position, pressed, newPress)
            }
            const canOpen = !panel.visible || (panel.canSwitchEdge && zone !== panel.page && !(panel.topSheet && zone === "dash"))
            const next = !pressed && canOpen && zone !== edges.consumed ? zone : ""
            if (next === edges.candidate) return
            edges.candidate = next
            if (next) dwell.restart()
            else dwell.stop()
        }
    }
    Timer {
        id: dwell
        interval: 130
        onTriggered: {
            if (!edges.available || !edges.candidate || edges.held || (panel.visible && !panel.canSwitchEdge)) return
            edges.consumed = edges.candidate
            edges.candidate = ""
            bar.openByHover(edges.consumed)
        }
    }

    Timer { id: hideTimer; interval: 1300 }
    Window {
        screen: bar.screen
        id: levelPanel
        objectName: "levelPanel"
        flags: edges.overlay
        readonly property bool bright: edges.osdMode === "brightness"
        readonly property int value: bright ? Math.max(0, bar.stats.brightness ?? 0) : Math.max(0, bar.stats.volume ?? 0)
        property real reveal: hideTimer.running && !bar.fullscreen && !panel.visible ? 1 : 0
        Behavior on reveal { Motion { kind: Motion.Standard } }
        visible: edges.available && !panel.visible && reveal > 0
        color: "transparent"; width: 76; height: 270
        x: edges.widthRight - width; y: edges.topBound + Math.round((edges.bottomBound - edges.topBound - height)/2)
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
