import QtQuick

Item {
    id: root
    required property color ink
    required property int percent
    property string glyph
    property string caption
    property real thickness: 6
    property real fraction: Math.min(1,Math.max(0,percent/100))
    Behavior on fraction { Motion { kind: Motion.Standard; instant: !root.visible || !panel.visible } }
    Canvas {
        anchors.fill: parent
        property color color: root.ink
        property color back: Qt.alpha(root.ink,0.15)
        property real value: root.fraction
        onColorChanged: if(visible) requestPaint()
        onValueChanged: if(visible) requestPaint()
        onVisibleChanged: if(visible) requestPaint()
        onWidthChanged: requestPaint()
        onPaint: {
            const c=getContext("2d"), r=(width-root.thickness-2)/2, start=-Math.PI/2
            c.reset()
            c.lineWidth=root.thickness
            c.lineCap="round"
            function arc(from,to,colour) {
                if(to<=from) return
                c.beginPath()
                c.strokeStyle=colour
                c.arc(width/2,height/2,r,start+from,start+to)
                c.stroke()
            }
            const end=Math.PI*2*value, gap=(root.thickness+3)/r
            arc(end+gap,Math.PI*2-gap,back)
            arc(0,Math.max(0.001,end),color)
        }
    }
    Icon {
        anchors.centerIn: parent; text: root.glyph; color: root.ink; font.pixelSize: 26
        opacity: !root.caption && !hit.containsMouse ? 1 : 0
        Behavior on opacity { Motion { kind: Motion.Effect } }
    }
    Column {
        anchors.centerIn: parent; spacing: root.width < 170 ? 2 : 6
        opacity: root.caption || hit.containsMouse ? 1 : 0
        Behavior on opacity { Motion { kind: Motion.Effect } }
        Label {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.percent+"%"; font.pixelSize: root.caption ? Math.round(root.width * 0.21) : 15
            font.weight: Font.DemiBold; color: root.ink
        }
        Label { visible: !!root.caption; anchors.horizontalCenter: parent.horizontalCenter; text: root.caption; font.pixelSize: root.width < 170 ? 13 : 15; color: theme.dim }
    }
    MouseArea {
        id: hit; anchors.fill: parent; hoverEnabled: true
        cursorShape: root.caption ? Qt.ArrowCursor : Qt.PointingHandCursor
        onClicked: if(!root.caption) panel.page="resources"
    }
}
