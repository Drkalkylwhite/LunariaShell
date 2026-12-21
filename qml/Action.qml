import QtQuick

Rectangle {
    id: button
    property string glyph
    property string caption
    property string hint: caption
    property bool chosen: false
    property color ink: theme.primary
    property color base: "transparent"
    signal clicked()
    signal scrolled(int delta)
    implicitWidth: caption ? content.width + 28 : 38
    implicitHeight: 38
    radius: hit.pressed ? Math.min(height*0.32,14) : height / 2
    Behavior on radius { Motion { kind: Motion.Fast } }
    color: chosen ? ink : hit.containsMouse ? theme.hover : base
    scale: hit.pressed ? 0.94 : 1
    opacity: enabled ? 1 : 0.42
    Behavior on scale { Motion { kind: Motion.Fast } }
    Behavior on color { ColorAnimation { duration: services.state.motion ? 140 : 0 } }
    Accessible.role: Accessible.Button
    Accessible.name: hint
    Accessible.onPressAction: clicked()
    Row {
        id: content
        anchors.centerIn: parent
        spacing: 8
        Icon {
            visible: !!button.glyph
            text: button.glyph
            color: button.chosen ? theme.bg : button.ink
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            visible: !!button.caption
            text: button.caption
            color: button.chosen ? theme.bg : theme.text
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    MouseArea {
        id: hit
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: button.clicked()
        onWheel: wheel => button.scrolled(wheel.angleDelta.y)
    }
}
