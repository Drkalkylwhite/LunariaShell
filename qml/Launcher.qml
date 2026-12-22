import QtQuick

Item {
    id: root
    readonly property string rawQuery: query.text.trim()
    readonly property string lowerQuery: rawQuery.toLowerCase()
    readonly property bool wallMode: lowerQuery.startsWith(">обои") || lowerQuery.startsWith("> обои") || lowerQuery.startsWith(">wall") || lowerQuery.startsWith("> wall")
    readonly property bool themeMode: lowerQuery.startsWith(">тема") || lowerQuery.startsWith("> тема") || lowerQuery.startsWith(">scheme") || lowerQuery.startsWith("> scheme")
    readonly property int panelHeight: wallMode ? 286 : (101 + 61 * Math.max(1, Math.min(list.count, 8)))

    onWallModeChanged: if (wallMode) services.refreshWallpapers()

    readonly property var commands: [
        { kind:"cmd", id:"settings", glyph:"settings", name:"Настройки LunariaShell", folder:"Оформление, запуск, сочетания клавиш" },
        { kind:"cmd", id:"wifi", glyph:"wifi", name:"Wi-Fi", folder:"Доступные сети" },
        { kind:"cmd", id:"bluetooth", glyph:"bluetooth", name:"Bluetooth", folder:"Поиск устройств" },
        { kind: "cmd", id: "wallmode", glyph: "wallpaper", name: "Обои (галерея)", folder: "Выбрать обои прямо в лаунчере (> обои)" },
        { kind: "cmd", id: "thememode", glyph: "palette", name: "Цветовые схемы", folder: "Catppuccin, Rosé Pine, Gruvbox, Nord, Tokyo Night (> тема)" },
        { kind: "cmd", id: "utilities", glyph: "widgets", name: "Утилиты", folder: "Не усыплять экран, снимок, запись и быстрые тогглы" },
        { kind: "cmd", id: "snip", glyph: "crop", name: "Снимок области", folder: "Оверлей выделения и аннотаций" + bar.shortcutName(6) },
        { kind: "cmd", id: "clock", glyph: "schedule", name: services.state.desktopClock ? "Скрыть часы на столе" : "Показать часы на столе", folder: "Переключить виджет часов на рабочем столе" },
        { kind: "cmd", id: "awake", glyph: "coffee", name: bar.stats.keepAwake ? "Разрешить сон экрана" : "Не усыплять экран", folder: "Переключить режим бодрствования (Idle Inhibit)" },
        { kind: "cmd", id: "dash", glyph: "dashboard", name: "Обзор", folder: "Открыть панель Dashboard" },
        { kind: "cmd", id: "music", glyph: "queue_music", name: "Музыка", folder: "Открыть вкладку плеера" },
        { kind: "cmd", id: "resources", glyph: "speed", name: "Ресурсы", folder: "Процессор, видеокарта, память, диск и сеть" },
        { kind: "cmd", id: "weather", glyph: "cloud", name: "Погода", folder: "Прогноз на 7 дней" },
        { kind: "cmd", id: "audio", glyph: "volume_up", name: "Звук и микшер", folder: "Громкость системы и приложений" },
        { kind: "cmd", id: "notifications", glyph: "notifications", name: "Уведомления", folder: "Центр уведомлений" },
        { kind: "cmd", id: "tray", glyph: "expand_less", name: "Системный трей", folder: "Значки приложений Windows" },
        { kind: "cmd", id: "windows", glyph: "grid_view", name: "Окна и тайлинг", folder: "Управление раскладкой окон" },
        { kind: "cmd", id: "style", glyph: "tune", name: "Оформление", folder: "Тема, обои и параметры оболочки" },
        { kind: "cmd", id: "light", glyph: services.state.light ? "dark_mode" : "light_mode", name: services.state.light ? "Тёмная тема" : "Светлая тема", folder: "Переключить светлую / тёмную тему" },
        { kind: "cmd", id: "taskbar", glyph: "desktop_windows", name: taskbar.hidden ? "Показать панель Windows" : "Скрыть панель Windows", folder: "Переключить скрытие штатной панели" },
        { kind: "cmd", id: "winlock", glyph: "shield_lock", name: "Системная блокировка Windows", folder: "Стандартный экран блокировки (Win+L)" },
        { kind: "cmd", id: "session", glyph: "power_settings_new", name: "Меню питания", folder: "Выход, выключение, перезапуск" }
    ]

    readonly property var results: {
        if (wallMode) return []
        if (themeMode) {
            const sub = rawQuery.replace(/^>\s*(тема|scheme)\s*/i, "").trim().toLowerCase()
            return services.schemes
                .filter(s => !sub || (s.name + " " + s.id).toLowerCase().includes(sub))
                .map(s => ({ kind: "scheme", id: s.id, name: s.name, swatch: s.swatch,
                             folder: services.state.scheme === s.id ? "Активная схема" : "Нажмите Enter, чтобы применить" }))
        }
        if (rawQuery.startsWith(">")) {
            const sub = rawQuery.slice(1).trim().toLowerCase()
            return commands.filter(c => !sub || (c.name + " " + c.folder + " " + c.id).toLowerCase().includes(sub))
        }
        return systemBridge.search(query.text)
    }

    readonly property var filteredWallpapers: {
        if (!wallMode) return []
        const sub = rawQuery.replace(/^>\s*(обои|wall)\s*/i, "").trim().toLowerCase()
        return services.wallpapers.filter(w => !sub || w.name.toLowerCase().includes(sub))
    }

    function reset() {
        query.clear()
        list.currentIndex = 0
        list.positionViewAtBeginning()
        wallList.currentIndex = 0
        query.forceActiveFocus()
    }

    function run(i) {
        if (wallMode) {
            const idx = i >= 0 ? i : wallList.currentIndex
            if (idx >= 0 && idx < filteredWallpapers.length) {
                services.setWallpaper(filteredWallpapers[idx].path)
                panel.dismiss()
            }
            return
        }
        if (i < 0 || i >= list.count) return
        const item = list.model[i]
        if (item.kind === "calc") {
            systemBridge.copyText(item.value)
            bar.addEvent("Скопировано · " + item.value)
            panel.dismiss()
            return
        }
        if (item.kind === "scheme") {
            services.setScheme(item.id)
            panel.dismiss()
            return
        }
        if (item.kind === "cmd") {
            if (item.id === "wallmode") { query.text = "> обои "; query.cursorPosition = query.text.length; return }
            if (item.id === "thememode") { query.text = "> тема "; query.cursorPosition = query.text.length; return }
            if (item.id === "light") { services.option("light", !services.state.light); panel.dismiss() }
            else if (item.id === "awake") { systemBridge.keepAwake = !bar.stats.keepAwake; panel.dismiss() }
            else if (item.id === "clock") { services.option("desktopClock", !services.state.desktopClock); panel.dismiss() }
            else if (item.id === "snip") { panel.hide(); captureBridge.begin() }
            else if (item.id === "taskbar") { taskbar.hidden = !taskbar.hidden; panel.dismiss() }
            else if (item.id === "winlock") { panel.hide(); systemBridge.lock() }
            else if (item.id === "tray") bar.openTray()
            else bar.showPage(item.id)
            return
        }
        if (systemBridge.launch(item.index)) panel.hide()
        else errorText.visible = true
    }

    // Standard vertical list (Apps, Commands, Calculator, Color Schemes)
    ListView {
        id: list
        visible: !root.wallMode
        anchors { top: parent.top; bottom: search.top; left: parent.left; right: parent.right; margins: 16 }
        model: root.results
        clip: true; spacing: 4
        highlightMoveDuration: services.state.motion ? 240 : 0
        highlightMoveVelocity: -1
        highlight: Rectangle { width: list.width; height: 57; radius: 16; color: theme.hover }
        displaced: Transition { Motion { properties: "y"; kind: Motion.Standard } }
        delegate: Rectangle {
            width: list.width; height: 57; radius: 16
            color: mouse.containsMouse ? Qt.alpha(theme.primary, .09) : "transparent"
            Behavior on color { ColorAnimation { duration: 100 } }
            Image {
                id: appIcon
                visible: modelData.kind === "app" && !systemBridge.preview && status === Image.Ready
                asynchronous: true; smooth: true; width: 28; height: 28
                x: 12; anchors.verticalCenter: parent.verticalCenter
                source: modelData.kind === "app" && !systemBridge.preview && root.visible ? "image://windows/app/" + modelData.index : ""
            }
            Rectangle {
                visible: modelData.kind === "scheme"
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: 24; height: 24; radius: 12
                color: modelData.swatch || theme.primary
                border.width: services.state.scheme === modelData.id ? 2 : 0
                border.color: theme.text
            }
            Icon {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                visible: !appIcon.visible && modelData.kind !== "scheme"
                text: modelData.kind === "calc" ? "calculate" : modelData.glyph || "apps"
                color: modelData.kind === "calc" ? theme.tertiary : parent.ListView.isCurrentItem ? theme.primary : theme.dim
            }
            Column {
                x: 54; width: parent.width - 102; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                Label {
                    width: parent.width
                    text: modelData.name; color: parent.parent.ListView.isCurrentItem ? theme.primary : theme.text
                }
                Label {
                    width: parent.width; text: modelData.folder
                    font.pixelSize: 13; color: theme.dim
                }
            }
            Icon {
                visible: parent.ListView.isCurrentItem || (modelData.kind === "scheme" && services.state.scheme === modelData.id)
                x: parent.width - 38; anchors.verticalCenter: parent.verticalCenter
                text: modelData.kind === "scheme" && services.state.scheme === modelData.id ? "check" : "keyboard_return"
                color: theme.primary
            }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.run(index) }
        }
        Label { visible: !list.count; anchors.centerIn: parent; text: "Ничего не найдено"; color: theme.dim }
    }

    // Horizontal Wallpaper Carousel (`> обои`), matching Caelestia's WallpaperList.qml
    Item {
        visible: root.wallMode
        anchors { top: parent.top; bottom: search.top; left: parent.left; right: parent.right; margins: 16 }
        Row {
            id: wallHeader
            width: parent.width; height: 34; spacing: 8
            Label {
                width: parent.width - 178; height: 34
                text: "Галерея обоев (" + root.filteredWallpapers.length + ")"
                font.pixelSize: 15; font.weight: Font.DemiBold; color: theme.primary
            }
            Action {
                height: 34; width: 170; base: theme.card; glyph: "folder_open"; caption: "Выбрать файл"
                onClicked: { panel.hide(); services.chooseWallpaper() }
            }
        }
        ListView {
            id: wallList
            anchors { top: wallHeader.bottom; topMargin: 10; bottom: parent.bottom; left: parent.left; right: parent.right }
            orientation: ListView.Horizontal
            spacing: 10; clip: true
            model: root.filteredWallpapers
            delegate: Rectangle {
                required property int index
                required property var modelData
                readonly property bool selected: wallList.currentIndex === index
                width: 178; height: wallList.height; radius: 18
                color: selected ? Qt.alpha(theme.primary, 0.2) : theme.card
                border.width: selected || modelData.active ? 2 : 0
                border.color: selected ? theme.primary : theme.tertiary
                clip: true
                Image {
                    x: 6; y: 6; width: parent.width - 12; height: parent.height - 34
                    source: modelData.url; fillMode: Image.PreserveAspectCrop
                    asynchronous: true; sourceSize: Qt.size(320, 200); smooth: true
                }
                Label {
                    x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                    width: parent.width - 20; font.pixelSize: 12
                    color: selected ? theme.primary : theme.text
                    text: modelData.name
                }
                MouseArea {
                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                    onClicked: { wallList.currentIndex = index; root.run(index) }
                }
            }
            Label {
                visible: !wallList.count; anchors.centerIn: parent; color: theme.dim
                text: "В папке «Изображения» нет обоев — нажмите «Выбрать файл»"
            }
        }
    }

    Rectangle {
        id: search
        height: 56; radius: 28; color: theme.card
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right; margins: 16 }
        Icon { x: 18; anchors.verticalCenter: parent.verticalCenter; text: root.wallMode ? "wallpaper" : root.themeMode ? "palette" : "search" }
        TextInput {
            id: query
            x: 56; width: parent.width - 110; anchors.verticalCenter: parent.verticalCenter
            color: theme.text; font.pixelSize: 18; clip: true; selectByMouse: true
            onTextChanged: { list.currentIndex = list.count ? 0 : -1; wallList.currentIndex = 0; errorText.visible = false }
            Keys.onDownPressed: if (!root.wallMode) list.incrementCurrentIndex()
            Keys.onUpPressed: if (!root.wallMode) list.decrementCurrentIndex()
            Keys.onRightPressed: event => {
                if (root.wallMode && wallList.count > 0) { wallList.incrementCurrentIndex(); event.accepted = true }
                else event.accepted = false
            }
            Keys.onLeftPressed: event => {
                if (root.wallMode && wallList.count > 0) { wallList.decrementCurrentIndex(); event.accepted = true }
                else event.accepted = false
            }
            Keys.onTabPressed: root.wallMode ? wallList.incrementCurrentIndex() : list.incrementCurrentIndex()
            Keys.onBacktabPressed: root.wallMode ? wallList.decrementCurrentIndex() : list.decrementCurrentIndex()
            Keys.onEscapePressed: panel.dismiss()
            onAccepted: root.run(root.wallMode ? wallList.currentIndex : list.currentIndex)
            Label { visible: !query.text && !query.preeditText; text: "Поиск · «>» команды / обои / тема · «=» расчёт"; color: theme.dim; anchors.verticalCenter: parent.verticalCenter }
        }
        Action { x: parent.width - 47; y: 9; glyph: "close"; hint: "Закрыть"; onClicked: panel.dismiss() }
        Label { id: errorText; anchors.centerIn: parent; visible: false; text: "Ошибка запуска"; color: theme.danger; Timer { running: errorText.visible; interval: 1800; onTriggered: errorText.visible = false } }
    }
}
