import QtQuick

Rectangle {
    id: root
    objectName: "workspaceIndicator"
    property bool horizontal: false
    property int pitch: horizontal ? 34 : (bar.height < 630 ? 28 : 34)
    readonly property int count: Math.max(1, services.state.count || 1)
    readonly property int active: Math.max(0, Math.min(4, services.state.current ?? 0))
    readonly property int pad: 4
    readonly property int pillSize: Math.min(30, pitch - 4)

    width: horizontal ? (pitch * 5 + pad * 2) : 38
    height: horizontal ? 38 : (pitch * 5 + pad * 2)
    radius: 19
    color: theme.card
    clip: true

    // Contiguous occupied background pill behind existing Windows virtual desktops (0 .. count - 1),
    // matching Caelestia's OccupiedBg.qml.
    Rectangle {
        id: occupiedBg
        readonly property int usedCount: Math.min(5, Math.max(0, root.count))
        x: root.horizontal ? root.pad : (root.width - width) / 2
        y: root.horizontal ? (root.height - height) / 2 : root.pad
        width: root.horizontal ? (usedCount > 0 ? usedCount * root.pitch - 2 : 0) : (root.pillSize + 2)
        height: root.horizontal ? (root.pillSize + 2) : (usedCount > 0 ? usedCount * root.pitch - 2 : 0)
        radius: Math.min(width, height) / 2
        color: theme.hover
        opacity: usedCount > 0 ? 0.92 : 0
        Behavior on width { Motion {} }
        Behavior on height { Motion {} }
        Behavior on opacity { Motion { kind: Motion.Effect } }
    }

    // Reusable layer of workspace indicators (rendered in normal colour below the active pill,
    // and clipped in onPrimary colour inside the elastic active pill for Caelestia's color-wipe sweep).
    component GlyphGrid: Item {
        property bool inverted: false
        width: root.horizontal ? root.pitch * 5 : root.width
        height: root.horizontal ? root.height : root.pitch * 5
        Repeater {
            model: 5
            Item {
                id: slot
                required property int index
                x: root.horizontal ? index * root.pitch : 0
                y: root.horizontal ? 0 : index * root.pitch
                width: root.horizontal ? root.pitch : root.width
                height: root.horizontal ? root.height : root.pitch
                readonly property bool isActive: index === root.active
                readonly property bool isUsed: index < root.count
                readonly property bool isAdd: index === root.count && hoverIndex === index

                // Expressive M3 shape indicator matching Caelestia's Workspace.qml:
                // scale 2/3 active polygon, 1/3 square occupied, 1/4 circle empty.
                Canvas {
                    id: shape
                    anchors.centerIn: parent
                    width: 24
                    height: 24
                    property real morph: slot.isActive ? 1 : 0
                    property int variant: (slot.index * 3 + root.active * 5) % 9
                    property color fillCol: inverted
                        ? theme.bg
                        : (slot.isActive || slot.isUsed ? theme.primary : theme.dim)
                    scale: slot.isAdd ? 0 : (slot.isActive ? 1.0 : slot.isUsed ? 0.45 : 0.30)
                    rotation: slot.isActive ? 0 : -18
                    Behavior on scale { Motion {} }
                    Behavior on rotation { Motion {} }
                    Behavior on morph { Motion {} }
                    onMorphChanged: requestPaint()
                    onFillColChanged: requestPaint()
                    onVariantChanged: requestPaint()
                    Component.onCompleted: requestPaint()
                    onPaint: {
                        const c = getContext("2d")
                        c.reset()
                        c.fillStyle = fillCol
                        const cx = width / 2, cy = height / 2
                        if (morph < 0.05) {
                            if (slot.isUsed) {
                                const s = 14, r = 4.5
                                c.beginPath()
                                c.roundedRect(cx - s / 2, cy - s / 2, s, s, r, r)
                                c.fill()
                            } else {
                                c.beginPath()
                                c.arc(cx, cy, 6.2, 0, Math.PI * 2)
                                c.fill()
                            }
                            return
                        }
                        // M3 expressive shapes (Clover4, Cookie6, Cookie9, Sunny, SoftBurst, Diamond, Pentagon, Star)
                        const lobes = [4, 5, 6, 4, 8, 9, 12, 3, 7][variant]
                        const amp = [0.20, 0.15, 0.13, 0.25, 0.11, 0.10, 0.08, 0.22, 0.14][variant] * morph
                        const baseR = 6.2
                        const steps = 64
                        c.beginPath()
                        for (let i = 0; i <= steps; ++i) {
                            const a = (i / steps) * Math.PI * 2 - Math.PI / 2
                            const r = baseR * (1 + amp * Math.cos(lobes * a))
                            const px = cx + r * Math.cos(a)
                            const py = cy + r * Math.sin(a)
                            if (i === 0) c.moveTo(px, py)
                            else c.lineTo(px, py)
                        }
                        c.closePath()
                        c.fill()
                    }
                }

                Icon {
                    anchors.centerIn: parent
                    text: "add"
                    font.pixelSize: 16
                    color: inverted ? theme.bg : theme.tertiary
                    opacity: slot.isAdd ? 1 : 0
                    scale: slot.isAdd ? 1 : 0.4
                    Behavior on opacity { Motion { kind: Motion.Effect } }
                    Behavior on scale { Motion { kind: Motion.Fast } }
                }
            }
        }
    }

    property int hoverIndex: -1
    property real wheelRemainder: 0
    property bool wheelPixels: false
    Timer { id: wheelExpiry; interval: 220; onTriggered: root.wheelRemainder = 0 }

    // One workspace per detent. Ignore zero-axis/end events, accumulate small
    // high-resolution deltas, and never turn a touchpad's gesture end into
    // an unsolicited forward switch.
    function scrollDelta(angle, pixels) {
        const usePixels = angle === 0 && pixels !== 0
        const delta = usePixels ? pixels : angle
        if (!delta) return
        if (wheelPixels !== usePixels || wheelRemainder * delta < 0)
            wheelRemainder = 0
        wheelPixels = usePixels
        wheelRemainder += delta
        const threshold = usePixels ? 48 : 120
        const steps = Math.floor(Math.abs(wheelRemainder) / threshold)
        if (steps > 0) {
            const sign = wheelRemainder > 0 ? 1 : -1
            wheelRemainder -= sign * steps * threshold
            services.workspaceStep(-sign * steps)
        }
        wheelExpiry.restart()
    }

    GlyphGrid {
        id: baseGlyphs
        x: root.horizontal ? root.pad : 0
        y: root.horizontal ? 0 : root.pad
        inverted: false
    }

    // Elastic liquid active indicator pill (leading 500ms 1.0x, trailing 750ms 1.5x)
    Rectangle {
        id: trail
        readonly property real targetStart: root.pad + root.active * root.pitch + (root.pitch - root.pillSize) / 2
        readonly property real targetEnd: targetStart + root.pillSize
        property real start: targetStart
        property real end: targetEnd
        property bool ready: false

        function animateTo() {
            if (!ready) {
                start = targetStart
                end = targetEnd
                return
            }
            const goingBack = targetStart < start
            startAnim.stop()
            endAnim.stop()
            startAnim.factor = goingBack ? 1.0 : 1.5
            endAnim.factor = goingBack ? 1.5 : 1.0
            startAnim.to = targetStart
            endAnim.to = targetEnd
            startAnim.start()
            endAnim.start()
        }

        onTargetStartChanged: animateTo()
        onTargetEndChanged: animateTo()
        Component.onCompleted: {
            start = targetStart
            end = targetEnd
            ready = true
        }

        Motion { id: startAnim; target: trail; property: "start"; kind: Motion.Spatial }
        Motion { id: endAnim; target: trail; property: "end"; kind: Motion.Spatial }

        visible: services.state.current >= 0 && services.state.current < 5
        x: root.horizontal ? Math.min(start, end) : (root.width - width) / 2
        y: root.horizontal ? (root.height - height) / 2 : Math.min(start, end)
        width: root.horizontal ? Math.max(root.pillSize, Math.abs(end - start)) : root.pillSize
        height: root.horizontal ? root.pillSize : Math.max(root.pillSize, Math.abs(end - start))
        radius: root.pillSize / 2
        color: theme.primary
        clip: true

        GlyphGrid {
            x: (root.horizontal ? root.pad : 0) - trail.x
            y: (root.horizontal ? 0 : root.pad) - trail.y
            inverted: true
        }
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        function slotAt(mouse) {
            const coord = root.horizontal ? mouse.x : mouse.y
            const idx = Math.floor((coord - root.pad) / root.pitch)
            return (idx >= 0 && idx < 5) ? idx : -1
        }
        onPositionChanged: mouse => root.hoverIndex = slotAt(mouse)
        onExited: root.hoverIndex = -1
        onClicked: mouse => {
            const idx = slotAt(mouse)
            if (idx < 0) return
            if (idx <= root.count) services.workspace(idx)
            else services.shortcut("tasks")
        }
        onWheel: wheel => {
            wheel.accepted = true
            root.scrollDelta(wheel.angleDelta.y, wheel.pixelDelta.y)
        }
    }
}
