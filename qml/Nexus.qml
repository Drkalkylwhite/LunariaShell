import QtQuick

Item {
    id: root
    objectName: "settingsView"
    property int current: 0
    property int recording: -1
    onRecordingChanged:systemBridge.captureShortcut(recording>=0)
    Component.onDestruction: { if(recording>=0) systemBridge.captureShortcut(false); winKeys.cancelCapture() }
    component ScrollMark: Rectangle {
        required property var view
        x:parent.width+8
        y:Math.max(0, view.visibleArea.yPosition*view.height) + view.y
        width:4; radius:2; height:Math.max(24,view.visibleArea.heightRatio*view.height)
        color:theme.primary
        opacity:view.visible && view.contentHeight>view.height ? (view.moving ? 0.9:0.36) : 0
        Behavior on opacity { Motion {kind:Motion.Effect} }
    }
    Connections {
        target:systemBridge
        function onShortcutConflict() {
            if(root.recording>=0) {
                root.recording=-1
                root.message="Это сочетание уже назначено в LunariaShell"
            }
        }
    }
    Connections {
        target:winKeys
        function onCaptureResult(text) { root.message=text }
    }
    component SwitchBox: Rectangle {
        id:sw
        property bool checked:false
        signal flipped()
        width:50; height:28; radius:14; color:checked ? theme.primary : theme.hover
        Rectangle {
            x:sw.checked ? 25:5; y:sw.checked?3:6
            width:sw.checked?22:16; height:width; radius:width/2
            color:sw.checked?theme.bg:theme.dim
            Behavior on x { Motion { kind:Motion.Standard; factor:0.55 } }
            Behavior on width { Motion { kind:Motion.Fast } }
        }
        MouseArea { anchors.fill:parent; cursorShape:Qt.PointingHandCursor; onClicked:sw.flipped() }
    }
    property string message: ""
    readonly property var titles: ["Оформление", "Wi-Fi", "Bluetooth", "Горячие клавиши", "Мониторы", "Система"]
    readonly property var symbols: ["palette","wifi","bluetooth","keyboard","desktop_windows","tune"]
    readonly property bool moving: slide.running || fade.running
    readonly property int navWidth: Math.min(280,Math.round(width*0.29))
    function select(i) {
        recording=-1
        winKeys.cancelCapture()
        message=""
        search.clear()
        const previous=current
        current=i
        if (i===1 || i===2) wireless.scan()
        slide.from=previous<i ? 32:-32
        slide.restart()
        fade.restart()
    }
    onVisibleChanged: if (!visible) { recording=-1; winKeys.cancelCapture(); message=""; search.clear() }

    Rectangle {
        x:16; y:18; width:root.navWidth-28; height:48; radius:24; color:theme.card
        Icon { x:14; anchors.verticalCenter:parent.verticalCenter; text:"search"; color:theme.dim }
        TextInput {
            id:search
            x:46; width:parent.width-58; anchors.verticalCenter:parent.verticalCenter
            color:theme.text; font.pixelSize:15; clip:true; selectionColor:theme.primary
            Label { visible:!search.text; text:"Найти раздел"; color:theme.dim }
            onAccepted: {
                const i=root.titles.findIndex(t=>t.toLowerCase().includes(text.toLowerCase()))
                if(i>=0) root.select(i)
            }
        }
    }
    Column {
        x:14; y:86; width:root.navWidth-26; spacing:6
        Repeater {
            model:root.titles
            Rectangle {
                id:nav
                required property int index
                required property string modelData
                readonly property bool chosen: root.current===index
                width:parent.width; height:48; radius:chosen ? 25 : 16
                visible:modelData.toLowerCase().includes(search.text.toLowerCase())
                color:chosen ? theme.primary : hit.containsMouse?theme.hover:"transparent"
                Behavior on color { ColorAnimation { duration:services.state.motion?180:0 } }
                Behavior on radius { Motion {kind:Motion.Fast} }
                Icon {
                    x:16; anchors.verticalCenter:parent.verticalCenter
                    text:root.symbols[nav.index]; color:nav.chosen?theme.bg:theme.secondary
                }
                Label {
                    x:50; width:parent.width-55; anchors.verticalCenter:parent.verticalCenter
                    text:nav.modelData; color:nav.chosen?theme.bg:theme.text
                    font.weight:nav.chosen ? Font.DemiBold : Font.Medium
                }
                MouseArea { id:hit; anchors.fill:parent; hoverEnabled:true; cursorShape:Qt.PointingHandCursor; onClicked:root.select(nav.index) }
            }
        }
    }
    Row {
        x:24; y:root.height-52; spacing:10
        Image { source:"../assets/logo.svg"; sourceSize:Qt.size(28,28) }
        Label { height:28; text:"Lunaria  0.7.0"; font.pixelSize:14; color:theme.dim }
    }
    Rectangle {
        x:root.navWidth; y:12; width:parent.width-x-12; height:parent.height-24; radius:26
        color:theme.card; clip:true
        Label {
            x:26; y:19; text:root.titles[root.current]; font.pixelSize:26; font.weight:Font.DemiBold
        }
        Action { anchors.right:parent.right; anchors.rightMargin:16; y:16; glyph:"close"; base:theme.bg; hint:"Закрыть"; onClicked:panel.dismiss() }
        Item {
            id:page
            x:24; y:78; width:parent.width-48; height:parent.height-y-18
            transform: Translate { id:shift }
            Motion { id:slide; target:shift; property:"x"; to:0; kind:Motion.Standard; factor:0.72 }
            Motion { id:fade; target:page; property:"opacity"; from:0; to:1; kind:Motion.Effect }
            Wireless { id:wireless; anchors.fill:parent; visible:root.current===1 || root.current===2; bt:root.current===2 }
            ScrollMark {view:optionsScroll}
            Flickable {
                id:optionsScroll
                visible:root.current===0 || root.current===5
                anchors.fill:parent; clip:true; contentHeight:options.implicitHeight; boundsBehavior:Flickable.StopAtBounds
                onVisibleChanged:contentY=0
                Column {
                    id:options; width:parent.width; spacing:7
                    // Palette preview & selector
                    Rectangle {
                        visible:root.current===0; width:parent.width; height:126; color:theme.bg; radius:26
                        Row {
                            x:22; anchors.verticalCenter:parent.verticalCenter; spacing:20
                            Rectangle {
                                width:66; height:86; radius:26; color:theme.hover
                                Column {
                                    anchors.centerIn:parent
                                    Repeater { model:["HH","mm"]
                                        Label { text:Qt.formatTime(bar.now,modelData); font.pixelSize:26; font.weight:Font.Bold; color:index?theme.tertiary:theme.primary }
                                    }
                                }
                            }
                            Column {
                                spacing:14; anchors.verticalCenter:parent.verticalCenter
                                Label { text:"Палитра  ·  "+(services.state.scheme === "custom" ? "Пользовательская" : (services.schemes.find(s=>s.id===services.state.scheme)?.name||"")); font.pixelSize:17 }
                                Row {
                                    spacing:10
                                    Repeater {
                                        model:services.schemes
                                        Rectangle {
                                            id:swatch
                                            required property var modelData
                                            width:32; height:32; radius:16; color:modelData.swatch
                                            scale:pick.containsMouse ? 1.14 : 1
                                            Behavior on scale { Motion { kind:Motion.Fast } }
                                            Icon { anchors.centerIn:parent; text:services.state.scheme===swatch.modelData.id?"check":swatch.modelData.id==="dynamic"?"auto_awesome":""; color:"#202328" }
                                            MouseArea { id:pick; anchors.fill:parent; cursorShape:Qt.PointingHandCursor; hoverEnabled:true; onClicked:services.setScheme(swatch.modelData.id) }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    // Bar Position selector (left / right / top / bottom)
                    Rectangle {
                        visible: root.current === 0
                        width: parent.width; height: 56; radius: 18; color: theme.bg
                        Icon { x: 18; anchors.verticalCenter: parent.verticalCenter; text: "dock_to_left"; color: theme.secondary }
                        Label { x: 56; anchors.verticalCenter: parent.verticalCenter; text: "Расположение панели" }
                        Row {
                            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 6
                            Repeater {
                                model: [
                                    { id: "left", label: "Слева" },
                                    { id: "right", label: "Справа" },
                                    { id: "top", label: "Сверху" },
                                    { id: "bottom", label: "Снизу" }
                                ]
                                Action {
                                    required property var modelData
                                    height: 34; caption: modelData.label; base: theme.hover
                                    chosen: (services.state.barPosition || "left") === modelData.id
                                    onClicked: services.option("barPosition", modelData.id)
                                }
                            }
                        }
                    }
                    // Material Backdrop selector (Solid / Acrylic / Mica)
                    Rectangle {
                        visible: root.current === 0
                        width: parent.width; height: 56; radius: 18; color: theme.bg
                        Icon { x: 18; anchors.verticalCenter: parent.verticalCenter; text: "blur_on"; color: theme.tertiary }
                        Label { x: 56; anchors.verticalCenter: parent.verticalCenter; text: "Материал фона (Windows 11)" }
                        Row {
                            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 6
                            Repeater {
                                model: [
                                    { id: "solid", label: "Сплошной" },
                                    { id: "acrylic", label: "Acrylic" },
                                    { id: "mica", label: "Mica" }
                                ]
                                Action {
                                    required property var modelData
                                    height: 34; caption: modelData.label; base: theme.hover
                                    chosen: (services.state.backdrop || "solid") === modelData.id
                                    onClicked: services.option("backdrop", modelData.id)
                                }
                            }
                        }
                    }
                    Repeater {
                        model: root.current===0 ? [
                            ["light","Светлая тема","light_mode"],["dynamic","Цвета из обоев","wallpaper"],
                            ["frame","Рамка экрана","rounded_corner"],["dock","Панель Dock","dock_to_bottom"],
                            ["desktopClock","Часы на рабочем столе","schedule"],["motion","Анимации","animation"]
                        ] : [
                            ["startup","Запускать при входе в Windows","power_settings_new"],
                            ["hideTaskbar","Скрыть панель задач Windows","desktop_windows"],
                            ["gameMode","Игровой режим (снижение нагрузки CPU/GPU)","sports_esports"],
                            ["autoGameMode","Автоматический игровой режим в полноэкранных приложениях","fullscreen"],
                            ["clipboardHistory","История буфера обмена в лаунчере","content_paste"],
                            ["clipboardPersist","Сохранять буфер обмена на диск между запусками","save"],
                            ["osd","Индикаторы громкости и яркости","volume_up"],
                            ["banners","Баннеры уведомлений","notifications"],
                            ["traySort","Сортировать трей по алфавиту","sort_by_alpha"]
                        ]
                        Rectangle {
                            id:option
                            required property var modelData
                            readonly property string key:modelData[0]
                            readonly property bool checked:key==="startup" ? systemBridge.startup : key==="hideTaskbar" ? taskbar.hidden : !!services.state[key]
                            width:options.width; height:52; radius:18; color:toggle.containsMouse?theme.hover:theme.bg
                            Icon { x:18; anchors.verticalCenter:parent.verticalCenter; text:option.modelData[2]; color:theme.secondary }
                            Label { x:56; width:parent.width-136; height:parent.height; text:option.modelData[1] }
                            Rectangle {
                                x:parent.width-68; y:12; width:50; height:28; radius:14; color:option.checked?theme.primary:theme.hover
                                Rectangle {
                                    x:option.checked ? 25:5; y:option.checked?3:6
                                    width:option.checked?22:16; height:width; radius:width/2
                                    color:option.checked?theme.bg:theme.dim
                                    Behavior on x { Motion { kind:Motion.Standard; factor:0.55 } }
                                    Behavior on width { Motion { kind:Motion.Fast } }
                                }
                            }
                            MouseArea {
                                id:toggle; anchors.fill:parent; cursorShape:Qt.PointingHandCursor; hoverEnabled:true
                                onClicked:{
                                    if(option.key==="startup") root.message=systemBridge.setStartup(!option.checked)?"":"Не удалось изменить автозапуск"
                                    else if(option.key==="hideTaskbar") taskbar.hidden=!option.checked
                                    else services.option(option.key,!option.checked)
                                }
                            }
                        }
                    }
                    Row {
                        visible: root.current === 0
                        spacing: 8
                        Action { caption: "Выбрать обои"; glyph: "wallpaper"; base: theme.hover; onClicked: services.chooseWallpaper() }
                        Action { caption: "Экспорт темы"; glyph: "upload"; base: theme.hover; onClicked: services.exportThemeDialog() }
                        Action { caption: "Импорт темы"; glyph: "download"; base: theme.hover; onClicked: services.importThemeDialog() }
                    }
                    Label { visible:!!root.message; text:root.message; color:theme.danger }
                }
            }
            Item {
                id:keys
                visible:root.current===3
                anchors.fill:parent
                onActiveFocusChanged:if(!activeFocus) root.recording=-1
                Keys.onPressed: event=>{
                    if (root.recording<0) return
                    event.accepted=true
                    if ([Qt.Key_Shift,Qt.Key_Alt,Qt.Key_Control,Qt.Key_Meta].includes(event.key)) return
                    if(event.key!==Qt.Key_Escape) root.message=systemBridge.bindKey(root.recording,event.key,event.modifiers)
                    root.recording=-1
                }
                Label {
                    width:parent.width; color:root.message?theme.danger:theme.dim
                    text:root.message || (root.recording<0 ? "Нажмите на сочетание, чтобы изменить его" : "Введите сочетание · Esc для отмены")
                }
                ScrollMark {view:bindingList}
                Flickable {
                    id:bindingList
                    y:36; width:parent.width; height:parent.height-y; clip:true
                    contentHeight:keysCol.implicitHeight; boundsBehavior:Flickable.StopAtBounds
                    onVisibleChanged:if (visible) contentY=0
                    Column {
                        id:keysCol
                        width:bindingList.width; spacing:6
                        Rectangle {
                            width:parent.width; height:52; radius:18; color:theme.bg
                            Icon { x:18; anchors.verticalCenter:parent.verticalCenter; text:"keyboard_command_key"; color:theme.secondary }
                            Label { x:56; width:parent.width-136; height:parent.height; text:"Клавиша Win: сочетания Lunaria вместо стандартных"; font.weight:Font.DemiBold }
                            SwitchBox { x:parent.width-68; y:12; checked:winKeys.enabled; onFlipped:winKeys.enabled=!winKeys.enabled }
                        }
                        Rectangle {
                            width:parent.width; height:52; radius:18; color:theme.bg; opacity:winKeys.enabled?1:0.5
                            Icon { x:18; anchors.verticalCenter:parent.verticalCenter; text:"fullscreen"; color:theme.secondary }
                            Label { x:56; width:parent.width-136; height:parent.height; text:"Не перехватывать в полноэкранных играх и приложениях" }
                            SwitchBox { x:parent.width-68; y:12; checked:winKeys.fullscreenPassthrough; onFlipped:winKeys.fullscreenPassthrough=!winKeys.fullscreenPassthrough }
                        }
                        Repeater {
                            model:winKeys.rules
                            Rectangle {
                                id:winRow
                                required property var modelData
                                width:keysCol.width; height:52; radius:18; color:theme.bg; opacity:winKeys.enabled?1:0.5
                                Label { x:18; width:parent.width-320; height:52; text:winRow.modelData.name; color:winRow.modelData.enabled?theme.text:theme.dim; elide:Text.ElideRight }
                                SwitchBox { x:parent.width-292; y:12; checked:winRow.modelData.enabled; onFlipped:winKeys.setRuleEnabled(winRow.modelData.id,!winRow.modelData.enabled) }
                                Action {
                                    chosen:winRow.modelData.capturing
                                    width:166; x:parent.width-224; y:7; base:theme.hover
                                    caption:chosen?"Нажмите Win+…":winRow.modelData.label
                                    onClicked:{root.message="";root.recording=-1;winKeys.beginCapture(winRow.modelData.id)}
                                }
                                Action {
                                    x:parent.width-48; y:7; glyph:"restart_alt"; hint:"Вернуть по умолчанию"
                                    onClicked:root.message=winKeys.resetRule(winRow.modelData.id)
                                }
                            }
                        }
                        Label {
                            width:parent.width; wrapMode:Text.WordWrap; color:theme.dim; font.pixelSize:12
                            text:"Win+L, Win+E, Win+D, Win+R, Win+X, Win+I и Ctrl+Alt+Del всегда работают как в Windows. Нажмите кнопку сочетания, затем нужное сочетание Win+клавиша (или просто Win)."
                        }
                        Label { width:parent.width; topPadding:6; color:theme.dim; font.pixelSize:12; text:"Сочетания Lunaria (Ctrl+Alt+…)" }
                        Repeater {
                            model:systemBridge.bindings
                            Rectangle {
                                id:binding
                                required property int index
                                required property var modelData
                                width:keysCol.width; height:52; radius:18; color:theme.bg
                                Label { x:18; width:parent.width-245; height:52; text:binding.modelData.name; color:binding.modelData.conflict?theme.danger:theme.text }
                                Action {
                                    chosen:binding.index===root.recording
                                    width:166; x:parent.width-224; y:7; base:theme.hover
                                    caption:chosen?"Нажмите клавиши":binding.modelData.label
                                    onClicked:{root.message="";winKeys.cancelCapture();root.recording=binding.index;keys.forceActiveFocus()}
                                }
                                Action {
                                    x:parent.width-48; y:7; glyph:"restart_alt"; hint:"Вернуть по умолчанию"
                                    onClicked:{root.recording=-1; root.message=systemBridge.bindKey(binding.index,0,0)}
                                }
                            }
                        }
                    }
                }
            }
            ListView {
                anchors.fill:parent; clip:true; spacing:10
                visible:root.current===4
                model:Qt.application.screens
                delegate:Rectangle {
                    id:monitor
                    required property var modelData
                    width:ListView.view.width; height:106; radius:24; color:theme.bg
                    Icon { x:20; y:30; text:"desktop_windows"; font.pixelSize:42; color:theme.primary }
                    Column {
                        x:84; y:22; spacing:6
                        Label { text:monitor.modelData.name + (monitor.modelData.virtualX===bar.originX && monitor.modelData.virtualY===bar.originY?"  ·  этот экран":""); font.pixelSize:17 }
                        Label { text:monitor.modelData.width+" × "+monitor.modelData.height+"  ·  "+Math.round(monitor.modelData.devicePixelRatio*100)+"%"; color:theme.dim }
                    }
                }
            }
        }
    }
}
