import QtQuick

Item {
    id: root
    readonly property var apps: systemBridge.audioApps
    readonly property var devices: systemBridge.audioDevices
    readonly property int deviceHeight: devices.length > 0 ? 52 : 0
    readonly property int panelHeight: apps.length > 0 ? Math.min(540, 212 + deviceHeight + apps.length * 68) : (186 + deviceHeight)
    onVisibleChanged: if (visible) systemBridge.refreshAudio()

    Column {
        x: 20; y: 18; width: parent.width - 40; spacing: 12

        // Master volume header
        Row {
            width: parent.width; spacing: 8
            Action { glyph: bar.speaker; hint: "Отключить звук"; base: theme.card; onClicked: systemBridge.mute() }
            Label {
                width: parent.width - 92; height: 38
                font.pixelSize: 17; font.weight: Font.DemiBold
                text: bar.stats.volume < 0 ? "Нет аудиоустройства" : "Громкость · " + bar.stats.volume + "%"
            }
            Action { glyph: "tune"; hint: "Параметры звука"; base: theme.card; onClicked: { panel.hide(); systemBridge.settings("sound") } }
        }

        // Master volume slider
        Rectangle {
            width: parent.width; height: 24; radius: 12; color: theme.hover
            Rectangle {
                width: parent.width * Math.max(0, bar.stats.volume) / 100
                height: parent.height; radius: 12; color: bar.stats.muted ? theme.dim : theme.primary
                Behavior on width { Motion { kind: Motion.Fast } }
            }
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onPressed: mouse => systemBridge.volume(Math.round(100 * mouse.x / width))
                onPositionChanged: mouse => { if (pressed) systemBridge.volume(Math.round(100 * mouse.x / width)) }
            }
        }

        // Active output device row
        Rectangle {
            visible: root.devices.length > 0
            width: parent.width; height: 42; radius: 16; color: theme.card
            Icon { x: 12; anchors.verticalCenter: parent.verticalCenter; text: "headphones"; font.pixelSize: 18; color: theme.tertiary }
            Label {
                x: 40; width: parent.width - 86; anchors.verticalCenter: parent.verticalCenter
                font.pixelSize: 13; color: theme.text
                text: {
                    const active = root.devices.find(d => d.active) || root.devices[0]
                    return active ? active.name : "Устройство вывода"
                }
            }
            Icon { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: "open_in_new"; font.pixelSize: 16; color: theme.dim }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { panel.hide(); systemBridge.settings("sound") } }
        }

        // Per-app WASAPI mixer section
        Item {
            width: parent.width; height: 24
            visible: root.apps.length > 0
            Label {
                anchors.verticalCenter: parent.verticalCenter
                text: "Микшер приложений"; font.pixelSize: 13; font.weight: Font.DemiBold; color: theme.dim
            }
            Action {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                width: 28; height: 28; glyph: "refresh"; hint: "Обновить список"
                onClicked: systemBridge.refreshAudio()
            }
        }

        Flickable {
            width: parent.width
            height: Math.max(0, root.height - 18 - y - 16)
            visible: root.apps.length > 0
            clip: true
            contentWidth: width
            contentHeight: appCol.implicitHeight
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: appCol
                width: parent.width; spacing: 8
                Repeater {
                    model: root.apps
                    Rectangle {
                        id: appCard
                        required property var modelData
                        width: appCol.width; height: 60; radius: 18; color: theme.card
                        Action {
                            x: 10; anchors.verticalCenter: parent.verticalCenter
                            width: 34; height: 34; base: theme.hover
                            glyph: appCard.modelData.muted || appCard.modelData.volume === 0 ? "volume_off" : "volume_up"
                            ink: appCard.modelData.muted ? theme.dim : theme.secondary
                            onClicked: systemBridge.toggleAppMute(appCard.modelData.id)
                        }
                        Item {
                            x: 54; y: 9; width: parent.width - 68; height: 20
                            Label {
                                anchors.left: parent.left; anchors.right: pctLabel.left; anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                text: appCard.modelData.name; font.pixelSize: 14; font.weight: Font.DemiBold
                            }
                            Label {
                                id: pctLabel; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                text: appCard.modelData.muted ? "Выкл" : (appCard.modelData.volume + "%")
                                font.pixelSize: 12; color: theme.dim
                            }
                        }
                        Rectangle {
                            x: 54; y: 36; width: parent.width - 68; height: 12; radius: 6; color: theme.hover
                            Rectangle {
                                width: parent.width * Math.max(0, appCard.modelData.volume) / 100
                                height: parent.height; radius: 6
                                color: appCard.modelData.muted ? theme.dim : theme.secondary
                                Behavior on width { Motion { kind: Motion.Fast } }
                            }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onPressed: mouse => systemBridge.setAppVolume(appCard.modelData.id, Math.round(100 * mouse.x / width))
                                onPositionChanged: mouse => { if (pressed) systemBridge.setAppVolume(appCard.modelData.id, Math.round(100 * mouse.x / width)) }
                            }
                        }
                    }
                }
            }
        }
    }
}
