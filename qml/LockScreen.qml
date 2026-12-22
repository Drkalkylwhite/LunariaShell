import QtQuick
import QtQuick.Window

Window {
    id: lockWin
    objectName: "lockScreen"
    readonly property var ru: Qt.locale("ru_RU")
    readonly property bool opened: visible && content.opacity === 1
    property string errorText: ""
    visible: systemBridge.preview && bar.locked
    screen: bar.screen
    x: screen.virtualX; y: screen.virtualY
    // Rebuild covers on hotplug, including screens to the left of the primary.
    Instantiator {
        model: lockWin.visible ? Qt.application.screens : []
        delegate: Window {
            required property var modelData
            screen: modelData
            transientParent: null
            visible: !systemBridge.preview && modelData !== lockWin.screen && lockWin.visible
            x: modelData.virtualX; y: modelData.virtualY
            width: modelData.width; height: modelData.height
            color: theme.bg
            flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
            Column {
                anchors.centerIn: parent; spacing: 12
                Icon { anchors.horizontalCenter: parent.horizontalCenter; text: "bedtime"; color: theme.tertiary; font.pixelSize: 44 }
                Label { text: Qt.formatTime(bar.now, "HH:mm"); font.pixelSize: 80; color: theme.primary }
            }
            MouseArea { anchors.fill: parent; onClicked: lockWin.requestActivate() }
        }
    }
    width: systemBridge.preview ? 1280 : Screen.width
    height: systemBridge.preview ? 720 : Screen.height
    color: theme.bg
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint

    onClosing: close => { if (bar.locked && !systemBridge.preview) close.accepted = false }
    onActiveChanged: {
        if (!active && bar.locked && !systemBridge.preview && Qt.application.state === Qt.ApplicationActive) {
            raise()
            systemBridge.focusPanel(lockWin)
            requestActivate()
        }
    }
    onVisibleChanged: {
        if (visible) {
            errorText = ""
            secretInput.clear()
            raise()
            if (!systemBridge.preview) systemBridge.focusPanel(lockWin)
            requestActivate()
            secretInput.forceActiveFocus()
        }
    }

    Shortcut { sequence: "Return"; enabled: !systemBridge.hasPin; onActivated: lockWin.tryUnlock() }
    Shortcut { sequence: "Enter"; enabled: !systemBridge.hasPin; onActivated: lockWin.tryUnlock() }
    function tryUnlock() {
        if (systemBridge.verifyUnlock(secretInput.text)) {
            errorText = ""
            secretInput.clear()
            bar.locked = false
        } else {
            errorText = "Неверный PIN заставки"
            secretInput.clear()
            shakeAnim.restart()
        }
    }

    // Wallpaper backdrop with smooth dark theme scrim
    Image {
        anchors.fill: parent
        source: systemBridge.preview ? "" : (services.state.wallpaperUrl || "")
        fillMode: Image.PreserveAspectCrop
        asynchronous: true; smooth: true
        opacity: status === Image.Ready ? 0.24 : 0
    }
    Rectangle {
        anchors.fill: parent
        color: Qt.alpha(theme.bg, 0.78)
    }

    // 3-Column Caelestia Lockscreen Layout (analog of modules/lock/Content.qml & Center.qml)
    Item {
        id: content
        width: Math.max(1080, lockWin.width - 84)
        height: Math.max(578, lockWin.height - 84)
        anchors.centerIn: parent
        scale: Math.min(1, (lockWin.width-32)/width, (lockWin.height-32)/height)
        opacity: lockWin.visible ? 1 : 0
        Behavior on opacity { Motion { kind: Motion.Effect } }
        readonly property real colW: Math.max(260, (width - 390 - 56) / 2)

        // Left Column: Weather + System Fetch + Media
        Column {
            x: 0; y: 0; width: parent.colW; height: parent.height; spacing: 14

            Rectangle {
                width: parent.width; height: 124; radius: 28; color: theme.card
                Row {
                    anchors.centerIn: parent; spacing: 18
                    Icon {
                        anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 52; color: theme.secondary
                        text: services.weather.temperature_2m === undefined ? "partly_cloudy_day"
                            : (services.weather.weather_code <= 1 ? "sunny" : services.weather.weather_code === 2 ? "partly_cloudy_day"
                            : services.weather.weather_code <= 48 ? "cloud" : "rainy")
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter; spacing: 3
                        Label {
                            text: services.weather.temperature_2m === undefined ? "Погода" : Math.round(services.weather.temperature_2m) + "°C"
                            font.pixelSize: 32; font.weight: Font.DemiBold; color: theme.primary
                        }
                        Label {
                            text: services.weather.name?.split(",")[0] || "Город не задан"
                            font.pixelSize: 14; color: theme.dim
                        }
                    }
                }
            }

            Rectangle {
                width: parent.width; height: 136; radius: 24; color: theme.card
                Column {
                    x: 20; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 40; spacing: 8
                    Row { spacing: 10; Icon { text: "person"; font.pixelSize: 18; color: theme.secondary } Label { text: services.state.user; font.weight: Font.DemiBold } }
                    Row { spacing: 10; Icon { text: "desktop_windows"; font.pixelSize: 18; color: theme.primary } Label { text: "Windows 11 · " + (bar.stats.cpuName || "CPU"); width: parent.parent.width - 32 } }
                    Row { spacing: 10; Icon { text: "schedule"; font.pixelSize: 18; color: theme.tertiary } Label { text: "Аптайм: " + Math.floor((bar.stats.uptime || 0)/60) + " ч " + ((bar.stats.uptime || 0)%60) + " мин" } }
                }
            }

            Rectangle {
                width: parent.width; height: Math.max(180, parent.height - 288); radius: 28; color: theme.card
                Column {
                    anchors.centerIn: parent; width: parent.width - 36; spacing: 10
                    Record { anchors.horizontalCenter: parent.horizontalCenter; width: 120; height: 120 }
                    Label {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: 16; font.weight: Font.DemiBold; color: theme.primary
                        text: services.media.title || "Нет воспроизведения"
                    }
                    Label {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter
                        font.pixelSize: 13; color: theme.dim
                        text: services.media.artist || "Медиаплеер"
                    }
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter; spacing: 8
                        Repeater {
                            model: ["previous", "play", "next"]
                            Action {
                                enabled: !!services.media.title; chosen: index === 1
                                width: index === 1 ? 64 : 44; height: 40; base: theme.hover
                                glyph: ["skip_previous", services.media.playing ? "pause" : "play_arrow", "skip_next"][index]
                                onClicked: services.play(modelData)
                            }
                        }
                    }
                }
            }
        }

        // Center Column: Huge Clock + Date + ProfilePic + Unlock Input
        Column {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            width: 370; spacing: 18

            Row {
                anchors.horizontalCenter: parent.horizontalCenter; spacing: 6
                Label { text: Qt.formatTime(bar.now, "HH"); font.pixelSize: 84; font.weight: Font.Bold; color: theme.primary }
                Label { text: ":"; font.pixelSize: 78; color: theme.tertiary; y: -6 }
                Label { text: Qt.formatTime(bar.now, "mm"); font.pixelSize: 84; font.weight: Font.Bold; color: theme.secondary }
            }

            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: (lockWin.ru.toString(bar.now, "dddd") + " • " + lockWin.ru.toString(bar.now, "d MMM")).toUpperCase()
                font.pixelSize: 16; font.weight: Font.DemiBold; font.letterSpacing: 2; color: theme.text
            }

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 124; height: 124; radius: 62; color: theme.card
                border.width: 2; border.color: Qt.alpha(theme.primary, 0.45)
                Image {
                    id: lockAvatar; anchors.fill: parent; anchors.margins: 4
                    source: services.state.avatar || ""; smooth: true; visible: status === Image.Ready
                }
                Image {
                    anchors.centerIn: parent; visible: !lockAvatar.visible
                    source: "../assets/logo.svg"; sourceSize: Qt.size(84, 84)
                }
            }

            Rectangle {
                id: inputPill
                anchors.horizontalCenter: parent.horizontalCenter
                width: 330; height: 54; radius: 27; color: theme.card
                border.width: 1.5; border.color: lockWin.errorText ? theme.danger : Qt.alpha(theme.primary, 0.5)
                SequentialAnimation {
                    id: shakeAnim
                    NumberAnimation { target: inputPill; property: "anchors.horizontalCenterOffset"; to: -10; duration: 45 }
                    NumberAnimation { target: inputPill; property: "anchors.horizontalCenterOffset"; to: 10; duration: 45 }
                    NumberAnimation { target: inputPill; property: "anchors.horizontalCenterOffset"; to: -6; duration: 45 }
                    NumberAnimation { target: inputPill; property: "anchors.horizontalCenterOffset"; to: 0; duration: 45 }
                }
                Icon { x: 18; anchors.verticalCenter: parent.verticalCenter; text: "lock"; color: theme.primary }
                TextInput {
                    id: secretInput
                    readOnly: !systemBridge.hasPin
                    x: 52; width: parent.width - 104; anchors.verticalCenter: parent.verticalCenter
                    echoMode: TextInput.Password; color: theme.text; font.pixelSize: 17; clip: true
                    onAccepted: lockWin.tryUnlock()
                    Label {
                        visible: !secretInput.text && !secretInput.preeditText
                        anchors.verticalCenter: parent.verticalCenter; color: theme.dim; font.pixelSize: 14
                        text: systemBridge.hasPin ? "PIN заставки LunariaShell" : "Нажмите Enter, чтобы вернуться"
                    }
                }
                Action {
                    x: parent.width - 46; anchors.verticalCenter: parent.verticalCenter
                    glyph: "arrow_forward"; chosen: true; hint: "Разблокировать"
                    onClicked: lockWin.tryUnlock()
                }
            }

            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 340; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                font.pixelSize: 13
                color: lockWin.errorText ? theme.danger : theme.dim
                text: lockWin.errorText || "Заставка LunariaShell · Windows не заблокирована"
            }

            Row {
                anchors.horizontalCenter: parent.horizontalCenter; spacing: 10
                Action {
                    caption: "Системная блокировка (Win+L)"; glyph: "shield_lock"; base: theme.card
                    onClicked: if (systemBridge.lock()) bar.locked = false
                }
            }
        }

        // Right Column: Resources + Recent Notifications
        Column {
            anchors.right: parent.right; y: 0; width: parent.colW; height: parent.height; spacing: 14

            Rectangle {
                width: parent.width; height: 158; radius: 28; color: theme.card
                Row {
                    anchors.centerIn: parent; spacing: 18
                    Repeater {
                        model: [
                            { k: "cpu", g: "memory", col: theme.primary, label: "CPU" },
                            { k: "ram", g: "memory_alt", col: theme.tertiary, label: "RAM" },
                            { k: "disk", g: "hard_disk", col: theme.secondary, label: "Диск" }
                        ]
                        Column {
                            required property var modelData
                            spacing: 6
                            UsageRing {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 82; height: 82; thickness: 6
                                percent: bar.stats[modelData.k] || 0
                                ink: modelData.col; glyph: modelData.g
                            }
                            Label {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: modelData.label + " " + (bar.stats[modelData.k] || 0) + "%"
                                font.pixelSize: 12; color: theme.dim
                            }
                        }
                    }
                }
            }

            Rectangle {
                width: parent.width; height: Math.max(200, parent.height - 172); radius: 28; color: theme.card; clip: true
                readonly property var items: Array.from(inbox.items).concat(bar.events).slice(0, 6)
                Column {
                    x: 20; y: 18; width: parent.width - 40; spacing: 10
                    Label {
                        text: parent.parent.items.length ? ("Уведомления · " + parent.parent.items.length) : "Уведомления"
                        font.pixelSize: 17; font.weight: Font.DemiBold; color: theme.primary
                    }
                    Repeater {
                        model: parent.parent.items
                        Rectangle {
                            required property var modelData
                            width: parent.width; height: 52; radius: 16; color: theme.hover
                            Icon { x: 12; anchors.verticalCenter: parent.verticalCenter; text: modelData.system ? "notifications" : "auto_awesome"; font.pixelSize: 18; color: theme.tertiary }
                            Column {
                                x: 40; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 52; spacing: 1
                                Label { width: parent.width; text: modelData.title || modelData.message || ""; font.pixelSize: 13; font.weight: Font.DemiBold }
                                Label { visible: !!modelData.detail; width: parent.width; text: modelData.detail || ""; font.pixelSize: 12; color: theme.dim }
                            }
                        }
                    }
                }
                Label {
                    visible: parent.items.length === 0
                    anchors.centerIn: parent; text: "Новых уведомлений нет"; color: theme.dim
                }
            }
        }
    }
}
