import QtQuick

Item {
    id: trayPage
    Row {
        x: 18; y: 16; spacing: 10
        Label { width: 284; height: 40; font.pixelSize: 22; text: "Системный трей" }
        Action { glyph: "refresh"; base: theme.card; hint: "Обновить"; onClicked: bar.openTray() }
        Action { glyph: "settings"; base: theme.card; hint: "Панель задач"; onClicked: { panel.hide(); systemBridge.settings("taskbar") } }
    }
    Label { x: 18; y: 65; color: theme.dim; font.pixelSize: 13; text: "Левая кнопка открывает, правая вызывает меню" }
    ListView {
        id: view
        anchors.fill: parent; anchors.margins: 18; anchors.topMargin: 100; anchors.bottomMargin: 72
        clip: true; spacing: 5
        model: trayBridge.items
        Label { anchors.centerIn: parent; text: trayBridge.busy ? "Получение значков…" : "Нет доступных значков"; visible: !view.count }
        delegate: Rectangle {
            width: view.width; height: 52; radius: 24
            color: area.containsMouse ? theme.hover : theme.card
            Behavior on color { ColorAnimation { duration: 130 } }
            Image { id: picture; x: 14; y: 14; width: 24; height: 24; source: modelData.image }
            Icon { visible: picture.status!==Image.Ready; x: 14; y: 14; text: ["apps","lan","volume_up","schedule"][index%4] }
            Label { x: 54; width: parent.width-126; height: 52; text: modelData.title }
            Icon { x: parent.width-70; y: 16; color: theme.dim; text: modelData.hidden ? "expand_less" : "arrow_outward"; font.pixelSize: 17 }
            MouseArea {
                id: area; anchors.fill: parent; hoverEnabled: true; enabled: !trayBridge.busy
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: mouse => { panel.hide(); trayBridge.activate(index,mouse.button===Qt.RightButton) }
            }
            Action {
                x: parent.width-45; y: 7; glyph: "push_pin"
                hint: "Закрепить на панели до выхода"
                chosen: bar.pinnedKeys.includes(modelData.key)
                onClicked: bar.togglePin(modelData.key)
            }
        }
    }
    Action {
        anchors.horizontalCenter: parent.horizontalCenter; y: parent.height-56
        width: 384; base: theme.card; glyph: "keyboard"; caption: "Перейти к значкам Windows"
        onClicked: { panel.hide(); services.shortcut("tray") }
    }
}
