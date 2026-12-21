import QtQuick

Rectangle {
    id: root
    property int pitch: bar.height < 630 ? 28 : 34
    readonly property int count: Math.max(1, services.state.count || 1)
    readonly property int active: Math.max(0, Math.min(4, services.state.current ?? 0))
    readonly property int pad: 6
    readonly property int pillSize: pitch - 2

    width: 40
    height: pitch * 5 + pad * 2
    radius: 20
    color: theme.card
    clip: true

    // Contiguous occupied background pill behind existing Windows virtual desktops (0 .. count - 1),
    // matching Caelestia's OccupiedBg.qml.
    Rectangle {
        id: occupiedBg
        x: (root.width - width) / 2
        y: root.pad
        width: root.pillSize + 2
        readonly property int usedCount: Math.min(5, Math.max(0, root.count))
        height: usedCount > 0 ? usedCount * root.pitch - 2 : 0
        radius: width / 2
        color: theme.hover
        opacity: usedCount > 0 ? 0.9 : 0
        Behavior on height { Motion {} }
        Behavior on opacity { Motion { kind: Motion.Effect } }
    }

    // Reusable layer of workspace indicators (rendered in normal colour below the active pill,
    // and clipped in onPrimary colour inside the elastic active pill for Caelestia's color-wipe sweep).
    component GlyphColumn: Column {
        property bool inverted: false
        x: 0
        width: root.width
        Repeater {
            model: 5
            Item {
                id: slot
                required property int index
                width: root.width
                height: root.pitch
                readonly property bool isActive: index === root.active
                readonly property bool isUsed: index < root.count
                readonly property bool isAdd: index === root.count && hoverIndex === index

                // Expressive shape indicator: tiny dot when empty, compact rounded square when occupied,
                // large expressive pill/star/diamond when focused — matching Caelestia's Workspace.qml.
                Canvas {
                    id: shape
                    anchors.centerIn: parent
                    width: 22
                    height: 22
                    property real morph: slot.isActive ? 1 : 0
                    property int variant: (slot.index + root.active * 2) % 5
                    property color fillCol: inverted
                        ? theme.bg
                        : (slot.isActive || slot.isUsed ? theme.primary : theme.dim)
                    scale: slot.isAdd ? 0 : (slot.isActive ? 1.0 : slot.isUsed ? 0.44 : 0.28)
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
                                // Rounded square for occupied desktop
                                const s = 14, r = 4.5
                                const x0 = cx - s / 2, y0 = cy - s / 2
                                c.beginPath()
                                c.roundedRect(x0, y0, s, s, r, r)
                                c.fill()
                            } else {
                                // Dot for empty desktop slot
                                c.beginPath()
                                c.arc(cx, cy, 6.5, 0, Math.PI * 2)
                                c.fill()
                            }
                            return
                        }
                        // Expressive M3-inspired polygon/clover/star for the active workspace
                        const lobes = [4, 5, 6, 4, 8][variant]
                        const amp = [0.20, 0.15, 0.13, 0.25, 0.11][variant] * morph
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

                // "+" glyph only when hovering the next-available slot to create a new desktop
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

    // Base workspace glyphs
    GlyphColumn {
        id: baseGlyphs
        y: root.pad
        inverted: false
    }

    // Elastic liquid active indicator pill (leading edge 1.0x, trailing edge 1.5x)
    // with clipped inverted glyphs inside for Caelestia's authentic color-wipe animation.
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
            const goingUp = targetStart < start
            startAnim.stop()
            endAnim.stop()
            startAnim.factor = goingUp ? 0.78 : 1.24
            endAnim.factor = goingUp ? 1.24 : 0.78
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

        Motion { id: startAnim; target: trail; property: "start"; kind: Motion.Standard }
        Motion { id: endAnim; target: trail; property: "end"; kind: Motion.Standard }

        visible: services.state.current >= 0 && services.state.current < 5
        x: (root.width - width) / 2
        y: Math.min(start, end)
        width: root.pillSize
        height: Math.max(root.pillSize, Math.abs(end - start))
        radius: width / 2
        color: theme.primary
        clip: true

        // Mirrored inverted glyphs pinned to root coordinates, clipped by the moving elastic pill
        GlyphColumn {
            x: -trail.x
            y: root.pad - trail.y
            inverted: true
        }
    }

    // Unified mouse interaction & wheel switching
    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onPositionChanged: mouse => {
            const idx = Math.floor((mouse.y - root.pad) / root.pitch)
            root.hoverIndex = (idx >= 0 && idx < 5) ? idx : -1
        }
        onExited: root.hoverIndex = -1
        onClicked: mouse => {
            const idx = Math.floor((mouse.y - root.pad) / root.pitch)
            if (idx < 0 || idx >= 5) return
            if (idx <= root.count) services.workspace(idx)
            else services.shortcut("tasks")
        }
        onWheel: wheel => {
            const n = root.count
            if (n <= 1) return
            const next = Math.max(0, Math.min(n - 1, root.active + (wheel.angleDelta.y > 0 ? -1 : 1)))
            if (next !== root.active) services.workspace(next)
        }
    }
}
