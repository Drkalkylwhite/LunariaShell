import QtQuick

Item {
    property bool persistent: false
    function closeTransient() { if (!persistent) panel.hide() }
    Row {
        anchors.centerIn: parent; spacing: 6
        Action { width: 48; height: 48; glyph: "apps"; base: theme.card; hint: "Приложения"; onClicked: bar.showPage("apps") }
        Action { width: 48; height: 48; glyph: "folder"; ink: theme.tertiary; base: theme.card; hint: "Проводник"; onClicked: { closeTransient(); services.shortcut("explorer") } }
        Repeater {
            model: systemBridge.windows.slice(0,10)
            Rectangle {
                width: 48; height: 48; radius: 18; color: hit.containsMouse ? theme.hover : theme.card
                scale: hit.containsMouse ? 1.12 : 1
                Behavior on scale { Motion { kind: Motion.Fast } }
                Image {
                    source: "image://windows/" + systemBridge.icon(index)
                    anchors.centerIn: parent; width: 32; height: 32; smooth: true; asynchronous: true
                }
                Rectangle {
                    y: 52; anchors.horizontalCenter: parent.horizontalCenter
                    Behavior on width { Motion {} }
                    width: systemBridge.selected === index ? 18 : 5; height: 4; radius: 2; color: theme.primary
                }
                MouseArea {
                    id: hit; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { closeTransient(); systemBridge.activate(index) }
                }
            }
        }
        Action { width: 48; height: 48; glyph: "grid_view"; hint: "Все окна"; base: theme.card; onClicked: bar.showPage("windows") }
    }
}
