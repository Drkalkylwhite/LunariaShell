import QtQuick
import QtQuick.Window

Window {
    id: capWin
    objectName: "captureOverlay"
    visible: !bar.secondary && captureBridge.active
    x: 0; y: 0
    width: Screen.width; height: Screen.height
    color: "transparent"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    property real selX: 0
    property real selY: 0
    property real selW: 0
    property real selH: 0
    property bool hasSelection: selW > 8 && selH > 8
    property string tool: "select" // select, pen, arrow, rect, highlighter
    property string ink: "#ffb4ab"
    property var strokes: []
    property var currentStroke: null

    function resetState() {
        selX = 0; selY = 0; selW = 0; selH = 0
        tool = "select"
        strokes = []
        currentStroke = null
        drawCanvas.requestPaint()
    }

    onVisibleChanged: {
        if (visible) {
            resetState()
            raise()
            systemBridge.focusPanel(capWin)
            requestActivate()
        } else {
            // Do not retain potentially thousands of annotation points between captures.
            resetState()
        }
    }

    Shortcut { sequence: "Escape"; enabled: capWin.visible; onActivated: captureBridge.cancel() }
    Shortcut { sequence: "Return"; enabled: capWin.visible && capWin.hasSelection; onActivated: captureBridge.finish(Math.round(selX), Math.round(selY), Math.round(selW), Math.round(selH), strokes, false) }
    Shortcut { sequence: "Ctrl+S"; enabled: capWin.visible && capWin.hasSelection; onActivated: captureBridge.finish(Math.round(selX), Math.round(selY), Math.round(selW), Math.round(selH), strokes, true) }
    Shortcut {
        sequence: "Ctrl+Z"; enabled: capWin.visible && capWin.strokes.length > 0
        onActivated: { capWin.strokes = capWin.strokes.slice(0, -1); drawCanvas.requestPaint() }
    }

    // Frozen desktop background
    Image {
        anchors.fill: parent
        source: capWin.visible ? captureBridge.source : ""
        cache: false
        smooth: false
    }

    // Flat scene-graph rectangles avoid allocating and repainting a full-screen
    // RGBA Canvas just to make a rectangular transparent hole.
    Item {
        id: scrim
        anchors.fill: parent
        readonly property color shade: Qt.rgba(8 / 255, 10 / 255, 18 / 255, 0.56)
        readonly property bool cutout: capWin.selW > 4 && capWin.selH > 4
        readonly property real rx: cutout ? capWin.selX : 0
        readonly property real ry: cutout ? capWin.selY : height
        readonly property real rw: cutout ? capWin.selW : 0
        readonly property real rh: cutout ? capWin.selH : 0
        Rectangle { width: scrim.width; height: scrim.ry; color: scrim.shade }
        Rectangle { y: scrim.ry + scrim.rh; width: scrim.width; height: Math.max(0, scrim.height-y); color: scrim.shade }
        Rectangle { y: scrim.ry; width: scrim.rx; height: scrim.rh; color: scrim.shade }
        Rectangle { x: scrim.rx + scrim.rw; y: scrim.ry; width: Math.max(0, scrim.width-x); height: scrim.rh; color: scrim.shade }
        Rectangle {
            visible: scrim.cutout; x: scrim.rx; y: scrim.ry; width: scrim.rw; height: scrim.rh
            color: "transparent"; border.width: 2; border.color: theme.primary
        }
    }

    // Live vector annotations canvas
    Canvas {
        id: drawCanvas
        // The large raster surface exists only when annotations need it.
        readonly property bool hasInk: capWin.visible && (capWin.strokes.length > 0 || capWin.currentStroke !== null)
        width: hasInk ? parent.width : 1
        height: hasInk ? parent.height : 1
        visible: hasInk
        onVisibleChanged: if (visible) requestPaint()
        onWidthChanged: if (visible) requestPaint()
        onHeightChanged: if (visible) requestPaint()
        onPaint: {
            const c = getContext("2d")
            c.reset()
            const list = capWin.currentStroke ? capWin.strokes.concat([capWin.currentStroke]) : capWin.strokes
            c.lineCap = "round"; c.lineJoin = "round"
            for (const s of list) {
                c.save()
                if (s.tool === "pen" || s.tool === "highlighter") {
                    if (!s.points || s.points.length < 2) { c.restore(); continue }
                    c.strokeStyle = s.color
                    c.globalAlpha = s.tool === "highlighter" ? 0.36 : 1.0
                    c.lineWidth = s.tool === "highlighter" ? s.width * 3.5 : s.width
                    c.beginPath()
                    c.moveTo(s.points[0].x, s.points[0].y)
                    for (let i = 1; i < s.points.length; ++i) c.lineTo(s.points[i].x, s.points[i].y)
                    c.stroke()
                } else if (s.tool === "rect") {
                    c.strokeStyle = s.color; c.lineWidth = s.width
                    const x0 = Math.min(s.x1, s.x2), y0 = Math.min(s.y1, s.y2)
                    c.strokeRect(x0, y0, Math.abs(s.x2 - s.x1), Math.abs(s.y2 - s.y1))
                } else if (s.tool === "arrow") {
                    c.strokeStyle = s.color; c.lineWidth = s.width
                    c.beginPath(); c.moveTo(s.x1, s.y1); c.lineTo(s.x2, s.y2); c.stroke()
                    const ang = Math.atan2(s.y2 - s.y1, s.x2 - s.x1), h = 14
                    c.beginPath()
                    c.moveTo(s.x2, s.y2); c.lineTo(s.x2 - h * Math.cos(ang - 0.45), s.y2 - h * Math.sin(ang - 0.45))
                    c.moveTo(s.x2, s.y2); c.lineTo(s.x2 - h * Math.cos(ang + 0.45), s.y2 - h * Math.sin(ang + 0.45))
                    c.stroke()
                }
                c.restore()
            }
        }
    }

    // Selection & annotation mouse area
    MouseArea {
        anchors.fill: parent
        cursorShape: capWin.tool === "select" ? Qt.CrossCursor : Qt.PointingHandCursor
        property real startX: 0
        property real startY: 0
        onPressed: mouse => {
            startX = mouse.x; startY = mouse.y
            if (capWin.tool === "select") {
                capWin.selX = mouse.x; capWin.selY = mouse.y; capWin.selW = 0; capWin.selH = 0
                capWin.strokes = []
            } else if (capWin.tool === "pen" || capWin.tool === "highlighter") {
                capWin.currentStroke = { tool: capWin.tool, color: capWin.ink, width: 3.5, points: [{ x: mouse.x, y: mouse.y }] }
            } else {
                capWin.currentStroke = { tool: capWin.tool, color: capWin.ink, width: 3.5, x1: mouse.x, y1: mouse.y, x2: mouse.x, y2: mouse.y }
            }
            drawCanvas.requestPaint()
        }
        onPositionChanged: mouse => {
            if (!pressed) return
            if (capWin.tool === "select") {
                capWin.selX = Math.min(startX, mouse.x)
                capWin.selY = Math.min(startY, mouse.y)
                capWin.selW = Math.abs(mouse.x - startX)
                capWin.selH = Math.abs(mouse.y - startY)
            } else if (capWin.currentStroke) {
                if (capWin.tool === "pen" || capWin.tool === "highlighter") {
                    capWin.currentStroke.points.push({ x: mouse.x, y: mouse.y })
                } else {
                    capWin.currentStroke.x2 = mouse.x
                    capWin.currentStroke.y2 = mouse.y
                }
                drawCanvas.requestPaint()
            }
        }
        onReleased: {
            if (capWin.tool !== "select" && capWin.currentStroke) {
                capWin.strokes = capWin.strokes.concat([capWin.currentStroke])
                capWin.currentStroke = null
                drawCanvas.requestPaint()
            }
        }
    }

    // Hint pill before selection
    Rectangle {
        visible: !capWin.hasSelection
        anchors.horizontalCenter: parent.horizontalCenter; y: 28
        width: hintText.implicitWidth + 36; height: 42; radius: 21; color: theme.bg
        border.width: 1; border.color: Qt.alpha(theme.primary, 0.35)
        Label { id: hintText; anchors.centerIn: parent; text: "Выделите область экрана · Esc — отмена"; color: theme.primary }
    }

    // Dimension badge above selection
    Rectangle {
        visible: capWin.hasSelection
        x: Math.max(12, Math.min(parent.width - width - 12, capWin.selX))
        y: Math.max(12, capWin.selY - 36)
        width: dimText.implicitWidth + 22; height: 28; radius: 14; color: theme.bg
        Label { id: dimText; anchors.centerIn: parent; font.pixelSize: 12; color: theme.primary; text: Math.round(capWin.selW) + " × " + Math.round(capWin.selH) }
    }

    // Annotation & Export Toolbar (analog of Caelestia overlays/AnnotationToolbar.qml)
    Rectangle {
        visible: capWin.hasSelection
        width: toolbarRow.implicitWidth + 24; height: 52; radius: 26; color: theme.bg
        border.width: 1; border.color: Qt.alpha(theme.primary, 0.35)
        x: Math.max(12, Math.min(parent.width - width - 12, capWin.selX + (capWin.selW - width) / 2))
        y: (capWin.selY + capWin.selH + 68 < parent.height) ? (capWin.selY + capWin.selH + 12) : Math.max(12, capWin.selY - 64)

        Row {
            id: toolbarRow
            anchors.centerIn: parent; spacing: 6
            Repeater {
                model: [
                    { id: "select", icon: "crop", hint: "Область" },
                    { id: "pen", icon: "edit", hint: "Карандаш" },
                    { id: "arrow", icon: "north_east", hint: "Стрелка" },
                    { id: "rect", icon: "crop_square", hint: "Рамка" },
                    { id: "highlighter", icon: "ink_highlighter", hint: "Маркер" }
                ]
                Action {
                    required property var modelData
                    glyph: modelData.icon; hint: modelData.hint
                    chosen: capWin.tool === modelData.id; base: theme.card
                    onClicked: capWin.tool = modelData.id
                }
            }
            Rectangle { width: 1; height: 26; color: theme.hover; anchors.verticalCenter: parent.verticalCenter }
            Repeater {
                model: ["#ffb4ab", "#b8c4ff", "#74d6a8", "#fabd2f", "#ffffff"]
                Rectangle {
                    required property string modelData
                    width: 22; height: 22; radius: 11; anchors.verticalCenter: parent.verticalCenter
                    color: modelData
                    border.width: capWin.ink === modelData ? 2.5 : 0; border.color: theme.text
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: capWin.ink = modelData }
                }
            }
            Rectangle { width: 1; height: 26; color: theme.hover; anchors.verticalCenter: parent.verticalCenter }
            Action {
                glyph: "undo"; hint: "Отменить (Ctrl+Z)"; base: theme.card; enabled: capWin.strokes.length > 0
                onClicked: { capWin.strokes = capWin.strokes.slice(0, -1); drawCanvas.requestPaint() }
            }
            Action {
                glyph: "content_copy"; caption: "Копировать"; chosen: true
                onClicked: captureBridge.finish(Math.round(capWin.selX), Math.round(capWin.selY), Math.round(capWin.selW), Math.round(capWin.selH), capWin.strokes, false)
            }
            Action {
                glyph: "save"; hint: "Сохранить PNG (Ctrl+S)"; base: theme.card
                onClicked: captureBridge.finish(Math.round(capWin.selX), Math.round(capWin.selY), Math.round(capWin.selW), Math.round(capWin.selH), capWin.strokes, true)
            }
            Action {
                glyph: "close"; hint: "Отмена (Esc)"; base: theme.card; ink: theme.danger
                onClicked: captureBridge.cancel()
            }
        }
    }
}
