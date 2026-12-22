import QtQuick
import QtQuick.Window

Window {
    id: bar
    property bool secondary: false
    readonly property string barPos: services.state.barPosition || "left"
    readonly property bool horizontalBar: barPos === "top" || barPos === "bottom"
    readonly property int originX: screen.virtualX
    readonly property int originY: screen.virtualY
    readonly property int rightEdge: originX + screen.width
    visible: !secondary
    width: horizontalBar ? (systemBridge.preview ? 1280 : Screen.desktopAvailableWidth) : 52
    height: horizontalBar ? 52 : (systemBridge.preview ? 820 : Screen.desktopAvailableHeight)
    x: 0
    y: 0
    color: theme.bg
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
    onClosing: if (!secondary) Qt.quit()

    function syncBackdrop() {
        const mode = services.state.backdrop || "solid"
        const light = !!services.state.light
        systemBridge.applyBackdrop(bar, mode, light)
        systemBridge.applyBackdrop(panel, "solid", light)
    }
    Component.onCompleted: syncBackdrop()

    QtObject {
        id: theme
        component PaletteMotion: ColorAnimation {
            duration: services.state.motion && !services.state.gameMode ? 240 : 0
            easing.type: Easing.InOutCubic
        }
        readonly property bool translucent: (services.state.backdrop || "solid") !== "solid"
        property color bg: translucent ? Qt.alpha(services.state.bg, 0.86) : services.state.bg
        Behavior on bg { PaletteMotion {} }
        property color card: translucent ? Qt.alpha(services.state.card, 0.88) : services.state.card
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
    property var notificationCollapsed: ({})
    property int windowTabMode: 0
    property int serial: 0
    readonly property string dockScreenKey: bar.screen.name || ("screen:"+bar.screen.virtualX+":"+bar.screen.virtualY)
    readonly property bool dockPinned: services.pinnedDockScreen === dockScreenKey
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
            if (services.state.banners && !services.state.gameMode && !panel.visible && !fullscreen) edges.announce(message, "LunariaShell")
        }
    }
    function openTray() {
        const closingTray=panel.visible && panel.page==="tray"
        showPage("tray")
        if (!closingTray && !systemBridge.preview && !trayBridge.busy)
            trayBridge.refresh(true)
    }
    function togglePersistentDock() {
        if (locked) return
        if (panel.visible && panel.page==="dock") panel.hide()
        edges.consumed="dock"
        services.togglePinnedDock(dockScreenKey)
    }
    Connections {
        target: trayBridge
        function onFailed() { bar.addEvent("Значок изменился. Обновите список трея") }
    }
    Connections {
        target: inbox
        function onReceived() { if (!panel.visible || panel.page!=="notifications") bar.unread=true }
        function onToastArrived(app, title, detail) {
            if (services.state.banners && !services.state.gameMode && !panel.visible && !bar.fullscreen)
                edges.announce(detail ? (title + " · " + detail) : title, app)
        }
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
        function onChanged() { bar.syncBackdrop() }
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
        if (locked || (name==="dock" && dockPinned)) return
        const pages=["settings","wifi","bluetooth","keys","monitors","system"]
        const section = pages.indexOf(name)
        if (section >= 0) {
            panel.settingsSection = section
            if (panel.visible && panel.preferences && nexusLoader.item) {
                nexusLoader.item.select(section)
                if (section > 0) return
            }
            name="settings"
        }
        if (name === "capture") { panel.hide(); captureBridge.begin(); return }
        if (panel.visible && panel.page === name && !closing.running && !panel.hoveredOpen) {
            panel.dismiss()
            return
        }
        const promote = panel.visible && panel.hoveredOpen && panel.page === name && !closing.running
        closing.stop()
        panel.hoveredOpen = false
        if (promote) {
            systemBridge.focusPanel(panel)
            panel.requestActivate()
            return
        }
        if (name==="notifications") { unread=false; inbox.refresh() }
        if (name === "session" && sessionLoader.item) sessionLoader.item.pending = ""
        if (panel.visible && panel.topSheet && hub.pages.includes(name)) { panel.page=name; return }
        if (panel.visible) panel.hide()
        body.progress=0
        panel.page = name
        panel.show()
        panel.raise()
        systemBridge.focusPanel(panel)
        panel.requestActivate()
        sheet.restart()
        if (name === "apps" && launcherLoader.item) {
            const item = launcherLoader.item
            item.reset()
            Qt.callLater(() => {
                if (panel.visible && panel.page === "apps" && launcherLoader.item === item) item.reset()
            })
        }
    }
    function openByHover(name) {
        if (locked || services.state.gameMode || (name==="dock" && dockPinned) || closing.running || (panel.visible && (!panel.hoveredOpen || panel.page === name))) return
        if (panel.visible) panel.hide()
        panel.hoveredOpen = true
        if (name === "session" && sessionLoader.item) sessionLoader.item.pending = ""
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
            if (!(page==="capture" ? !bar.secondary : systemBridge.preview || systemBridge.ownsPointer(bar))) return
            if (page==="dock-toggle") bar.togglePersistentDock()
            else bar.showPage(page)
        }
        function onFullscreen(handle,active) {
            if (handle===systemBridge.windowId(bar)) {
                bar.fullscreen = active
                if (!bar.secondary && services.state.autoGameMode && !systemBridge.preview)
                    services.option("gameMode", active)
            }
        }
        function onStatsChanged() {
            const v = systemBridge.stats.volume
            if (bar.lastVolume >= 0 && v !== bar.lastVolume && services.state.osd && !services.state.gameMode && !panel.visible)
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
            if (services.state.osd && !services.state.gameMode && !panel.visible) edges.osd("brightness")
        }
    }

    // Vertical Bar Layout (Left / Right)
    Item {
        anchors.fill: parent
        visible: !bar.horizontalBar

        Action {
            id: logo
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 10 }
            hint: "Приложения" + bar.shortcutName(0)
            onClicked: bar.showPage("apps")
            Image { anchors.centerIn: parent; source: "../assets/logo.svg"; sourceSize: Qt.size(29,29) }
        }
        Workspaces {
            id: slots
            horizontal: false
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
    }

    // Horizontal Bar Layout (Top / Bottom)
    Item {
        anchors.fill: parent
        visible: bar.horizontalBar

        Row {
            anchors { left: parent.left; leftMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 10
            Action {
                hint: "Приложения" + bar.shortcutName(0)
                onClicked: bar.showPage("apps")
                Image { anchors.centerIn: parent; source: "../assets/logo.svg"; sourceSize: Qt.size(28, 28) }
            }
            Workspaces { horizontal: true; anchors.verticalCenter: parent.verticalCenter }
            Action {
                caption: systemBridge.title; glyph: "desktop_windows"; base: theme.card
                width: Math.min(260, Math.max(120, implicitWidth))
                onClicked: bar.showPage("windows")
            }
        }
        Action {
            anchors.centerIn: parent
            caption: Qt.formatTime(bar.now, "HH:mm") + "  ·  " + Qt.formatDate(bar.now, "dd.MM")
            glyph: "calendar_month"; ink: theme.tertiary; base: theme.card
            onClicked: bar.showPage("dash")
        }
        Row {
            anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
            spacing: 6
            Action { glyph: "music_note"; ink: theme.secondary; hint: "Музыка"; onClicked: bar.showPage("music") }
            Action { glyph: trayBridge.busy ? "hourglass_top" : "expand_less"; base: theme.card; hint: "Трей"; onClicked: bar.openTray() }
            Action {
                glyph: bar.unread ? "notifications_active" : "notifications"; hint: "Уведомления"
                onClicked: bar.showPage("notifications")
            }
            Action {
                glyph: bar.speaker; hint: "Звук и микшер"
                onClicked: bar.showPage("audio")
                onScrolled: delta => systemBridge.volume(bar.stats.volume + (delta > 0 ? 2 : -2))
            }
            Action {
                visible: !!bar.stats.micAvailable
                glyph: bar.stats.micMuted ? "mic_off" : "mic"
                ink: bar.stats.micMuted ? theme.danger : theme.secondary
                onClicked: systemBridge.toggleMic()
            }
            Action { glyph: bar.net; ink: theme.secondary; hint: "Сеть и утилиты"; onClicked: bar.showPage("utilities") }
            Action { glyph: "power_settings_new"; ink: theme.danger; hint: "Сеанс"; onClicked: bar.showPage("session") }
        }
    }

    // Win toggles a separate dock window. It does not participate in the
    // transient drawer's outside-click/escape/hover dismissal rules.
    Window {
        id: persistentDock
        objectName: "persistentDock"
        transientParent: null
        screen: bar.screen
        property real progress: bar.dockPinned ? 1 : 0
        Behavior on progress { Motion { kind: Motion.Standard; factor: 0.78 } }
        visible: (bar.dockPinned || progress>0) && !bar.locked && !services.state.gameMode
        flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
        color: "transparent"
        width: Math.min(panel.availW, Math.min(bar.screen.width-100, 202+Math.min(10,systemBridge.windows.length)*54)+40)
        height: 84
        x: edges.widthLeft + Math.round((panel.availW-width)/2)
        y: edges.topBound+panel.availH-height+Math.round((1-progress)*height)
        Rectangle {
            id: persistentBody
            width: parent.width-40; height: parent.height
            anchors.horizontalCenter: parent.horizontalCenter
            color: theme.bg; radius: 28
            opacity: Math.min(1,persistentDock.progress*1.35)
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 32; color: theme.bg }
            Loader {
                anchors.fill: parent
                active: persistentDock.visible
                sourceComponent: Dock { persistent: true }
            }
        }
    }

    Window {
        id: panel
        transientParent: null
        screen: bar.screen
        readonly property bool preferences: page==="settings"
        property int settingsSection: 0
        readonly property int visiblePages: [hub, controlsLoader.item, sessionLoader.item, utilitiesLoader.item,
            dockLoader.item, launcherLoader.item, audioLoader.item, windowsLoader.item,
            notificationLoader.item, trayLoader.item, nexusLoader.item].filter(item => item && item.visible).length
        objectName: "panel"
        readonly property bool ready: !sheet.running && body.progress === 1
        readonly property bool opened: ready && visiblePages === 1 && (!preferences || (nexusLoader.item && !nexusLoader.item.moving)) && (!topSheet || (!hub.moving && !wide.running && !tall.running))
        property string page: ""
        property bool hoveredOpen: false
        property int resizeSteps: 0
        property bool outsidePressed: false
        readonly property bool canSwitchEdge: hoveredOpen && opened && !outsidePressed &&
            !(topSheet && hub.textInputActive) && !(page === "session" && !!sessionLoader.item?.pending)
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
        readonly property int availW: bar.horizontalBar ? bar.screen.width : (bar.screen.width - bar.width)
        readonly property int availH: bar.horizontalBar ? (bar.screen.height - bar.height) : bar.height
        readonly property int topMaxWidth: Math.min(availW, 1000 + 40)
        readonly property int topMaxHeight: Math.min(availH, 518)
        readonly property int contentWidth: page === "session" ? sessionLoader.item?.pending ? 380 : 112 : page === "utilities" ? 360 : rightSide ? 430 : page==="tray" ? 420 : topSheet ? Math.round(hubWidth) : page === "apps" ? 632 :
            page === "dock" ? Math.min(bar.screen.width-100, 202+Math.min(10,systemBridge.windows.length)*54) :
            page === "windows" ? 490 : page === "controls" || page === "style" ? 420 : 372
        width: preferences ? Math.min(availW-16, Math.round(height*16/9),1180) : topSheet ? topMaxWidth : Math.min(availW, contentWidth + (centered ? 40 : 20))
        height: preferences ? Math.min(availH-18,Math.max(520,Math.round(availH*0.70))) : topSheet ? topMaxHeight : Math.min(availH, page==="session" ? sessionLoader.item?.pending ? 208 : 620 : page === "utilities" ? (utilitiesLoader.item?.panelHeight ?? 468) : rightSide ? availH : page==="tray" ? 540 : page === "dock" ? 84 : page === "style" ? 629 : page === "controls" ? 566 : page === "apps" ? (launcherLoader.item?.panelHeight ?? 528) : page === "windows" ? 590 : (audioLoader.item?.panelHeight ?? 180))
        Behavior on height { enabled: (panel.page==="apps" || panel.page==="audio") && panel.ready && panel.visible; Motion {} }
        x: rightSide ? edges.widthRight - width : centered ? edges.widthLeft + Math.round((availW - width) / 2) : (bar.barPos === "right" ? edges.widthRight - width : edges.widthLeft)
        y: edges.topBound + (page==="notifications" || topSheet ? 0 : preferences || page === "windows" || page==="session" ? Math.round((availH-height)/2) : Math.max(0,availH-height-(bar.dockPinned && page==="apps" ? persistentDock.height : 0)))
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
        Shortcut { enabled: !panel.preferences || (nexusLoader.item?.recording ?? -1)<0; sequences: ["Escape"]; onActivated: panel.dismiss() }
        Motion { id: sheet; target: body; property: "progress"; kind: Motion.Standard; factor: 0.78; from: 0; to: 1 }
        Motion {
            id: closing; target: body; property: "progress"; kind: Motion.Exit; to: 0
            onFinished: panel.hide()
        }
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
            radius: 28
            Rectangle {
                color: theme.bg
                visible: !panel.preferences
                width: panel.centered ? parent.width : 32
                height: panel.centered ? 32 : parent.height
                x: panel.rightSide ? parent.width-width : 0
                y: !panel.topSheet ? parent.height - height : 0
            }
            // Inverted circular-arc cutout corners (matching Caelestia border.smoothing: 20px)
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
            // Instantiate only the active transient panel. Merely hiding a QML item leaves
            // its bindings, delegates, data and image resources alive on every monitor.
            component PanelLoader: Loader {
                anchors.fill: parent
                asynchronous: false
            }
            PanelLoader {
                id: nexusLoader
                active: panel.visible && panel.preferences
                sourceComponent: Nexus {}
                onLoaded: item.select(panel.settingsSection)
            }
            PanelLoader { id: controlsLoader; active: panel.visible && (panel.page === "controls" || panel.page === "style"); sourceComponent: Controls {} }
            PanelLoader { id: sessionLoader; active: panel.visible && panel.page === "session"; sourceComponent: Session {} }
            PanelLoader { id: utilitiesLoader; active: panel.visible && panel.page === "utilities"; sourceComponent: Utilities {} }
            PanelLoader { id: dockLoader; active: panel.visible && panel.page === "dock"; sourceComponent: Dock {} }
            PanelLoader { id: launcherLoader; active: panel.visible && panel.page === "apps"; sourceComponent: Launcher {} }
            PanelLoader { id: audioLoader; active: panel.visible && panel.page === "audio"; sourceComponent: AudioPanel {} }
            PanelLoader { id: windowsLoader; active: panel.visible && panel.page === "windows"; sourceComponent: WindowsPanel {} }
            PanelLoader { id: notificationLoader; active: panel.visible && panel.page === "notifications"; sourceComponent: Notifications {} }
            PanelLoader { id: trayLoader; active: panel.visible && panel.page === "tray"; sourceComponent: TrayPanel {} }
        }
    }
}
