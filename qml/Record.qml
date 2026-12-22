import QtQuick

Item {
    id: disc
    property bool radial: false
    property var samples: []
    readonly property var song: services.media
    readonly property real progress: song.duration > 0 ? Math.min(1, Math.max(0, services.mediaPosition / song.duration)) : 0
    readonly property bool moving: (panel.visible || bar.locked) && visible && !!song.playing && services.state.motion && !services.state.gameMode
    property real phase: 0
    property real spin: 0
    NumberAnimation on phase {
        from: 0; to: 2*Math.PI; loops: Animation.Infinite; duration: 2000
        running: disc.moving && !disc.radial
    }
    NumberAnimation on spin {
        from: 0; to: 360; loops: Animation.Infinite; duration: 24000
        running: disc.moving
    }
    Canvas {
        anchors.fill: parent
        property color ink: theme.primary
        property color accent: theme.tertiary
        property real angle: disc.phase
        property real percent: disc.progress
        property var levels: disc.samples
        Behavior on percent { Motion { kind: Motion.Standard; factor: 1.5; instant: !disc.visible || (!panel.visible && !bar.locked) } }
        onInkChanged: if (visible) requestPaint()
        onAccentChanged: if (visible) requestPaint()
        onVisibleChanged: if(visible) requestPaint()
        onPercentChanged: if(visible && !disc.radial) requestPaint()
        onAngleChanged: if(visible) requestPaint()
        onLevelsChanged: if(visible && disc.radial) requestPaint()
        onPaint: {
            const c=getContext("2d"), mid=width/2
            c.reset(); c.translate(mid,mid); c.lineCap="round"
            if(disc.radial) {
                const n=48
                c.lineWidth=4.5
                for(let i=0;i<n;++i) {
                    const amplitude=levels[n-1-i] || 0
                    c.strokeStyle = amplitude > 0.55 ? accent : ink
                    c.beginPath()
                    c.moveTo(0,-mid*0.66)
                    c.lineTo(0,-mid*(0.70+0.28*amplitude))
                    c.stroke()
                    c.rotate(Math.PI*2/n)
                }
            } else {
                const start=-Math.PI, end=start+Math.PI*percent, radius=mid-7
                c.lineWidth=6
                c.strokeStyle=Qt.alpha(ink,0.17)
                c.beginPath()
                if(end<-.12) c.arc(0,0,radius,end+.12,0)
                c.stroke()
                c.strokeStyle=ink; c.beginPath()
                for(let i=0;i<=120;i++) {
                    const a=start+Math.max(0.003,end-start)*i/120
                    const r=radius+Math.sin(16*a-angle)*2.1
                    if(i===0) c.moveTo(r*Math.cos(a),r*Math.sin(a))
                    else c.lineTo(r*Math.cos(a),r*Math.sin(a))
                }
                c.stroke()
            }
        }
    }
    // Rotating album cover art with subtle beat pulse (matching Caelestia CoverVisualiser)
    Rectangle {
        anchors.centerIn: parent
        width: disc.radial ? parent.width*0.60 : parent.width-34
        height: width; radius: width/2
        color: theme.hover
        rotation: disc.spin
        scale: disc.moving ? (1.0 + Math.min(0.05, (services.peak || 0) * 0.08)) : 1.0
        Behavior on scale { Motion { kind: Motion.Fast; factor: 0.5 } }
        Repeater {
            model: 4
            Rectangle {
                anchors.centerIn: parent; width: parent.width-14-index*13; height: width; radius: width/2
                color: "transparent"; border.width: 1; border.color: Qt.alpha(theme.tertiary,0.22)
            }
        }
        Rectangle {
            anchors.centerIn: parent; width: parent.width*.44; height: width; radius: width/2
            color: theme.tertiary
            Icon { anchors.centerIn: parent; text: "music_note"; color: theme.bg; font.pixelSize: parent.width*.54 }
        }
        Image {
            anchors.fill: parent
            // Keep the shared cache for the active cover, but release this
            // instance's image when its tab/window is not displayed.
            source: disc.visible && (panel.visible || bar.locked) ? (disc.song.cover || "") : ""
            asynchronous: true; smooth: true
            opacity: status===Image.Ready ? 1 : 0
            Behavior on opacity { Motion { kind: Motion.Effect } }
        }
    }
}
