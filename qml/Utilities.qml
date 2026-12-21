import QtQuick

Item {
    id: root
    readonly property bool awake: !!bar.stats.keepAwake

    Column {
        x: 20; y: 18; width: parent.width - 40; spacing: 12

        Row {
            width: parent.width; spacing: 8
            Label {
                width: parent.width - 88; height: 38
                text: "Утилиты"; font.pixelSize: 21; font.weight: Font.DemiBold
            }
            Action { glyph: "palette"; hint: "Оформление"; base: theme.card; onClicked: bar.showPage("style") }
            Action { glyph: "close"; hint: "Закрыть"; base: theme.card; onClicked: panel.dismiss() }
        }

        // Idle inhibit card (analog of Caelestia utilities/cards/IdleInhibit.qml)
        Rectangle {
            width: parent.width; height: 66; radius: 22
            color: root.awake ? Qt.alpha(theme.primary, 0.22) : theme.card
            border.width: root.awake ? 1 : 0
            border.color: Qt.alpha(theme.primary, 0.55)
            Behavior on color { ColorAnimation { duration: 150 } }
            Rectangle {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: 40; height: 40; radius: 20
                color: root.awake ? theme.primary : theme.hover
                Icon {
                    anchors.centerIn: parent
                    text: root.awake ? "coffee" : "bedtime"
                    color: root.awake ? theme.bg : theme.primary
                }
            }
            Column {
                x: 66; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 134; spacing: 2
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

        // Capture actions (Snipping / Screen Record)
        Row {
            width: parent.width; spacing: 8
            Action {
                width: (parent.width - 8) / 2; height: 48; base: theme.card
                glyph: "crop"; caption: "Снимок области"; ink: theme.secondary
                onClicked: { panel.hide(); services.shortcut("snip") }
            }
            Action {
                width: (parent.width - 8) / 2; height: 48; base: theme.card
                glyph: "videocam"; caption: "Запись экрана"; ink: theme.tertiary
                onClicked: { panel.hide(); services.shortcut("record") }
            }
        }

        // Quick toggles grid (analog of Caelestia utilities/cards/Toggles.qml)
        Grid {
            width: parent.width; columns: 2; spacing: 8
            Action {
                width: (parent.width - 8) / 2; height: 46; base: theme.card
                chosen: !services.state.banners
                glyph: services.state.banners ? "notifications_active" : "notifications_off"
                caption: "Не беспокоить"
                onClicked: services.option("banners", !services.state.banners)
            }
            Action {
                width: (parent.width - 8) / 2; height: 46; base: theme.card
                chosen: !!services.state.light
                glyph: services.state.light ? "light_mode" : "dark_mode"
                caption: services.state.light ? "Светлая тема" : "Тёмная тема"
                onClicked: services.option("light", !services.state.light)
            }
            Action {
                width: (parent.width - 8) / 2; height: 46; base: theme.card
                chosen: tiler.enabled
                glyph: "auto_awesome_mosaic"; caption: "Автотайлинг"
                onClicked: tiler.enabled = !tiler.enabled
            }
            Action {
                width: (parent.width - 8) / 2; height: 46; base: theme.card
                glyph: "nightlight"; caption: "Ночной свет"; ink: theme.tertiary
                onClicked: { panel.hide(); systemBridge.settings("nightlight") }
            }
        }

        // Bottom quick links
        Row {
            width: parent.width; spacing: 8
            Action {
                width: (parent.width - 16) / 3; height: 40; base: theme.card
                glyph: bar.net; caption: "Сеть"; ink: theme.secondary
                onClicked: { panel.hide(); systemBridge.settings("network-status") }
            }
            Action {
                width: (parent.width - 16) / 3; height: 40; base: theme.card
                glyph: "bluetooth"; caption: "BT"; ink: theme.primary
                onClicked: { panel.hide(); systemBridge.settings("bluetooth") }
            }
            Action {
                width: (parent.width - 16) / 3; height: 40; base: theme.card
                chosen: !!services.state.frame
                glyph: "rounded_corner"; caption: "Рамка"
                onClicked: services.option("frame", !services.state.frame)
            }
        }
    }
}
