import QtQuick

Item {
    id: hub
    readonly property var pages: ["dash","music","resources","weather"]
    readonly property var track: services.media
    readonly property var forecast: services.weather
    readonly property var ru: Qt.locale("ru_RU")
    function weatherIcon(code) {
        const c = code || 0
        if (c <= 1) return "sunny"
        if (c === 2) return "partly_cloudy_day"
        if (c <= 48) return "cloud"
        if ((c >= 71 && c <= 77) || (c >= 85 && c <= 86)) return "weather_snowy"
        if (c >= 95) return "thunderstorm"
        return "rainy"
    }
    function weatherDesc(code) {
        const c = code || 0
        if (c === 0) return "Ясно"
        if (c <= 2) return "Переменная облачность"
        if (c === 3) return "Пасмурно"
        if (c <= 48) return "Туман"
        if (c <= 57) return "Морось"
        if (c <= 67) return "Дождь"
        if (c <= 77) return "Снег"
        if (c <= 82) return "Ливень"
        if (c <= 86) return "Снегопад"
        return "Гроза"
    }
    function dayName(iso, idx) {
        if (idx === 0) return "Сегодня"
        const parts = (iso || "").split("-")
        if (parts.length !== 3) return ""
        const d = new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]))
        return ru.toString(d, "ddd")
    }
    function dayShortDate(iso) {
        const parts = (iso || "").split("-")
        if (parts.length !== 3) return ""
        const d = new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]))
        return ru.toString(d, "d MMM").replace(".", "")
    }
    readonly property bool metering: panel.visible && panel.page === "music" && services.state.motion
    onMeteringChanged: services.listen(metering)
    Component.onDestruction: if (metering) services.listen(false)
    property bool showLyrics: false
    readonly property bool lyricsVisible: panel.visible && panel.page === "music" && showLyrics
    onLyricsVisibleChanged: if (lyricsVisible) services.requestLyrics()
    onTrackChanged: if (lyricsVisible) services.requestLyrics()
    property var history: [[],[],[]]
    property var netDownHist: Array(48).fill(0)
    property var netUpHist: Array(48).fill(0)
    property int diskIndex: 0
    function formatRate(bps) {
        const b = Math.max(0, bps || 0)
        if (b >= 1024 * 1024) return (b / (1024 * 1024)).toFixed(1) + " МБ/с"
        if (b >= 1024) return Math.round(b / 1024) + " КБ/с"
        return Math.round(b) + " Б/с"
    }
    function formatBytes(bytes) {
        const b = Math.max(0, bytes || 0)
        if (b >= 1024 * 1024 * 1024) return (b / (1024 * 1024 * 1024)).toFixed(1) + " ГБ"
        if (b >= 1024 * 1024) return Math.round(b / (1024 * 1024)) + " МБ"
        return Math.round(b / 1024) + " КБ"
    }
    Connections {
        target: systemBridge
        function onStatsChanged() {
            const s = systemBridge.stats
            hub.history = [
                hub.history[0].slice(-79).concat([s.cpu || 0]),
                hub.history[1].slice(-79).concat([s.gpu >= 0 ? s.gpu : 0]),
                hub.history[2].slice(-79).concat([s.ram || 0])
            ]
            hub.netDownHist = hub.netDownHist.slice(1).concat([s.netDownBps || 0])
            hub.netUpHist = hub.netUpHist.slice(1).concat([s.netUpBps || 0])
        }
    }
    readonly property int selected: Math.max(0,pages.indexOf(panel.page))
    property real pagePosition: selected
    readonly property bool moving: move.running
    readonly property bool textInputActive: city.activeFocus
    Behavior on pagePosition {
        enabled: panel.visible && panel.topSheet && panel.ready
        Motion { id: move; kind: Motion.Standard; factor: 0.9 }
    }
    function step(delta) {
        const next=Math.max(0,Math.min(pages.length-1,selected+delta))
        if (next!==selected) panel.page=pages[next]
    }
    Shortcut { sequence: "Ctrl+Tab"; enabled: hub.visible; onActivated: hub.step(1) }
    Shortcut { sequence: "Ctrl+Shift+Tab"; enabled: hub.visible; onActivated: hub.step(-1) }
    Item {
        id: tabs
        x: 16; y: 12; width: parent.width-32; height: 60
        readonly property real tabWidth: width/4
        Repeater {
            id: buttons
            model: ["Обзор","Музыка","Ресурсы","Погода"]
            Rectangle {
                id: tab
                required property int index
                required property string modelData
                readonly property bool active: hub.selected===index
                readonly property real lineWidth: caption.implicitWidth+12
                x: tabs.tabWidth*index
                width: tabs.tabWidth; height: 56; radius: 12
                color: Qt.alpha(theme.primary, pointer.pressed ? .2 : pointer.containsMouse ? .10 : 0)
                Behavior on color { ColorAnimation { duration: services.state.motion ? 150 : 0 } }
                Icon {
                    y: 3; anchors.horizontalCenter: parent.horizontalCenter
                    text: ["dashboard","queue_music","speed","cloud"][tab.index]
                    font.pixelSize: 24; color: tab.active ? theme.primary : theme.dim
                }
                Label {
                    id: caption; y: 31; anchors.horizontalCenter: parent.horizontalCenter
                    text: tab.modelData; font.pixelSize: 14; color: tab.active ? theme.primary : theme.dim
                }
                MouseArea {
                    id: pointer; anchors.fill: parent; cursorShape: Qt.PointingHandCursor; hoverEnabled: true
                    onPressed: panel.page=hub.pages[tab.index]
                    onWheel: wheel => hub.step(wheel.angleDelta.y<0 ? 1 : -1)
                }
            }
        }
        Rectangle {
            x: (hub.pagePosition+.5)*tabs.tabWidth-width/2; y: 56
            width: buttons.itemAt(hub.selected)?.lineWidth ?? 64
            Behavior on width { Motion { kind: Motion.Standard; factor: 0.9 } }
            height: 3; radius: 1.5; color: theme.primary
        }
        Rectangle { y: 59; width: parent.width; height: 1; color: Qt.alpha(theme.dim,0.28) }
    }
    Item {
        id: viewport
        y: 76; width: parent.width; height: parent.height-y; clip: true
        readonly property real stride: 980
        // Constant slide stride keeps tab transitions monotonic while the container resizes smoothly on GPU.
        Dashboard {
            x: -hub.pagePosition*viewport.stride+(viewport.width-width)/2
            y: 10; width: 847; height: 414
            visible: hub.pagePosition<1
        }
        Item {
            x: (1-hub.pagePosition)*viewport.stride+(viewport.width-width)/2
            y: 10; width: 930; height: 300
            visible: Math.abs(1-hub.pagePosition)<1
            // Subtle themed background shapes (analog of Caelestia media/BackgroundShapes.qml)
            Rectangle { x: -10; y: -6; width: 170; height: 170; radius: 85; color: Qt.alpha(theme.primary, 0.05) }
            Rectangle { x: 760; y: 150; width: 180; height: 180; radius: 60; rotation: 22; color: Qt.alpha(theme.tertiary, 0.05) }
            Record { x: 18; y: 12; width: 276; height: width; radial: true; samples: services.spectrum }
            Column {
                x: 315; width: 300; anchors.verticalCenter: parent.verticalCenter; spacing: 9
                // Multi-player GSMTC selector pills when >1 player is active
                Row {
                    visible: (hub.track.players || []).length > 1
                    anchors.horizontalCenter: parent.horizontalCenter; spacing: 6
                    Repeater {
                        model: (hub.track.players || []).slice(0, 3)
                        Action {
                            required property var modelData
                            height: 26; caption: modelData.label
                            chosen: hub.track.sessionId === modelData.id; base: theme.card
                            onClicked: services.selectPlayer(modelData.id)
                        }
                    }
                }
                Label {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; color: theme.primary; font.pixelSize: 21
                    text: hub.track.title || (hub.track.error ? "Нет доступа к плееру" : "Нет воспроизведения")
                }
                Label {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; color: theme.dim
                    text: hub.track.album || (hub.track.title ? "Неизвестный альбом" : "Запустите музыку в плеере")
                }
                Label {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; color: theme.secondary
                    visible: !!hub.track.artist; text: hub.track.artist || ""
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter; spacing: 8
                    Repeater {
                        model: ["previous","play","next"]
                        Action {
                            enabled: !!hub.track.title
                            glyph: ["skip_previous",hub.track.playing ? "pause" : "play_arrow","skip_next"][index]
                            width: index===1 ? 66 : 52; height: 54
                            chosen: index===1; base: theme.card
                            onClicked: services.play(modelData)
                        }
                    }
                }
                Rectangle {
                    width: parent.width; height: 9; color: theme.hover; radius: 5
                    Rectangle {
                        width: hub.track.duration > 0 ? Math.max(0,Math.min(1,hub.track.position/hub.track.duration))*parent.width : 0
                        height: 9; radius: 5; color: theme.primary
                        Behavior on width { Motion { kind: Motion.Standard } }
                    }
                }
                Item {
                    width: parent.width; height: 18
                    function clock(seconds) {
                        const t=Math.max(0, seconds||0)
                        return Math.floor(t/60)+":"+String(t%60).padStart(2,"0")
                    }
                    Label { text: parent.clock(hub.track.position); color: theme.dim; font.pixelSize: 13 }
                    Label { anchors.right: parent.right; text: parent.clock(hub.track.duration); color: theme.dim; font.pixelSize: 13 }
                }
            }
            // Right section: toggleable Companion Cat / Synchronized LRCLIB Lyrics
            Item {
                x: 642; y: 6; width: 278; height: 288
                Row {
                    anchors.right: parent.right; spacing: 6
                    Action { height: 30; caption: "Котик"; chosen: !hub.showLyrics; base: theme.card; onClicked: hub.showLyrics = false }
                    Action { height: 30; caption: "Текст"; chosen: hub.showLyrics; base: theme.card; onClicked: hub.showLyrics = true }
                }
                Companion {
                    visible: !hub.showLyrics
                    x: 10; width: 258; height: 135; anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 14
                }
                Rectangle {
                    visible: hub.showLyrics
                    y: 40; width: parent.width; height: parent.height - 42; radius: 22; color: theme.card; clip: true
                    readonly property var lines: services.lyrics.lines || []
                    readonly property int activeLine: {
                        if (!services.lyrics.synced || !lines.length) return -1
                        const pos = hub.track.position || 0
                        let idx = 0
                        for (let i = 0; i < lines.length; ++i)
                            if (lines[i].time <= pos) idx = i
                        return idx
                    }
                    ListView {
                        id: lyricsView
                        anchors.fill: parent; anchors.margins: 12
                        clip: true; spacing: 8
                        model: parent.lines
                        currentIndex: Math.max(0, parent.activeLine)
                        highlightFollowsCurrentItem: true
                        preferredHighlightBegin: height * 0.35
                        preferredHighlightEnd: height * 0.55
                        highlightRangeMode: ListView.ApplyRange
                        delegate: Label {
                            required property int index
                            required property var modelData
                            readonly property bool current: index === lyricsView.parent.activeLine
                            width: lyricsView.width
                            text: modelData.text; wrapMode: Text.Wrap
                            horizontalAlignment: Text.AlignHCenter
                            font.pixelSize: current ? 15 : 13
                            font.weight: current ? Font.DemiBold : Font.Normal
                            color: current ? theme.primary : theme.dim
                            opacity: current ? 1 : 0.65
                        }
                    }
                    Label {
                        visible: parent.lines.length === 0
                        anchors.centerIn: parent; width: parent.width - 28; wrapMode: Text.Wrap
                        horizontalAlignment: Text.AlignHCenter; color: theme.dim; font.pixelSize: 13
                        text: services.lyrics.status || "Запустите трек, чтобы загрузить текст (LRCLIB)"
                    }
                }
            }
        }
        Column {
            x: (2-hub.pagePosition)*viewport.stride+(viewport.width-width)/2
            y: 8; width: 856; spacing: 12; visible: Math.abs(2-hub.pagePosition)<1
            Row {
                spacing: 12
                Repeater {
                    model: ["cpu","gpu","ram"]
                    Rectangle {
                        required property int index
                        required property string modelData
                        readonly property color accent: [theme.primary,theme.secondary,theme.tertiary][index]
                        readonly property int val: index === 1 ? Math.max(0, bar.stats.gpu ?? 0) : (bar.stats[modelData] ?? 0)
                        width: 277; height: 244; radius: 22; color: theme.card
                        Icon {
                            x: 16; y: 12; font.pixelSize: 22; color: parent.accent
                            text: ["memory","desktop_windows","memory_alt"][index]
                        }
                        Label {
                            x: 46; y: 10; width: 214; font.pixelSize: 16; font.weight: Font.DemiBold
                            text: ["Процессор","Видеокарта","Память"][index]
                        }
                        Label {
                            x: 16; y: 35; width: 245; font.pixelSize: 12; color: theme.dim
                            text: index === 0
                                ? ((bar.stats.cpuName || "CPU") + (bar.stats.cpuCores ? " · " + bar.stats.cpuCores + " пот." : ""))
                                : index === 1
                                    ? ((bar.stats.gpuName || "GPU") + (bar.stats.gpuVramGb > 0 ? " · " + bar.stats.gpuVramGb.toFixed(0) + " ГБ" : ""))
                                    : ((bar.stats.ramUsedGb ?? 0).toFixed(1) + " / " + (bar.stats.ramTotalGb ?? 0).toFixed(1) + " ГБ")
                        }
                        UsageRing {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 56; width: 128; height: 128; thickness: 8
                            percent: parent.val; ink: parent.accent
                            caption: index === 1 && (bar.stats.gpu ?? -1) < 0 ? "Н/Д" : (index === 2 ? "Занято" : "Нагрузка")
                        }
                        Rectangle {
                            x: 16; y: 194; width: 245; height: 36; radius: 12; color: theme.hover; clip: true
                            Canvas {
                                anchors.fill: parent
                                property var dataPoints: hub.history[index]
                                property color ink: [theme.primary,theme.secondary,theme.tertiary][index]
                                property int fallbackVal: parent.parent.val
                                onInkChanged: requestPaint()
                                onDataPointsChanged: if(visible) requestPaint()
                                onVisibleChanged: if(visible) requestPaint()
                                onPaint: {
                                    const ctx=getContext("2d")
                                    ctx.reset()
                                    const points=dataPoints.length>1 ? dataPoints : [fallbackVal,fallbackVal]
                                    const padX=8, padY=5, spanX=width-padX*2, spanY=height-padY*2
                                    ctx.beginPath()
                                    for(let i=0;i<points.length;i++){
                                        const x=padX+i*spanX/(points.length-1), y=height-padY-spanY*points[i]/100
                                        if(i) ctx.lineTo(x,y); else ctx.moveTo(x,y)
                                    }
                                    ctx.strokeStyle=ink; ctx.lineWidth=2; ctx.lineJoin="round"; ctx.lineCap="round"
                                    ctx.stroke()
                                    ctx.lineTo(padX+spanX,height); ctx.lineTo(padX,height); ctx.closePath()
                                    ctx.fillStyle=Qt.alpha(ink,0.18); ctx.fill()
                                }
                            }
                        }
                    }
                }
            }
            Row {
                spacing: 12
                // Multi-disk Storage card (matching Caelestia StorageCard.qml)
                Rectangle {
                    id: storageCard
                    readonly property var diskList: bar.stats.disks || []
                    readonly property var curDisk: diskList[Math.min(hub.diskIndex, Math.max(0, diskList.length - 1))] || {
                        root: bar.stats.diskRoot || "C:", usedGb: bar.stats.diskUsedGb || 0, totalGb: bar.stats.diskTotalGb || 0, percent: bar.stats.disk || 0
                    }
                    width: 344; height: 146; radius: 22; color: theme.card
                    UsageRing {
                        x: 18; anchors.verticalCenter: parent.verticalCenter
                        width: 108; height: 108; thickness: 8
                        percent: storageCard.curDisk.percent || 0
                        ink: theme.secondary; caption: storageCard.curDisk.root
                    }
                    Column {
                        x: 142; y: 18; width: parent.width - 156; spacing: 6
                        Row {
                            spacing: 6
                            Icon { text: "hard_disk"; font.pixelSize: 20; color: theme.secondary; anchors.verticalCenter: parent.verticalCenter }
                            Label { text: "Диск " + storageCard.curDisk.root; font.pixelSize: 16; font.weight: Font.DemiBold }
                        }
                        Label {
                            text: (storageCard.curDisk.usedGb || 0).toFixed(1) + " / " + (storageCard.curDisk.totalGb || 0).toFixed(1) + " ГБ"
                            font.pixelSize: 13; color: theme.dim
                        }
                        Row {
                            spacing: 6
                            visible: storageCard.diskList.length > 1
                            Repeater {
                                model: storageCard.diskList.slice(0, 4)
                                Action {
                                    required property int index
                                    required property var modelData
                                    height: 28; caption: modelData.root
                                    chosen: hub.diskIndex === index; base: theme.hover
                                    onClicked: hub.diskIndex = index
                                }
                            }
                        }
                        Label {
                            visible: storageCard.diskList.length <= 1
                            font.pixelSize: 12; color: theme.dim
                            text: "Аптайм: " + Math.floor((bar.stats.uptime || 0)/60) + " ч " + ((bar.stats.uptime || 0)%60) + " мин"
                        }
                    }
                }
                // Live Network throughput card (matching Caelestia NetworkCard.qml)
                Rectangle {
                    width: 500; height: 146; radius: 22; color: theme.card
                    Row {
                        x: 16; y: 12; width: parent.width - 32; spacing: 8
                        Icon { text: "swap_vert"; font.pixelSize: 20; color: theme.primary; anchors.verticalCenter: parent.verticalCenter }
                        Label {
                            width: 185; font.pixelSize: 15; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter
                            text: bar.stats.network ? ("Сеть · " + (bar.stats.networkName || bar.stats.network.toUpperCase())) : "Сеть отключена"
                        }
                        Label {
                            font.pixelSize: 12; color: theme.tertiary; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter
                            text: "↓ " + hub.formatRate(bar.stats.netDownBps)
                        }
                        Label {
                            font.pixelSize: 12; color: theme.secondary; font.weight: Font.DemiBold; anchors.verticalCenter: parent.verticalCenter
                            text: "↑ " + hub.formatRate(bar.stats.netUpBps)
                        }
                    }
                    Rectangle {
                        x: 16; y: 42; width: parent.width - 32; height: 68; radius: 14; color: theme.hover; clip: true
                        Canvas {
                            anchors.fill: parent
                            property var downPts: hub.netDownHist
                            property var upPts: hub.netUpHist
                            property color downCol: theme.tertiary
                            property color upCol: theme.secondary
                            onDownPtsChanged: if (visible) requestPaint()
                            onVisibleChanged: if (visible) requestPaint()
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.reset()
                                const hasLive = downPts.some(v => v > 0) || upPts.some(v => v > 0)
                                const d = hasLive ? downPts : [bar.stats.netDownBps || 0, bar.stats.netDownBps || 0]
                                const u = hasLive ? upPts : [bar.stats.netUpBps || 0, bar.stats.netUpBps || 0]
                                let peak = 10240
                                for (let i = 0; i < d.length; ++i) peak = Math.max(peak, d[i], u[i] || 0)
                                const padX = 8, padY = 6, spanX = width - padX * 2, spanY = height - padY * 2
                                function drawSeries(pts, col, alpha) {
                                    ctx.beginPath()
                                    for (let i = 0; i < pts.length; ++i) {
                                        const x = padX + i * spanX / (pts.length - 1)
                                        const y = height - padY - spanY * Math.min(1, (pts[i] || 0) / peak)
                                        if (i) ctx.lineTo(x, y); else ctx.moveTo(x, y)
                                    }
                                    ctx.strokeStyle = col; ctx.lineWidth = 2; ctx.lineJoin = "round"; ctx.lineCap = "round"
                                    ctx.stroke()
                                    ctx.lineTo(padX + spanX, height); ctx.lineTo(padX, height); ctx.closePath()
                                    ctx.fillStyle = Qt.alpha(col, alpha); ctx.fill()
                                }
                                drawSeries(u, upCol, 0.14)
                                drawSeries(d, downCol, 0.18)
                            }
                        }
                    }
                    Row {
                        x: 18; anchors.bottom: parent.bottom; anchors.bottomMargin: 10; width: parent.width - 36; spacing: 14
                        Label {
                            font.pixelSize: 12; color: theme.dim
                            text: "Сессия: ↓ " + hub.formatBytes(bar.stats.netDownTotal) + "  ↑ " + hub.formatBytes(bar.stats.netUpTotal)
                        }
                        Label {
                            font.pixelSize: 12; color: theme.dim
                            text: bar.stats.battery >= 0
                                ? ("Батарея " + bar.stats.battery + "%" + (bar.stats.charging ? " · заряд" : ""))
                                : ("Питание от сети")
                        }
                    }
                }
            }
        }
        Item {
            visible: hub.pagePosition>2
            x: (3-hub.pagePosition)*viewport.stride+(viewport.width-width)/2
            y: 8; width: 796; height: 398
            Item {
                width: parent.width; height: 46
                Rectangle {
                    width: 416; height: 46; radius: 23; color: theme.card
                    Icon { x: 14; y: 12; text: "location_on"; font.pixelSize: 21 }
                    TextInput {
                        id: city; x: 46; width: 320; anchors.verticalCenter: parent.verticalCenter
                        text: services.state.city; font.pixelSize: 15; color: theme.text; clip: true
                        maximumLength: 80; selectByMouse: true
                        onAccepted: services.forecast(text)
                        Keys.onEscapePressed: panel.dismiss()
                        Label { visible: !city.text; text: "Введите город для прогноза"; color: theme.dim; font.pixelSize: 14 }
                    }
                    Action { x: 372; y: 4; glyph: "close"; hint: "Отключить погоду"; onClicked: { city.clear(); services.forecast("") } }
                }
                Action { x: 424; width: 46; height: 46; glyph: "search"; chosen: true; hint: "Найти"; onClicked: services.forecast(city.text) }
                Row {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; spacing: 20
                    visible: !!hub.forecast.sunrise || !!hub.forecast.sunset
                    Row {
                        spacing: 6
                        Icon { text: "wb_twilight"; color: theme.tertiary; font.pixelSize: 24; anchors.verticalCenter: parent.verticalCenter }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            Label { text: "Восход"; font.pixelSize: 11; color: theme.dim }
                            Label { text: hub.forecast.sunrise || "--:--"; font.pixelSize: 14; font.weight: Font.DemiBold }
                        }
                    }
                    Row {
                        spacing: 6
                        Icon { text: "bedtime"; color: theme.tertiary; font.pixelSize: 24; anchors.verticalCenter: parent.verticalCenter }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            Label { text: "Закат"; font.pixelSize: 11; color: theme.dim }
                            Label { text: hub.forecast.sunset || "--:--"; font.pixelSize: 14; font.weight: Font.DemiBold }
                        }
                    }
                }
            }
            Item {
                y: 56; width: parent.width; height: 336
                visible: hub.forecast.temperature_2m !== undefined
                Rectangle {
                    width: parent.width; height: 108; radius: 28; color: theme.card
                    Row {
                        anchors.centerIn: parent; spacing: 22
                        Icon {
                            anchors.verticalCenter: parent.verticalCenter
                            text: hub.weatherIcon(hub.forecast.weather_code)
                            font.pixelSize: 64; color: theme.secondary
                        }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter; spacing: 2
                            Row {
                                spacing: 14
                                Label {
                                    text: Math.round(hub.forecast.temperature_2m || 0) + "°C"
                                    font.pixelSize: 44; font.weight: Font.DemiBold; color: theme.primary
                                }
                                Column {
                                    anchors.verticalCenter: parent.verticalCenter; spacing: 2
                                    Label { text: hub.forecast.name || ""; font.pixelSize: 17; font.weight: Font.DemiBold }
                                    Label { text: hub.weatherDesc(hub.forecast.weather_code); font.pixelSize: 14; color: theme.dim }
                                }
                            }
                        }
                    }
                }
                Row {
                    y: 118; spacing: 10
                    Repeater {
                        model: [
                            { icon: "water_drop", label: "Влажность", value: (hub.forecast.relative_humidity_2m || 0) + "%", col: theme.secondary },
                            { icon: "thermostat", label: "Ощущается", value: Math.round(hub.forecast.apparent_temperature || 0) + "°C", col: theme.primary },
                            { icon: "air", label: "Ветер", value: Math.round(hub.forecast.wind_speed_10m || 0) + " км/ч", col: theme.tertiary }
                        ]
                        Rectangle {
                            required property var modelData
                            width: 258; height: 60; radius: 18; color: theme.card
                            Row {
                                anchors.centerIn: parent; spacing: 12
                                Icon { text: modelData.icon; color: modelData.col; font.pixelSize: 24; anchors.verticalCenter: parent.verticalCenter }
                                Column {
                                    anchors.verticalCenter: parent.verticalCenter; spacing: 1
                                    Label { text: modelData.label; font.pixelSize: 12; color: theme.dim }
                                    Label { text: modelData.value; font.pixelSize: 15; font.weight: Font.DemiBold }
                                }
                            }
                        }
                    }
                }
                Label {
                    y: 188; x: 6; text: "Прогноз на 7 дней · Open-Meteo"
                    font.pixelSize: 13; font.weight: Font.DemiBold; color: theme.dim
                    visible: (hub.forecast.forecast || []).length > 0
                }
                Row {
                    y: 214; spacing: 8
                    Repeater {
                        model: hub.forecast.forecast || []
                        Rectangle {
                            required property int index
                            required property var modelData
                            width: 107; height: 120; radius: 18; color: theme.card
                            Column {
                                anchors.centerIn: parent; spacing: 5
                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: hub.dayName(modelData.date, index)
                                    font.pixelSize: 13; font.weight: Font.DemiBold; color: theme.primary
                                    font.capitalization: Font.Capitalize
                                }
                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: hub.dayShortDate(modelData.date)
                                    font.pixelSize: 11; color: theme.dim
                                }
                                Icon {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: hub.weatherIcon(modelData.code)
                                    font.pixelSize: 28; color: theme.secondary
                                }
                                Label {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: modelData.min + "° / " + modelData.max + "°"
                                    font.pixelSize: 13; font.weight: Font.DemiBold; color: theme.tertiary
                                }
                            }
                        }
                    }
                }
            }
            Rectangle {
                y: 56; width: parent.width; height: 336; radius: 28; color: theme.card
                visible: hub.forecast.temperature_2m === undefined
                Column {
                    anchors.centerIn: parent; spacing: 12
                    Icon { anchors.horizontalCenter: parent.horizontalCenter; text: "partly_cloudy_day"; font.pixelSize: 56; color: theme.secondary }
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: hub.forecast.status || "Укажите город для прогноза"
                        font.pixelSize: 19
                    }
                    Label {
                        anchors.horizontalCenter: parent.horizontalCenter; color: theme.dim; font.pixelSize: 13
                        text: "Open-Meteo / GeoNames · прогноз на 7 дней · обновление каждые 30 мин"
                    }
                }
            }
        }
    }
}
