import QtQuick
import QtQuick.Window

Window {
    id: clockWin
    // An owned HWND sent to HWND_BOTTOM also demotes its owner and sibling tools.
    transientParent: null
    objectName: "desktopClock"
    readonly property var ru: Qt.locale("ru_RU")
    visible: !systemBridge.preview && !bar.fullscreen && !bar.locked && !!services.state.desktopClock
    color: "transparent"
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput | Qt.WindowStaysOnBottomHint
    width: Math.max(460, contentRow.implicitWidth + 64)
    height: 146
    screen: bar.screen
    x: bar.originX + Math.round((Screen.width + bar.width - width) / 2)
    y: bar.originY + Math.round(Screen.height * 0.14)

    onVisibleChanged: if (visible) systemBridge.sendToBottom(clockWin)
    Timer { interval: 2500; repeat: true; running: clockWin.visible; onTriggered: systemBridge.sendToBottom(clockWin) }

    Rectangle {
        anchors.fill: parent
        radius: 34
        color: Qt.alpha(theme.bg, 0.42)
        border.width: 1
        border.color: Qt.alpha(theme.primary, 0.14)

        Row {
            id: contentRow
            anchors.centerIn: parent
            spacing: 22

            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Label {
                    text: Qt.formatTime(bar.now, "HH")
                    font.pixelSize: 78; font.weight: Font.Bold
                    color: theme.primary
                }
                Label {
                    text: ":"
                    font.pixelSize: 74; font.weight: Font.Normal
                    color: theme.tertiary; opacity: 0.82
                    y: -6
                }
                Label {
                    text: Qt.formatTime(bar.now, "mm")
                    font.pixelSize: 78; font.weight: Font.Bold
                    color: theme.secondary
                }
            }

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 4; height: 84; radius: 2
                color: theme.primary; opacity: 0.78
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Label {
                    text: clockWin.ru.standaloneMonthName(bar.now.getMonth()).toUpperCase()
                    font.pixelSize: 18; font.weight: Font.Bold; font.letterSpacing: 3
                    color: theme.secondary
                }
                Label {
                    text: Qt.formatDate(bar.now, "dd")
                    font.pixelSize: 34; font.weight: Font.DemiBold; font.letterSpacing: 2
                    color: theme.primary
                }
                Label {
                    text: clockWin.ru.toString(bar.now, "dddd")
                    font.pixelSize: 15; font.letterSpacing: 1.5; font.capitalization: Font.Capitalize
                    color: theme.secondary
                }
            }
        }
    }
}
