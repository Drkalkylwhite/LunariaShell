import QtQuick
import QtQuick.Window

Window {
    id: bar
    visible: true
    width: 52
    height: systemBridge.preview ? 820 : Screen.desktopAvailableHeight
    x: 0
    y: 0
    color: theme.bg
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
    onClosing: Qt.quit()
    QtObject {
        id: theme
        readonly property color bg: services.state.bg
        readonly property color card: services.state.card
        readonly property color hover: services.state.hover
        readonly property color primary: services.state.primary
        readonly property color secondary: services.state.secondary
        readonly property color tertiary: services.state.tertiary
        readonly property color text: services.state.text
        readonly property color dim: services.state.dim
        readonly property color danger: services.state.danger
    }
    property bool fullscreen: false
    property int lastBattery: -1
    property int lastVolume: -1
    property string lastNetwork: ""
    property var events: []
    property bool unread: false
    property int serial: 0
    property bool awaitTray: false
    property var pinnedKeys: []
    readonly property var pinned: pinnedKeys.map(k=>trayBridge.items.findIndex(i=>i.key===k)).filter(i=>i>=0)
    function togglePin(key) {
        if(pinnedKeys.includes(key)) pinnedKeys=pinnedKeys.filter(k=>k!==key)
        else pinnedKeys=pinnedKeys.concat([key]).slice(-3)
    }
    function addEvent(message) {
        const now = new Date()
        events = [{time: Qt.formatTime(now,"HH:mm"), message: message, app: "Caelestia", title: message, detail: "", stamp: now.getTime(), key: "local"+(++serial), system: false}].concat(events).slice(0,100)
        if (!panel.visible || panel.page !== "notifications") {
            unread = true
            if (services.state.banners && !panel.visible && !fullscreen) edges.announce(message)
        }
    }
    function openTray() {
        if (trayBridge.busy) return
        if (systemBridge.preview) { showPage("tray"); return }
        panel.hide()
        awaitTray = true
        trayBridge.refresh(true)
    }
    Connections {
        target: trayBridge
        function onReady() {
            if (bar.awaitTray) { bar.awaitTray=false; bar.showPage("tray") }
        }
        function onFailed() { bar.addEvent("Значок изменился. Обновите список трея") }
    }
    Connections {
        target: inbox
        function onReceived() { if (!panel.visible || panel.page!=="notifications") bar.unread=true }
    }
    Connections {
        target: taskbar
        function onFailed(reason) { bar.addEvent(reason) }
    }
    Edges { id: edges }
    Connections {
        target: services
        function onNotice(text) { bar.addEvent(text) }
    }
    property date now: new Date()
    readonly property var stats: systemBridge.stats
    readonly property string speaker: stats.volume < 0 || stats.muted || !stats.volume ? "volume_off" : stats.volume > 49 ? "volume_up" : "volume_down"
    readonly property string net: stats.network || "wifi_off"
    Timer { interval: 1000; repeat: true; running: true; onTriggered: bar.now = new Date() }

    function showPage(name) {
        if (panel.visible && panel.page === name && !closing.running) { panel.dismiss(); return }
        closing.stop()
        awaitTray = false
        if (name==="notifications") { unread=false; inbox.refresh() }
        if (name === "session") sessionMenu.pending = ""
        panel.page = name
        panel.show()
        panel.raise()
        panel.requestActivate()
        body.progress=0
        sheet.restart()
        if (name === "apps") launcher.reset()
    }
    Connections {
        target: systemBridge
        function onToggle(page) { bar.showPage(page) }
        function onDismiss() { panel.hide() }
        function onFullscreen(active) { bar.fullscreen = active }
        function onStatsChanged() {
            const v = systemBridge.stats.volume
            if (bar.lastVolume >= 0 && v !== bar.lastVolume && services.state.osd && !panel.visible)
                edges.osd()
            bar.lastVolume = v
            const battery = systemBridge.stats.battery
            if (bar.lastBattery > 20 && battery >= 0 && battery <= 20)
                bar.addEvent("Низкий заряд · " + battery + "%")
            bar.lastBattery = battery
            const net = systemBridge.stats.network
            if (net !== bar.lastNetwork) {
                bar.addEvent(net ? "Активный адаптер · " + net.toUpperCase() : "Сетевой адаптер отключён")
                bar.lastNetwork = net
            }
        }
    }

    Action {
        id: logo
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 10 }
        hint: "Приложения"
        onClicked: bar.showPage("apps")
        Image { anchors.centerIn: parent; source: "../assets/logo.svg"; sourceSize: Qt.size(29,29) }
    }
    Rectangle {
        id: slots
        anchors { top: logo.bottom; topMargin: 10; horizontalCenter: parent.horizontalCenter }
        width: 36
        property int pitch: bar.height < 630 ? 26 : 34
        height: pitch * 5 + 6
        radius: 18
        color: theme.card
        Rectangle {
            visible: services.state.current >= 0 && services.state.current < 5
            x: (parent.width-width)/2
            y: 4 + slots.pitch * services.state.current
            width: slots.pitch-2; height: width; radius: width/2
            color: theme.primary
            Behavior on y { NumberAnimation { duration: services.state.motion ? 270 : 0; easing.type: Easing.OutCubic } }
        }
        Column {
            anchors.centerIn: parent
            Repeater {
                model: 5
                Item {
                    required property int index
                    width: 36; height: slots.pitch
                    property bool used: index < services.state.count
                    Icon {
                        anchors.centerIn: parent
                        text: index === services.state.count ? "add" : ["circle","change_history","square","pentagon","hexagon"][index]
                        font.pixelSize: parent.used || index === services.state.count ? 16 : 6
                        color: services.state.current === index ? theme.bg : mouse.containsMouse ? theme.tertiary : parent.used ? theme.primary : theme.dim
                    }
                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: index <= services.state.count ? services.workspace(index) : services.shortcut("tasks")
                        onWheel: wheel => {
                            const n = services.state.count
                            services.workspace((services.state.current + (wheel.angleDelta.y > 0 ? -1 : 1) + n) % n)
                        }
                    }
                }
            }
        }
    }
    Item {
        anchors { top: slots.bottom; bottom: lower.top; left: parent.left; right: parent.right }
        clip: true
        Label {
            anchors.centerIn: parent
            rotation: 90
            color: titleHit.containsMouse ? theme.tertiary : theme.primary
            width: Math.max(0, parent.height - 28)
            horizontalAlignment: Text.AlignHCenter
            text: systemBridge.title
        }
        MouseArea {
            id: titleHit
            anchors.fill: parent; hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: bar.showPage("windows")
        }
    }
    Column {
        id: lower
        anchors { bottom: parent.bottom; bottomMargin: 10; horizontalCenter: parent.horizontalCenter }
        spacing: bar.height > 620 ? 10 : 2
        Action { glyph: "dock_to_bottom"; hint: "Dock"; visible: bar.height > 636 && services.state.dock; onClicked: bar.showPage("dock") }
        Action { glyph: "music_note"; visible: bar.height > 670; hint: "Музыка"; ink: theme.secondary; onClicked: bar.showPage("music") }
        Rectangle {
            visible: height > 0
            width: 38; radius: 19; color: theme.card; clip: true
            height: bar.pinned.length && bar.height>730 ? 8 + Math.min(bar.pinned.length,bar.height>840?3:1)*32 : 0
            Behavior on height { NumberAnimation { duration: services.state.motion ? 290 : 0; easing.type: Easing.OutCubic } }
            Column {
                x: 3; y: 4
                Repeater {
                    model: bar.pinned
                    Item {
                        width: 32; height: 32
                        readonly property var info: trayBridge.items[modelData]
                        Image {
                            anchors.centerIn: parent; width: 22; height: 22
                            source: parent.info ? parent.info.image : ""
                            scale: pinMouse.containsMouse ? 1.16 : 1
                            Behavior on scale { NumberAnimation { duration: 125 } }
                        }
                        Icon { anchors.centerIn: parent; visible: !parent.info || !parent.info.image; text: "apps" }
                        MouseArea {
                            id: pinMouse; anchors.fill: parent; hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            cursorShape: Qt.PointingHandCursor
                            onClicked: mouse => { panel.hide(); trayBridge.activate(modelData,mouse.button===Qt.RightButton) }
                        }
                    }
                }
            }
        }
        Action {
            hint: "Системный трей"; glyph: trayBridge.busy ? "hourglass_top" : "expand_less"
            base: theme.card; visible: bar.height>580
            onClicked: bar.openTray()
        }
        Action {
            glyph: bar.unread ? "notifications_active" : "notifications"; hint: "Уведомления"
            onClicked: bar.showPage("notifications")
            Rectangle { x: 27; y: 5; width: 7; height: 7; radius: 4; color: theme.tertiary; visible: bar.unread }
        }
        Action {
            height: 86; hint: "Обзор"
            onClicked: bar.showPage("dash")
            Column {
                anchors.centerIn: parent
                Icon { text: "calendar_month"; color: theme.tertiary; anchors.horizontalCenter: parent.horizontalCenter }
                Repeater {
                    model: ["HH","mm"]
                    Label {
                        text: Qt.formatTime(bar.now, modelData); color: theme.tertiary
                        font.pixelSize: 18; font.weight: Font.DemiBold
                        anchors.horizontalCenter: parent.horizontalCenter
                    }
                }
            }
        }
        Rectangle {
            width: 38; height: status.height + 8; color: theme.card; radius: 19
            Column {
                id: status
                anchors.centerIn: parent
                Action {
                    glyph: bar.speaker; hint: "Звук"; height: 34
                    onClicked: bar.showPage("audio")
                    onScrolled: delta => systemBridge.volume(bar.stats.volume + (delta > 0 ? 2 : -2))
                }
                Action { height: 34; glyph: bar.net; hint: "Сеть"; ink: theme.secondary; onClicked: bar.showPage("controls") }
                Action { visible: bar.stats.battery >= 0; height: 34; glyph: "battery_full"; hint: "Батарея"; onClicked: systemBridge.settings("batterysaver") }
            }
        }
        Action { glyph: "power_settings_new"; hint: "Сеанс"; ink: theme.danger; onClicked: bar.showPage("session") }
    }

    Window {
        id: panel
        objectName: "panel"
        readonly property bool opened: !sheet.running && body.progress === 1
        property string page: ""
        readonly property bool pointerOver: hover.hovered
        HoverHandler {
            id: hover
            onHoveredChanged: if (!hovered && panel.page === "dock" && !systemBridge.preview) autoHide.restart()
        }
        Timer { id: autoHide; interval: 450; onTriggered: if (!hover.hovered && panel.page === "dock") panel.dismiss() }
        readonly property bool topSheet: ["dash","music","weather","resources"].includes(page)
        readonly property bool rightSide: page==="notifications"
        readonly property bool centered: topSheet || ["apps","dock","session"].includes(page)
        readonly property int contentWidth: rightSide ? 436 : page==="tray" ? 420 : topSheet ? 930 : page === "apps" ? 540 : page === "session" ? 536 :
            page === "dock" ? Math.min(Screen.width-100, 202+Math.min(10,systemBridge.windows.length)*54) :
            page === "windows" || page === "controls" || page === "style" ? 420 : 340
        width: Math.min(Screen.width - bar.width, contentWidth + 40)
        height: Math.min(bar.height, rightSide ? bar.height : page==="tray" ? 540 : topSheet ? 484 : page === "dock" ? 84 : page === "session" ? 174 : page === "style" ? 550 : page === "controls" ? 510 : page === "apps" ? 412 : page === "windows" ? 530 : 166)
        x: rightSide ? Screen.width-width : centered ? Math.round((Screen.width - width + bar.width) / 2) : bar.x + bar.width
        y: bar.y + (rightSide || topSheet ? 0 : page === "windows" ? Math.round((bar.height-height)/2) : bar.height-height)
        color: "transparent"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
        function dismiss() {
            if (!visible || closing.running) return
            sheet.stop()
            closing.restart()
        }
        onActiveChanged: if (!active && !systemBridge.preview) dismiss()
        Shortcut { sequences: ["Escape"]; onActivated: panel.dismiss() }
        NumberAnimation {
            id: sheet; target: body; property: "progress"
            from: 0; to: 1; duration: services.state.motion ? 385 : 0
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.2,0,0,1,1,1]
        }
        NumberAnimation {
            id: closing; target: body; property: "progress"
            to: 0; duration: services.state.motion ? 190 : 0
            easing.type: Easing.InCubic
            onFinished: panel.hide()
        }
        Rectangle {
            id: body
            property real progress: 1
            color: theme.bg
            opacity: Math.min(1,progress*3)
            width: panel.width - (panel.centered ? 40 : 20)
            height: panel.height - (panel.centered ? 0 : 40)
            x: panel.rightSide ? 20 + width*(1-progress) : panel.centered ? 20 : -width*(1-progress)
            y: panel.centered ? (panel.topSheet ? -1 : 1)*height*(1-progress) : 20
            radius: 30
            Rectangle {
                color: theme.bg
                width: panel.centered ? parent.width : 32
                height: panel.centered ? 32 : parent.height
                x: panel.rightSide ? parent.width-width : 0
                y: !panel.topSheet ? parent.height - height : 0
            }
            // Inverted corners at the junction with the screen edge.
            Repeater {
                model: 2
                Canvas {
                    width: 20; height: 20
                    x: panel.centered ? (index ? body.width : -20) : panel.rightSide ? body.width-width : 0
                    y: panel.centered ? (!panel.topSheet ? body.height-20 : 0) : (index ? body.height : -20)
                    transform: Scale {
                        origin.x: 10; origin.y: 10
                        xScale: panel.rightSide || (panel.centered && !index) ? -1 : 1
                        yScale: panel.centered ? (!panel.topSheet ? -1 : 1) : index ? 1 : -1
                    }
                    property color ink: theme.bg
                    onInkChanged: requestPaint()
                    onPaint: {
                        let ctx = getContext("2d")
                        ctx.reset(); ctx.fillStyle = ink
                        ctx.beginPath(); ctx.moveTo(0,0); ctx.lineTo(20,0)
                        ctx.quadraticCurveTo(0,0,0,20); ctx.closePath(); ctx.fill()
                    }
                }
            }
            Hub {
                width: 930; height: 484
                anchors.horizontalCenter: parent.horizontalCenter
                transformOrigin: Item.Top
                scale: Math.min(1,parent.width/930,parent.height/484)
                visible: panel.topSheet
            }
            Controls { anchors.fill: parent; visible: panel.page === "controls" || panel.page === "style" }
            Session { id: sessionMenu; anchors.fill: parent; visible: panel.page === "session" }
            Dock { anchors.fill: parent; visible: panel.page === "dock" }
            Launcher { id: launcher; anchors.fill: parent; visible: panel.page === "apps" }
            Column {
                visible: panel.page === "audio"
                anchors.centerIn: parent; spacing: 10
                Row {
                    spacing: 8
                    Action { glyph: bar.speaker; hint: "Отключить звук"; onClicked: systemBridge.mute() }
                    Label { width: 190; height: 38; text: bar.stats.volume < 0 ? "Нет устройства" : "Громкость   " + bar.stats.volume + " %" }
                    Action { glyph: "tune"; hint: "Параметры звука"; onClicked: systemBridge.settings("sound") }
                }
                Rectangle {
                    width: 282; height: 22; radius: 11; color: theme.hover
                    Rectangle { width: parent.width * Math.max(0,bar.stats.volume)/100; height: parent.height; radius: 11; color: theme.primary }
                    MouseArea {
                        anchors.fill: parent
                        onPressed: mouse => systemBridge.volume(Math.round(100*mouse.x/width))
                        onPositionChanged: mouse => { if (pressed) systemBridge.volume(Math.round(100*mouse.x/width)) }
                    }
                }
            }
            WindowsPanel { anchors.fill: parent; visible: panel.page === "windows" }
            Notifications { anchors.fill: parent; visible: panel.rightSide }
            TrayPanel { anchors.fill: parent; visible: panel.page === "tray" }
        }
    }
}
