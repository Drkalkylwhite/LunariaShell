import QtQuick

Item {
    id: root
    readonly property bool styleMode: panel.page === "style"
    Row {
        x: 18; y: 17; spacing: 8
        Action { caption: "Управление"; glyph: "tune"; chosen: !root.styleMode; width: 188; height: 44; onClicked: panel.page="controls" }
        Action { caption: "Оформление"; glyph: "palette"; chosen: root.styleMode; width: 188; height: 44; onClicked: panel.page="style" }
    }
    Column {
        visible: root.styleMode; x: 18; y: 78; spacing: 7
        Repeater {
            model: ["dynamic","light","frame","dock","desktopClock","motion","osd","hideTaskbar"]
            Rectangle {
                width: 384; height: 41; radius: 20; color: theme.card
                Icon { x: 16; anchors.verticalCenter: parent.verticalCenter; text: ["palette","light_mode","rounded_corner","dock_to_bottom","schedule","animation","volume_up","desktop_windows"][index] }
                Label { x: 54; anchors.verticalCenter: parent.verticalCenter; text: ["Цвета из обоев","Светлая тема","Рамка экрана","Выдвижная панель Dock","Часы на рабочем столе","Анимации панелей","Индикатор громкости","Скрыть панель Windows"][index] }
                Rectangle {
                    property bool checked: modelData === "hideTaskbar" ? taskbar.hidden : services.state[modelData]
                    x: 320; y: 7; width: 48; height: 27; radius: 14
                    color: checked ? theme.primary : theme.hover
                    Rectangle {
                        x: parent.checked ? 24 : 5; y: 4; width: 19; height: 19; radius: 10
                        color: parent.checked ? theme.bg : theme.dim
                        Behavior on x { NumberAnimation { duration: 130 } }
                    }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: {
                    if (modelData === "hideTaskbar") taskbar.hidden = !taskbar.hidden
                    else services.option(modelData,!services.state[modelData])
                } }
            }
        }
        Rectangle {
            width: 384; height: 50; radius: 21; color: theme.card
            Label { x: 16; anchors.verticalCenter: parent.verticalCenter; text: "Схема"; font.pixelSize: 14; color: theme.dim }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                Repeater {
                    model: services.schemes
                    Rectangle {
                        required property var modelData
                        readonly property bool picked: services.state.scheme === modelData.id
                        width: 24; height: 24; radius: 12
                        color: modelData.swatch
                        border.width: picked ? 2.5 : 0
                        border.color: theme.text
                        scale: picked ? 1.15 : swHit.containsMouse ? 1.08 : 1
                        Behavior on scale { Motion { kind: Motion.Fast } }
                        Icon {
                            anchors.centerIn: parent; visible: modelData.id === "dynamic"
                            text: "auto_awesome"; font.pixelSize: 14; color: theme.bg
                        }
                        MouseArea {
                            id: swHit; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: services.setScheme(modelData.id)
                        }
                    }
                }
            }
        }
        Rectangle {
            width: 384; height: 46; radius: 21; color: theme.card
            Icon { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "lock"; font.pixelSize: 19; color: theme.tertiary }
            TextInput {
                id: pinInput; x: 44; width: 200; anchors.verticalCenter: parent.verticalCenter
                echoMode: TextInput.Password; color: theme.text; font.pixelSize: 14; clip: true
                Label {
                    visible: !pinInput.text && !pinInput.preeditText; anchors.verticalCenter: parent.verticalCenter
                    color: theme.dim; font.pixelSize: 13
                    text: systemBridge.hasPin ? "PIN задан · новый PIN" : "PIN заставки LunariaShell"
                }
                onAccepted: if (text.trim()) { systemBridge.setPin(text); clear() }
            }
            Action {
                x: 254; anchors.verticalCenter: parent.verticalCenter; height: 32; width: 118; base: theme.hover
                caption: pinInput.text ? "Сохранить" : (systemBridge.hasPin ? "Сбросить" : "Задать")
                onClicked: {
                    if (pinInput.text.trim()) { systemBridge.setPin(pinInput.text); pinInput.clear() }
                    else if (!pinInput.text && systemBridge.hasPin) systemBridge.setPin("")
                    else pinInput.forceActiveFocus()
                }
            }
        }
        Action { glyph: "wallpaper"; caption: "Выбрать обои Windows"; width: 384; height: 46; base: theme.card; onClicked: { panel.hide(); services.chooseWallpaper() } }
    }
    Column {
        visible: !root.styleMode; x: 18; y: 78; spacing: 10
        Grid {
            columns: 2; spacing: 8
            Repeater {
                model: ["network-status","bluetooth","mute","quick","tray","windows"]
                Action {
                    width: 188; height: 50; base: theme.card
                    glyph: [bar.net,"bluetooth",bar.speaker,"tune","expand_less","grid_view"][index]
                    caption: ["Сеть","Bluetooth",bar.stats.muted ? "Без звука" : "Звук "+Math.max(0,bar.stats.volume)+"%","Параметры","Системный трей","Окна"][index]
                    ink: index%2 ? theme.tertiary : theme.secondary
                    onClicked: {
                        if (index === 2) systemBridge.mute()
                        else if(index === 4) bar.openTray()
                        else if(index === 5) bar.showPage("windows")
                        else {
                            panel.hide()
                            if (index < 2) systemBridge.settings(modelData)
                            else services.shortcut(modelData)
                        }
                    }
                }
            }
        }
        Row {
            spacing: 8
            Label { width: 330; height: 38; text: "Уведомления оболочки"; font.pixelSize: 17 }
            Action { glyph: "clear_all"; hint: "Очистить"; onClicked: bar.events=[] }
        }
        ListView {
            width: 384; height: 96; spacing: 4; clip: true
            model: bar.events
            delegate: Rectangle {
                width: 384; height: 44; radius: 18; color: theme.card
                Label { x: 15; height: 44; color: theme.secondary; text: modelData.time; font.pixelSize: 13 }
                Label { x: 70; height: 44; width: 298; text: modelData.message; font.pixelSize: 14 }
            }
            Label { visible: !parent.count; anchors.centerIn: parent; text: "Новых уведомлений нет"; color: theme.dim }
        }
        Action { glyph: "notifications"; caption: "Центр уведомлений"; base: theme.card; width: 384; height: 44; onClicked: bar.showPage("notifications") }
    }
}
