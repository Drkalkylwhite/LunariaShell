import QtQuick
import QtQuick.Window

Window {
    id: bar
    property bool secondary: false
    readonly property int originX: screen.virtualX
    readonly property int originY: screen.virtualY
    readonly property int rightEdge: originX + screen.width
    visible: !secondary
    width: 52
    height: systemBridge.preview ? 820 : Screen.desktopAvailableHeight
    x: 0
    y: 0
    color: theme.bg
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
    onClosing: if (!secondary) Qt.quit()
    QtObject {
        id: theme
        component PaletteMotion: ColorAnimation {
            duration:services.state.motion ? 240 : 0
            easing.type:Easing.InOutCubic
        }
        property color bg: services.state.bg
        Behavior on bg { PaletteMotion {} }
        property color card: services.state.card
        Behavior on card { PaletteMotion {} }
        property color hover: services.state.hover
        Behavior on hover { PaletteMotion {} }
        property color primary: services.state.primary
        Behavior on primary { PaletteMotion {} }
        property color secondary: services.state.secondary
        Behavior on secondary { PaletteMotion {} }
        property color tertiary: services.state.tertiary
        Behavior on tertiary { PaletteMotion {} }
        property color text: services.state.text
        Behavior on text { PaletteMotion {} }
        property color dim: services.state.dim
        Behavior on dim { PaletteMotion {} }
        property color danger: services.state.danger
        Behavior on danger { PaletteMotion {} }
    }
    property bool fullscreen: false
    property bool locked: false
    property int lastBattery: systemBridge.stats.battery ?? -1
    property int lastVolume: systemBridge.stats.volume ?? -1
    property string lastNetwork: systemBridge.stats.network || ""
    property var events: []
    property bool unread: false
    property int serial: 0
    property bool awaitTray: false
    readonly property var pinnedKeys: services.state.pins || []
    readonly property var pinned: pinnedKeys.map(k=>trayBridge.items.findIndex(i=>i.key===k)).filter(i=>i>=0)
    function shortcutName(index) {
        return " ("+(systemBridge.bindings[index]?.label || "")+")"
    }
    function togglePin(key) {
        services.option("pins", pinnedKeys.includes(key) ? pinnedKeys.filter(k=>k!==key) : pinnedKeys.concat([key]).slice(-3))
    }
    function movePin(key,step) {
        const keys=Array.from(pinnedKeys), i=keys.indexOf(key)
        if (i<0 || i+step<0 || i+step>=keys.length) return
        keys.splice(i,1)
        keys.splice(i+step,0,key)
        services.option("pins",keys)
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
    DesktopClock { id: desktopClock }
    CaptureOverlay { id: captureOverlay }
    LockScreen { id: lockScreen }
    Connections {
        target: services
        function onNotice(text) { bar.addEvent(text) }
    }
    Connections {
        target: captureBridge
        function onNotice(text) { bar.addEvent(text) }
    }
    property date now: new Date()
    readonly property var stats: systemBridge.stats
    readonly property string speaker: stats.volume < 0 || stats.muted || !stats.volume ? "volume_off" : stats.volume > 49 ? "volume_up" : "volume_down"
    readonly property string net: stats.network || "wifi_off"
    Timer { interval: 1000; repeat: true; running: true; onTriggered: bar.now = new Date() }

    function showPage(name) {
        if (locked) return
        const pages=["settings","wifi","bluetooth","keys","monitors","system"]
        if (pages.indexOf(name)>0) {
            nexus.select(pages.indexOf(name))
            if (panel.visible && panel.page==="settings") return
            name="settings"
        } else if (name==="settings") nexus.select(0)
        if (name === "capture") { panel.hide(); captureBridge.begin(); return }
        if (panel.visible && panel.page === name && !closing.running && !panel.hoveredOpen) {
            panel.dismiss()
            return
        }
        const promote = panel.visible && panel.hoveredOpen && panel.page === name && !closing.running
        closing.stop()
        panel.hoveredOpen = false
        awaitTray = false
        if (promote) {
            systemBridge.focusPanel(panel)
            panel.requestActivate()
            return
        }
        if (name==="notifications") { unread=false; inbox.refresh() }
        if (name === "session") sessionMenu.pending = ""
        if (panel.visible && panel.topSheet && hub.pages.includes(name)) { panel.page=name; return }
        if (panel.visible) panel.hide()
        body.progress=0
        panel.page = name
        panel.show()
        panel.raise()
        systemBridge.focusPanel(panel)
        panel.requestActivate()
        sheet.restart()
        if (name === "apps") launcher.reset()
    }
    function openByHover(name) {
        if (locked || closing.running || (panel.visible && (!panel.hoveredOpen || panel.page === name))) return
        if (panel.visible) panel.hide()
        awaitTray = false
        panel.hoveredOpen = true
        if (name === "session") sessionMenu.pending = ""
        body.progress = 0
        panel.page = name
        panel.show()
        panel.raise()
        sheet.restart()
    }
    Connections {
        target: systemBridge
        function onNotice(text) { bar.addEvent(text) }
        function onToggle(page) {
            if (page==="capture" ? !bar.secondary : systemBridge.preview || systemBridge.ownsPointer(bar))
                bar.showPage(page)
        }
        function onFullscreen(handle,active) {
            if (handle===systemBridge.windowId(bar)) bar.fullscreen = active
        }
        function onStatsChanged() {
            const v = systemBridge.stats.volume
            if (bar.lastVolume >= 0 && v !== bar.lastVolume && services.state.osd && !panel.visible)
                edges.osd("volume")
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
        function onBrightnessChanged() {
            if (services.state.osd && !panel.visible) edges.osd("brightness")
        }
    }

    Action {
        id: logo
        anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 10 }
        hint: "Приложения" + bar.shortcutName(0)
        onClicked: bar.showPage("apps")
        Image { anchors.centerIn: parent; source: "../assets/logo.svg"; sourceSize: Qt.size(29,29) }
    }
    Workspaces {
        id: slots
        anchors { top: logo.bottom; topMargin: 10; horizontalCenter: parent.horizontalCenter }
    }
    Item {
        anchors { top: slots.bottom; bottom: lower.top; left: parent.left; right: parent.right }
        clip: true
        Item {
            id: verticalTitle
            height: Math.max(0,Math.min(parent.height-22,caption.implicitWidth+30))
            width: parent.width; anchors.centerIn: parent
            visible: height>38
            Behavior on height { Motion {} }
            Icon {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "desktop_windows"; font.pixelSize: 18; color: theme.primary
            }
            Label {
                id: caption
                y: (parent.height+28-height)/2
                x: (parent.width-width)/2
                rotation: 90
                color: titleHit.containsMouse ? theme.tertiary : theme.primary
                width: Math.max(0,parent.height-28)
                horizontalAlignment: Text.AlignHCenter
                text: systemBridge.title
                onTextChanged: if(visible && services.state.motion) reveal.restart()
                Motion { id: reveal; target: caption; property: "opacity"; from: 0; to: 1; kind: Motion.Effect }
            }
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
        Action { glyph: "dock_to_bottom"; hint: "Dock" + bar.shortcutName(4); visible: bar.height > 636 && services.state.dock; onClicked: bar.showPage("dock") }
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
            glyph: bar.unread ? "notifications_active" : "notifications"; hint: "Уведомления" + bar.shortcutName(1)
            onClicked: bar.showPage("notifications")
            Rectangle { x: 27; y: 5; width: 7; height: 7; radius: 4; color: theme.tertiary; visible: bar.unread }
        }
        Action {
            height: 86; hint: "Обзор" + bar.shortcutName(2)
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
                    height: 30; hint: "Раскладка клавиатуры"
                    onClicked: services.shortcut("layout")
                    Label {
                        anchors.centerIn: parent
                        text: bar.stats.layout || "RU"
                        font.pixelSize: 12; font.weight: Font.DemiBold
                        color: bar.stats.capsLock ? theme.danger : theme.primary
                    }
                    Rectangle {
                        visible: !!bar.stats.capsLock
                        x: 27; y: 4; width: 6; height: 6; radius: 3; color: theme.danger
                    }
                }
                Action {
                    glyph: bar.speaker; hint: "Звук и микшер"; height: 34
                    onClicked: bar.showPage("audio")
                    onScrolled: delta => systemBridge.volume(bar.stats.volume + (delta > 0 ? 2 : -2))
                }
                Action {
                    visible: !!bar.stats.micAvailable; height: 30
                    glyph: bar.stats.micMuted ? "mic_off" : "mic"
                    ink: bar.stats.micMuted ? theme.danger : theme.secondary
                    hint: (bar.stats.micMuted ? "Включить" : "Отключить") + " микрофон" + bar.shortcutName(7)
                    onClicked: systemBridge.toggleMic()
                }
                Action { height: 34; glyph: bar.net; hint: "Сеть и утилиты"; ink: theme.secondary; onClicked: bar.showPage("utilities") }
                Action { visible: bar.stats.battery >= 0; height: 34; glyph: "battery_full"; hint: "Батарея"; onClicked: systemBridge.settings("batterysaver") }
            }
        }
        Action { glyph: "power_settings_new"; hint: "Сеанс" + bar.shortcutName(3); ink: theme.danger; onClicked: bar.showPage("session") }
    }

    Window {
        id: panel
        // Keep drawers independent of the appbar's native fullscreen Z-order changes.
        transientParent: null
        screen: bar.screen
        readonly property bool preferences: page==="settings"
        // Track the actual visible page, including transient overlaps during tests.
        readonly property int visiblePages: [hub, controls, sessionMenu, utilitiesView, dockView, launcher, audioView,
                                             windowsView, notificationView, trayView, nexus].filter(item=>item.visible).length
        objectName: "panel"
        readonly property bool ready: !sheet.running && body.progress === 1
        readonly property bool opened: ready && (!preferences || !nexus.moving) && (!topSheet || (!hub.moving && !wide.running && !tall.running))
        property string page: ""
        property bool hoveredOpen: false
        property int resizeSteps: 0
        property bool outsidePressed: false
        readonly property bool canSwitchEdge: hoveredOpen && opened && !outsidePressed &&
            !(topSheet && hub.textInputActive) && !(page === "session" && !!sessionMenu.pending)
        function trackPointer(pos, pressed, newPress) {
            if (!visible || closing.running) return
            const px = pos.x - panel.x, py = pos.y - panel.y
            const outside = px < 0 || px >= panel.width || py < 0 || py >= panel.height
            if (newPress) outsidePressed = outside && ready && !preferences
            if (!pressed && outsidePressed) {
                outsidePressed = false
                if (outside) dismiss()
            }
        }
        onVisibleChanged: {
            outsidePressed = false
            if (!visible) hoveredOpen = false
        }
        readonly property bool topSheet: ["dash","music","weather","resources"].includes(page)
        readonly property bool rightSide: page==="notifications" || page==="session" || page==="utilities"
        property real hubWidth: [879,1000,896,840][hub.selected]
        property real hubHeight: [518,408,496,496][hub.selected]
        onHubWidthChanged: if (topSheet && visible && ready) resizeSteps++
        Behavior on hubWidth { enabled: panel.ready && panel.visible && panel.topSheet; Motion { id: wide; kind: Motion.Standard; factor: 0.9 } }
        Behavior on hubHeight { enabled: panel.ready && panel.visible && panel.topSheet; Motion { id: tall; kind: Motion.Standard; factor: 0.9 } }
        readonly property bool centered: preferences || topSheet || ["apps","dock"].includes(page)
        readonly property int topMaxWidth: Math.min(bar.screen.width - bar.width, 1000 + 40)
        readonly property int topMaxHeight: Math.min(bar.height, 518)
        readonly property int contentWidth: page === "session" ? sessionMenu.pending ? 380 : 112 : page === "utilities" ? 360 : rightSide ? 430 : page==="tray" ? 420 : topSheet ? Math.round(hubWidth) : page === "apps" ? 632 :
            page === "dock" ? Math.min(bar.screen.width-100, 202+Math.min(10,systemBridge.windows.length)*54) :
            page === "windows" || page === "controls" || page === "style" ? 420 : 360
        // Keep the OS window geometry constant while topSheet tabs animate on GPU to avoid DWM swapchain jitter.
        width: preferences ? Math.min(bar.screen.width-bar.width-16, Math.round(height*16/9),1180) : topSheet ? topMaxWidth : Math.min(bar.screen.width - bar.width, contentWidth + (centered ? 40 : 20))
        height: preferences ? Math.min(bar.height-18,Math.max(520,Math.round(bar.height*0.70))) : topSheet ? topMaxHeight : Math.min(bar.height, page==="session" ? sessionMenu.pending ? 208 : 620 : page === "utilities" ? utilitiesView.panelHeight : rightSide ? bar.height : page==="tray" ? 540 : page === "dock" ? 84 : page === "style" ? 629 : page === "controls" ? 566 : page === "apps" ? launcher.panelHeight : page === "windows" ? 530 : audioView.panelHeight)
        Behavior on height { enabled: (panel.page==="apps" || panel.page==="audio") && panel.ready && panel.visible; Motion {} }
        x: rightSide ? bar.rightEdge-width : centered ? bar.originX + Math.round((bar.screen.width - width + bar.width) / 2) : bar.x + bar.width
        y: bar.y + (page==="notifications" || topSheet ? 0 : preferences || page === "windows" || page==="session" ? Math.round((bar.height-height)/2) : bar.height-height)
        readonly property rect captureRect: topSheet
            ? Qt.rect(Math.max(0, Math.floor(body.x - 20)), 0, Math.min(width, Math.ceil(body.width + 40)), Math.min(height, Math.ceil(body.height)))
            : Qt.rect(0, 0, width, height)
        color: "transparent"
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
        function dismiss() {
            if (!visible || closing.running) return
            sheet.stop()
            closing.restart()
        }
        Shortcut { enabled: !panel.preferences || nexus.recording<0; sequences: ["Escape"]; onActivated: panel.dismiss() }
        Motion { id: sheet; target: body; property: "progress"; kind: Motion.Standard; factor: 0.78; from: 0; to: 1 }
        Motion {
            id: closing; target: body; property: "progress"; kind: Motion.Exit; to: 0
            onFinished: panel.hide()
        }
        // Dismiss when clicking transparent margins outside the animated sheet.
        MouseArea {
            anchors.fill: parent
            onPressed: mouse => {
                if (mouse.x < body.x || mouse.x > body.x + body.width || mouse.y < body.y || mouse.y > body.y + body.height)
                    panel.dismiss()
                else
                    mouse.accepted = false
            }
        }
        Rectangle {
            id: body
            property real progress: 1
            color: theme.bg
            opacity: Math.min(1,progress*1.35)
            readonly property real offset: Math.max(0,1-progress)
            transform: Scale {
                origin.x: panel.centered ? body.width/2 : panel.rightSide ? body.width : 0
                origin.y: panel.centered ? panel.topSheet ? 0 : body.height : body.height/2
                xScale: panel.centered ? 1-0.05*body.offset : 1
                yScale: panel.centered ? 1 : 1-0.05*body.offset
            }
            width: panel.preferences ? panel.width : panel.topSheet ? Math.min(panel.width - 40, panel.hubWidth) : panel.width - (panel.centered ? 40 : 20)
            height: panel.topSheet ? Math.min(panel.height, panel.hubHeight) : panel.height - (panel.centered ? 0 : 40)
            x: panel.preferences ? 0 : panel.topSheet ? (panel.width - width) / 2 : panel.rightSide ? 20 + width*offset : panel.centered ? 20 : -width*offset
            y: panel.preferences ? 18*offset : panel.centered ? (panel.topSheet ? -1 : 1)*height*offset : 20
            radius: 26
            Rectangle {
                color: theme.bg
                visible: !panel.preferences
                width: panel.centered ? parent.width : 32
                height: panel.centered ? 32 : parent.height
                x: panel.rightSide ? parent.width-width : 0
                y: !panel.topSheet ? parent.height - height : 0
            }
            // Inverted corners at the junction with the screen edge.
            Repeater {
                model: panel.preferences ? 0 : 2
                Canvas {
                    width: 20; height: 20
                    x: panel.centered ? (index ? body.width : -20) : panel.rightSide ? body.width-width : 0
                    y: panel.preferences ? 18*offset : panel.centered ? (!panel.topSheet ? body.height-20 : 0) : (index ? body.height : -20)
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
                id: hub
                width: panel.hubWidth; height: panel.hubHeight
                anchors.horizontalCenter: parent.horizontalCenter
                transformOrigin: Item.Top
                scale: Math.min(1,parent.width/width,parent.height/height)
                visible: panel.topSheet
            }
            Nexus { id: nexus; anchors.fill: parent; visible: panel.preferences }
            Controls { id: controls; anchors.fill: parent; visible: panel.page === "controls" || panel.page === "style" }
            Session { id: sessionMenu; anchors.fill: parent; visible: panel.page === "session" }
            Utilities { id: utilitiesView; anchors.fill: parent; visible: panel.page === "utilities" }
            Dock { id: dockView; anchors.fill: parent; visible: panel.page === "dock" }
            Launcher { id: launcher; anchors.fill: parent; visible: panel.page === "apps" }
            AudioPanel { id: audioView; anchors.fill: parent; visible: panel.page === "audio" }
            WindowsPanel { id: windowsView; anchors.fill: parent; visible: panel.page === "windows" }
            Notifications { id: notificationView; anchors.fill: parent; visible: panel.page === "notifications" }
            TrayPanel { id: trayView; anchors.fill: parent; visible: panel.page === "tray" }
        }
    }
}
