import QtQuick

Item {
    id: disc
    property bool radial: false
    property var samples: []
    readonly property var song: services.media
    readonly property real progress: song.duration > 0 ? Math.min(1, Math.max(0, song.position / song.duration)) : 0
    readonly property bool moving: (panel.visible || bar.locked) && visible && !!song.playing && services.state.motion
    property real phase: 0
    NumberAnimation on phase {
        from: 0; to: 2*Math.PI; loops: Animation.Infinite; duration: 2000
        running: disc.moving && !disc.radial
    }
    Canvas {
        anchors.fill: parent
        property color ink: theme.primary
        property real angle: disc.phase
        property real percent: disc.progress
        property var levels: disc.samples
        Behavior on percent { Motion { kind: Motion.Standard; factor: 1.5 } }
        onInkChanged: requestPaint()
        onVisibleChanged: if(visible) requestPaint()
        onPercentChanged: if(visible) requestPaint()
        onAngleChanged: if(visible) requestPaint()
        onLevelsChanged: if(visible && disc.radial) requestPaint()
        onPaint: {
            const c=getContext("2d"), mid=width/2
            c.reset(); c.translate(mid,mid); c.lineCap="round"
            if(disc.radial) {
                const n=48
                c.lineWidth=5; c.strokeStyle=ink
                c.beginPath()
                for(let i=0;i<n;++i) {
                    const amplitude=levels[n-1-i] || 0
                    c.moveTo(0,-mid*0.67); c.lineTo(0,-mid*(0.71+0.27*amplitude))
                    c.rotate(Math.PI*2/n)
                }
                c.stroke()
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
    Rectangle {
        anchors.centerIn: parent
        width: disc.radial ? parent.width*0.60 : parent.width-34
        height: width; radius: width/2
        color: theme.hover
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
            anchors.fill: parent; source: disc.song.cover || ""
            asynchronous: true; smooth: true
            opacity: status===Image.Ready ? 1 : 0
            Behavior on opacity { Motion { kind: Motion.Effect } }
        }
    }
}
