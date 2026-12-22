import QtQuick

// A small original headphone-wearing cat, drawn in theme colours.
Item {
    id: pet
    property bool playing: !!services.media.playing && visible && panel.visible && services.state.motion && !services.state.gameMode
    property real beat: 0
    SequentialAnimation on beat {
        running: pet.playing; loops: Animation.Infinite
        NumberAnimation { from: 0; to: 1; duration: 210; easing.type: Easing.InOutSine }
        NumberAnimation { from: 1; to: 0; duration: 280; easing.type: Easing.InOutSine }
    }
    Canvas {
        id: drawing
        anchors.fill: parent
        property real bounce: pet.playing ? pet.beat : 0
        property color outline: theme.text
        property color shell: theme.primary
        property color fill: theme.card
        property color blush: theme.tertiary
        onBounceChanged: if (visible) requestPaint()
        onOutlineChanged: if (visible) requestPaint()
        onShellChanged: if (visible) requestPaint()
        onFillChanged: if (visible) requestPaint()
        onBlushChanged: if (visible) requestPaint()
        onVisibleChanged: if(visible) requestPaint()
        onPaint: {
            const c=getContext("2d"), b=bounce
            c.reset(); c.scale(width/180,height/94); c.lineWidth=3.3; c.lineJoin="round"; c.lineCap="round"
            function oval(x,y,rx,ry,col,edge) {
                c.beginPath(); c.ellipse(x-rx,y-ry,2*rx,2*ry)
                c.fillStyle=col; c.fill()
                if(edge) {c.strokeStyle=outline; c.stroke()}
            }
            c.save(); c.translate(0,5*b)
            c.strokeStyle=shell; c.lineWidth=7
            c.beginPath(); c.arc(90,57,51,3.2,6.23); c.stroke()
            c.lineWidth=3.3
            c.beginPath(); c.moveTo(33,72)
            c.quadraticCurveTo(32,53,45,38); c.lineTo(46,12)
            c.quadraticCurveTo(46,7,67,24); c.quadraticCurveTo(88,16,112,24)
            c.quadraticCurveTo(134,8,134,13); c.lineTo(135,39)
            c.quadraticCurveTo(147,50,147,72); c.closePath()
            c.fillStyle=fill; c.fill(); c.strokeStyle=outline; c.stroke()
            for(let x of [40,140]) oval(x,54,10,17,shell,true)
            for(let x of [70,110]) oval(x,45,3,4,outline,false)
            for(let x of [63,117]) oval(x,54,6,2.4,blush,false)
            c.beginPath(); c.moveTo(81,51); c.quadraticCurveTo(86,59,90,51); c.quadraticCurveTo(94,59,99,51); c.stroke()
            c.restore()
            c.strokeStyle=shell; c.beginPath(); c.moveTo(15,77); c.lineTo(165,77); c.stroke()
            oval(55,74-9*b,14,8,fill,true); oval(125,74-(pet.playing ? 9*(1-b) : 0),14,8,fill,true)
        }
    }
    Icon { x: 0; y: height*.3 + pet.beat*4; text: "music_note"; font.pixelSize: Math.round(parent.width/8); color: theme.tertiary; visible: pet.playing }
}
