import QtQuick

Item {
    id: root
    readonly property bool awake: !!bar.stats.keepAwake
    readonly property bool hasBrightness: (bar.stats.brightness ?? -1) >= 0
    readonly property int panelHeight: hasBrightness ? 524 : 468

    Column {
        x: 20; y: 18; width: parent.width - 40; spacing: 10

        Row {
            width: parent.width; spacing: 8
            Label {
                width: parent.width - 88; height: 38
                text: "Утилиты"; font.pixelSize: 21; font.weight: Font.DemiBold
            }
            Action { glyph: "palette"; hint: "Оформление"; base: theme.card; onClicked: bar.showPage("settings") }
            Action { glyph: "close"; hint: "Закрыть"; base: theme.card; onClicked: panel.dismiss() }
        }

        // Idle inhibit card
        Rectangle {
            width: parent.width; height: 64; radius: 22
            color: root.awake ? Qt.alpha(theme.primary, 0.22) : theme.card
            border.width: root.awake ? 1 : 0
            border.color: Qt.alpha(theme.primary, 0.55)
            Behavior on color { ColorAnimation { duration: 150 } }
            Rectangle {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: 38; height: 38; radius: 19
                color: root.awake ? theme.primary : theme.hover
                Icon {
                    anchors.centerIn: parent
                    text: root.awake ? "coffee" : "bedtime"
                    color: root.awake ? theme.bg : theme.primary
                }
            }
            Column {
                x: 64; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 130; spacing: 2
                Label {
                    width: parent.width; text: "Не усыплять экран"
                    font.pixelSize: 15; font.weight: Font.DemiBold
                    color: root.awake ? theme.primary : theme.text
                }
                Label {
                    width: parent.width; font.pixelSize: 12; color: theme.dim
                    text: root.awake ? "Сон и гашение экрана отключены" : "Обычный режим сна"
                }
            }
            Rectangle {
                anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                width: 46; height: 26; radius: 13
                color: root.awake ? theme.primary : theme.hover
                Rectangle {
                    x: root.awake ? 23 : 4; y: 4; width: 18; height: 18; radius: 9
                    color: root.awake ? theme.bg : theme.dim
                    Behavior on x { NumberAnimation { duration: 130 } }
                }
            }
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: systemBridge.keepAwake = !root.awake
            }
        }

        // Brightness slider (DDC/CI per-monitor or WMI laptop panel)
        Rectangle {
            visible: root.hasBrightness
            width: parent.width; height: 46; radius: 18; color: theme.card
            Icon { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "brightness_medium"; font.pixelSize: 20; color: theme.tertiary }
            Rectangle {
                x: 46; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 102; height: 14; radius: 7; color: theme.hover
                Rectangle {
                    width: parent.width * Math.max(0, bar.stats.brightness ?? 0) / 100
                    height: parent.height; radius: 7; color: theme.tertiary
                    Behavior on width { Motion { kind: Motion.Fast } }
                }
                MouseArea {
                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                    onPressed: mouse => systemBridge.setBrightness(Math.round(100 * mouse.x / width), bar)
                    onPositionChanged: mouse => { if (pressed) systemBridge.setBrightness(Math.round(100 * mouse.x / width), bar) }
                }
            }
            Label {
                anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                font.pixelSize: 13; font.weight: Font.DemiBold; color: theme.tertiary
                text: Math.max(0, bar.stats.brightness ?? 0) + "%"
            }
        }

        // Capture actions
        Row {
            width: parent.width; spacing: 8
            Action {
                width: (parent.width - 8) / 2; height: 46; base: theme.card
                glyph: "crop"; caption: "Скриншот"; ink: theme.secondary
                onClicked: { panel.hide(); captureBridge.begin() }
            }
            Action {
                width: (parent.width - 8) / 2; height: 46; base: theme.card
                glyph: "videocam"; caption: "Запись экрана"; ink: theme.tertiary
                onClicked: { panel.hide(); services.shortcut("record") }
            }
        }

        // Quick toggles grid (including Game Mode from Caelestia utilities/cards/Toggles.qml)
        Grid {
            width: parent.width; columns: 2; spacing: 8
            Action {
                width: (parent.width - 8) / 2; height: 44; base: theme.card
                chosen: !!services.state.gameMode
                glyph: "sports_esports"; caption: "Игровой режим"
                onClicked: services.option("gameMode", !services.state.gameMode)
            }
            Action {
                width: (parent.width - 8) / 2; height: 44; base: theme.card
                chosen: !services.state.banners
                glyph: services.state.banners ? "notifications_active" : "notifications_off"
                caption: "Не беспокоить"
                onClicked: services.option("banners", !services.state.banners)
            }
            Action {
                width: (parent.width - 8) / 2; height: 44; base: theme.card
                chosen: !!services.state.light
                glyph: services.state.light ? "light_mode" : "dark_mode"
                caption: services.state.light ? "Светлая тема" : "Тёмная тема"
                onClicked: services.option("light", !services.state.light)
            }
            Action {
                width: (parent.width - 8) / 2; height: 44; base: theme.card
                chosen: tiler.enabled
                glyph: "auto_awesome_mosaic"; caption: "Автотайлинг"
                onClicked: tiler.enabled = !tiler.enabled
            }
            Action {
                width: (parent.width - 8) / 2; height: 44; base: theme.card
                glyph: "nightlight"; caption: "Ночной свет"; ink: theme.tertiary
                onClicked: { panel.hide(); systemBridge.settings("nightlight") }
            }
            Action {
                width: (parent.width - 8) / 2; height: 44; base: theme.card
                chosen: !!services.state.frame
                glyph: "rounded_corner"; caption: "Рамка экрана"
                onClicked: services.option("frame", !services.state.frame)
            }
        }

        // Bottom quick links
        Row {
            width: parent.width; spacing: 8
            Action {
                width: (parent.width - 16) / 3; height: 40; base: theme.card
                glyph: bar.net; caption: "Сеть"; ink: theme.secondary
                onClicked: { bar.showPage("wifi") }
            }
            Action {
                width: (parent.width - 16) / 3; height: 40; base: theme.card
                glyph: "bluetooth"; caption: "BT"; ink: theme.primary
                onClicked: { bar.showPage("bluetooth") }
            }
            Action {
                width: (parent.width - 16) / 3; height: 40; base: theme.card
                glyph: "headphones"; caption: "Звук"; ink: theme.tertiary
                onClicked: { bar.showPage("audio") }
            }
        }
    }
}
