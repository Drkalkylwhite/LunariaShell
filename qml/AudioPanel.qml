import QtQuick

Item {
    id: root
    readonly property var apps: systemBridge.audioApps
    readonly property var devices: systemBridge.audioDevices
    readonly property var inputs: systemBridge.audioInputs
    objectName: "audioPanel"
    property bool expanded: false
    property bool inputExpanded: false
    property bool outputError: false
    property bool inputError: false
    readonly property int listHeight: Math.min(136, devices.length * 46)
    readonly property int inputListHeight: Math.min(136, inputs.length * 46)
    readonly property int deviceHeight: (devices.length > 0 ? 50 + (expanded ? listHeight + 10 : 0) : 0) +
                                        (inputs.length > 0 ? 50 + (inputExpanded ? inputListHeight + 10 : 0) : 0)
    readonly property int panelHeight: apps.length > 0 ? Math.min(640, 210 + deviceHeight + apps.length * 66) : (180 + deviceHeight)
    onVisibleChanged: {
        expanded = false
        inputExpanded = false
        outputError = false
        inputError = false
        if (visible) systemBridge.refreshAudio()
    }
    Timer {
        interval: 2000; repeat: true; running: root.visible && (root.expanded || root.inputExpanded)
        onTriggered: systemBridge.refreshAudio()
    }
    function chooseOutput(id) {
        outputError = !systemBridge.selectOutput(id)
        if (!outputError) expanded = false
    }
    function chooseInput(id) {
        inputError = !systemBridge.selectInput(id)
        if (!inputError) inputExpanded = false
    }

    Column {
        x: 20; y: 18; width: parent.width - 40; spacing: 10

        // Master volume header
        Row {
            width: parent.width; spacing: 8
            Action { glyph: bar.speaker; hint: "Отключить звук"; base: theme.card; onClicked: systemBridge.mute() }
            Label {
                width: parent.width - 138; height: 38
                font.pixelSize: 17; font.weight: Font.DemiBold
                text: bar.stats.volume < 0 ? "Нет аудиоустройства" : "Громкость · " + bar.stats.volume + "%"
            }
            Action {
                enabled: !!bar.stats.micAvailable
                glyph: !enabled ? "mic_none" : bar.stats.micMuted ? "mic_off" : "mic"
                hint: !enabled ? "Микрофон недоступен" : (bar.stats.micMuted ? "Включить" : "Отключить") + " микрофон" + bar.shortcutName(7)
                ink: bar.stats.micMuted ? theme.danger : theme.secondary
                base: theme.card; onClicked: systemBridge.toggleMic()
            }
            Action { glyph: "tune"; hint: "Параметры звука"; base: theme.card; onClicked: { panel.hide(); systemBridge.settings("sound") } }
        }

        // Master volume slider
        Rectangle {
            width: parent.width; height: 22; radius: 11; color: theme.hover
            Rectangle {
                width: parent.width * Math.max(0, bar.stats.volume) / 100
                height: parent.height; radius: 11; color: bar.stats.muted ? theme.dim : theme.primary
                Behavior on width { Motion { kind: Motion.Fast } }
            }
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onPressed: mouse => systemBridge.volume(Math.round(100 * mouse.x / width))
                onPositionChanged: mouse => { if (pressed) systemBridge.volume(Math.round(100 * mouse.x / width)) }
            }
        }

        // Active output device selector
        Rectangle {
            visible: root.devices.length > 0
            width: parent.width; height: 40; radius: 16; color: theme.card
            Icon { x: 12; anchors.verticalCenter: parent.verticalCenter; text: "headphones"; font.pixelSize: 18; color: theme.tertiary }
            Label {
                x: 40; width: parent.width - 86; anchors.verticalCenter: parent.verticalCenter
                font.pixelSize: 13; color: theme.text
                text: {
                    if (root.outputError) return "Ошибка · откройте параметры звука"
                    const active = root.devices.find(d => d.active)
                    return active ? active.name : "Устройство вывода"
                }
            }
            Icon {
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                text: "expand_more"; color: theme.dim; rotation: root.expanded ? 180 : 0
                Behavior on rotation { Motion { kind: Motion.Fast } }
            }
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: { systemBridge.refreshAudio(); root.outputError = false; root.expanded = !root.expanded; if (root.expanded) root.inputExpanded = false }
            }
        }

        ListView {
            width: parent.width
            height: root.expanded && root.devices.length ? root.listHeight : 0
            visible: height > 0
            clip: true; boundsBehavior: Flickable.StopAtBounds
            model: root.devices
            Behavior on height { Motion { kind: Motion.Standard; factor: 0.6 } }
            delegate: Item {
                id: output
                required property var modelData
                width: ListView.view.width; height: 46
                Rectangle {
                    width: parent.width; height: 42; radius: 16
                    color: output.modelData.active ? theme.primary : pick.containsMouse ? theme.hover : theme.card
                    Icon {
                        x: 12; anchors.verticalCenter: parent.verticalCenter
                        text: output.modelData.active ? "check_circle" : "speaker"
                        color: output.modelData.active ? theme.bg : theme.secondary
                    }
                    Label {
                        x: 44; width: parent.width - 58; anchors.verticalCenter: parent.verticalCenter
                        text: output.modelData.name; font.pixelSize: 13
                        color: output.modelData.active ? theme.bg : theme.text
                    }
                    MouseArea {
                        id: pick; anchors.fill: parent; cursorShape: Qt.PointingHandCursor; hoverEnabled: true
                        onClicked: root.chooseOutput(output.modelData.id)
                    }
                }
            }
        }

        // Active microphone (input) device selector + mic gain slider
        Rectangle {
            visible: root.inputs.length > 0
            width: parent.width; height: 40; radius: 16; color: theme.card
            Icon { x: 12; anchors.verticalCenter: parent.verticalCenter; text: bar.stats.micMuted ? "mic_off" : "mic"; font.pixelSize: 18; color: bar.stats.micMuted ? theme.danger : theme.secondary }
            Label {
                x: 40; width: parent.width - 86; anchors.verticalCenter: parent.verticalCenter
                font.pixelSize: 13; color: theme.text
                text: {
                    if (root.inputError) return "Ошибка · откройте параметры звука"
                    const active = root.inputs.find(d => d.active)
                    return active ? active.name : "Микрофон"
                }
            }
            Icon {
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                text: "expand_more"; color: theme.dim; rotation: root.inputExpanded ? 180 : 0
                Behavior on rotation { Motion { kind: Motion.Fast } }
            }
            MouseArea {
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                onClicked: { systemBridge.refreshAudio(); root.inputError = false; root.inputExpanded = !root.inputExpanded; if (root.inputExpanded) root.expanded = false }
            }
        }

        ListView {
            width: parent.width
            height: root.inputExpanded && root.inputs.length ? root.inputListHeight : 0
            visible: height > 0
            clip: true; boundsBehavior: Flickable.StopAtBounds
            model: root.inputs
            Behavior on height { Motion { kind: Motion.Standard; factor: 0.6 } }
            delegate: Item {
                id: inp
                required property var modelData
                width: ListView.view.width; height: 46
                Rectangle {
                    width: parent.width; height: 42; radius: 16
                    color: inp.modelData.active ? theme.secondary : pickIn.containsMouse ? theme.hover : theme.card
                    Icon {
                        x: 12; anchors.verticalCenter: parent.verticalCenter
                        text: inp.modelData.active ? "check_circle" : "mic"
                        color: inp.modelData.active ? theme.bg : theme.secondary
                    }
                    Label {
                        x: 44; width: parent.width - 58; anchors.verticalCenter: parent.verticalCenter
                        text: inp.modelData.name; font.pixelSize: 13
                        color: inp.modelData.active ? theme.bg : theme.text
                    }
                    MouseArea {
                        id: pickIn; anchors.fill: parent; cursorShape: Qt.PointingHandCursor; hoverEnabled: true
                        onClicked: root.chooseInput(inp.modelData.id)
                    }
                }
            }
        }

        // Per-app WASAPI mixer section
        Item {
            width: parent.width; height: 22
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
            height: Math.max(0, root.height - 18 - y - 14)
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
                        width: appCol.width; height: 58; radius: 18; color: theme.card
                        Action {
                            x: 10; anchors.verticalCenter: parent.verticalCenter
                            width: 34; height: 34; base: theme.hover
                            glyph: appCard.modelData.muted || appCard.modelData.volume === 0 ? "volume_off" : "volume_up"
                            ink: appCard.modelData.muted ? theme.dim : theme.secondary
                            onClicked: systemBridge.toggleAppMute(appCard.modelData.id)
                        }
                        Item {
                            x: 54; y: 8; width: parent.width - 68; height: 20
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
                            x: 54; y: 34; width: parent.width - 68; height: 12; radius: 6; color: theme.hover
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
