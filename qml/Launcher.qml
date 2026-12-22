import QtQuick

Item {
    id: root
    property int favRev: 0
    Connections {
        target: systemBridge
        function onFavoritesChanged() { root.favRev++ }
    }
    readonly property string rawQuery: query.text.trim()
    readonly property string lowerQuery: rawQuery.toLowerCase()
    readonly property bool wallMode: lowerQuery.startsWith(">обои") || lowerQuery.startsWith("> обои") || lowerQuery.startsWith(">wall") || lowerQuery.startsWith("> wall")
    readonly property bool themeMode: lowerQuery.startsWith(">тема") || lowerQuery.startsWith("> тема") || lowerQuery.startsWith(">scheme") || lowerQuery.startsWith("> scheme")
    readonly property bool fileMode: rawQuery.startsWith("/") || rawQuery.startsWith("~") || (rawQuery.length >= 2 && rawQuery[1] === ":") || lowerQuery.startsWith(">файлы") || lowerQuery.startsWith("> файлы") || lowerQuery.startsWith(">files") || lowerQuery.startsWith("> files")
    readonly property bool emojiMode: rawQuery.startsWith(":") || lowerQuery.startsWith(">эмодзи") || lowerQuery.startsWith("> эмодзи") || lowerQuery.startsWith(">emoji") || lowerQuery.startsWith("> emoji")
    readonly property bool clipMode: lowerQuery.startsWith(">буфер") || lowerQuery.startsWith("> буфер") || lowerQuery.startsWith(">clip") || lowerQuery.startsWith("> clip")
    readonly property int panelHeight: wallMode ? 286 : (101 + 61 * Math.max(1, Math.min(list.count, 7)))

    onWallModeChanged: if (wallMode) services.refreshWallpapers()

    readonly property var commands: [
        { kind:"cmd", id:"filemode", glyph:"folder_open", name:"Поиск файлов", folder:"Документы, Загрузки, Рабочий стол (/ или > файлы)" },
        { kind:"cmd", id:"clipmode", glyph:"content_paste", name:"История буфера обмена", folder: services.state.clipboardHistory ? ("Записей: " + systemBridge.clipboardItems.length + " (> буфер)") : "Отключено в настройках" },
        { kind:"cmd", id:"emojimode", glyph:"mood", name:"Эмодзи", folder:"Поиск и копирование эмодзи (: или > эмодзи)" },
        { kind:"cmd", id:"gamemode", glyph:"sports_esports", name: services.state.gameMode ? "Выключить игровой режим" : "Включить игровой режим", folder:"Оптимизация CPU/GPU, отключение баннеров и анимаций" },
        { kind:"cmd", id:"settings", glyph:"settings", name:"Настройки LunariaShell", folder:"Оформление, запуск, сочетания клавиш" },
        { kind:"cmd", id:"wifi", glyph:"wifi", name:"Wi-Fi", folder:"Доступные сети и подключение" },
        { kind:"cmd", id:"bluetooth", glyph:"bluetooth", name:"Bluetooth", folder:"Устройства Classic и BLE" },
        { kind:"cmd", id:"wallmode", glyph:"wallpaper", name:"Обои (галерея)", folder:"Выбрать обои прямо в лаунчере (> обои)" },
        { kind:"cmd", id:"thememode", glyph:"palette", name:"Цветовые схемы", folder:"Catppuccin, Rosé Pine, Gruvbox, Nord, Tokyo Night (> тема)" },
        { kind:"cmd", id:"exporttheme", glyph:"upload", name:"Экспорт темы (JSON)", folder:"Сохранить текущую тему в файл" },
        { kind:"cmd", id:"importtheme", glyph:"download", name:"Импорт темы (JSON)", folder:"Загрузить тему из файла" },
        { kind:"cmd", id:"utilities", glyph:"widgets", name:"Утилиты", folder:"Не усыплять экран, снимок, запись и быстрые тогглы" },
        { kind:"cmd", id:"snip", glyph:"crop", name:"Снимок области", folder:"Оверлей выделения и аннотаций" + bar.shortcutName(6) },
        { kind:"cmd", id:"clock", glyph:"schedule", name: services.state.desktopClock ? "Скрыть часы на столе" : "Показать часы на столе", folder:"Переключить виджет часов на рабочем столе" },
        { kind:"cmd", id:"awake", glyph:"coffee", name: bar.stats.keepAwake ? "Разрешить сон экрана" : "Не усыплять экран", folder:"Переключить режим бодрствования (Idle Inhibit)" },
        { kind:"cmd", id:"dash", glyph:"dashboard", name:"Обзор", folder:"Открыть панель Dashboard" },
        { kind:"cmd", id:"music", glyph:"queue_music", name:"Музыка", folder:"Открыть вкладку плеера" },
        { kind:"cmd", id:"resources", glyph:"speed", name:"Ресурсы", folder:"Процессор, видеокарта, VRAM, температуры и процессы" },
        { kind:"cmd", id:"weather", glyph:"cloud", name:"Погода", folder:"Прогноз на 7 дней" },
        { kind:"cmd", id:"audio", glyph:"volume_up", name:"Звук и микшер", folder:"Громкость, устройства вывода и микрофон" },
        { kind:"cmd", id:"notifications", glyph:"notifications", name:"Уведомления", folder:"Центр уведомлений" },
        { kind:"cmd", id:"tray", glyph:"expand_less", name:"Системный трей", folder:"Значки приложений Windows" },
        { kind:"cmd", id:"windows", glyph:"grid_view", name:"Окна и тайлинг", folder:"Обзор окон, Hyprland-раскладки и правила" },
        { kind:"cmd", id:"style", glyph:"tune", name:"Оформление", folder:"Тема, обои, Acrylic/Mica и расположение панели" },
        { kind:"cmd", id:"light", glyph: services.state.light ? "dark_mode" : "light_mode", name: services.state.light ? "Тёмная тема" : "Светлая тема", folder:"Переключить светлую / тёмную тему" },
        { kind:"cmd", id:"taskbar", glyph:"desktop_windows", name: taskbar.hidden ? "Показать панель Windows" : "Скрыть панель Windows", folder:"Переключить скрытие штатной панели" },
        { kind:"cmd", id:"winlock", glyph:"shield_lock", name:"Системная блокировка Windows", folder:"Стандартный экран блокировки (Win+L)" },
        { kind:"cmd", id:"session", glyph:"power_settings_new", name:"Меню питания", folder:"Выход, выключение, перезапуск" }
    ]

    readonly property var results: {
        const _rev = root.favRev + systemBridge.appsRevision
        if (wallMode) return []
        if (themeMode) {
            const sub = rawQuery.replace(/^>\s*(тема|scheme)\s*/i, "").trim().toLowerCase()
            return services.schemes
                .filter(s => !sub || (s.name + " " + s.id).toLowerCase().includes(sub))
                .map(s => ({ kind: "scheme", id: s.id, name: s.name, swatch: s.swatch,
                             folder: services.state.scheme === s.id ? "Активная схема" : "Нажмите Enter, чтобы применить" }))
        }
        if (fileMode) {
            let sub = rawQuery
            if (sub.startsWith("/") || sub.startsWith("~")) sub = sub.slice(1).trim()
            else if (sub.startsWith(">")) sub = sub.replace(/^>\s*(файлы|files)\s*/i, "").trim()
            return systemBridge.searchFiles(sub)
        }
        if (emojiMode) {
            const sub = rawQuery.startsWith(":") ? rawQuery.slice(1).trim() : rawQuery.replace(/^>\s*(эмодзи|emoji)\s*/i, "").trim()
            return systemBridge.searchEmoji(sub)
        }
        if (clipMode) {
            const sub = rawQuery.replace(/^>\s*(буфер|clip)\s*/i, "").trim().toLowerCase()
            const items = systemBridge.clipboardItems || []
            const out = []
            for (let i = 0; i < items.length; ++i) {
                const txt = items[i].text || ""
                if (sub && !txt.toLowerCase().includes(sub)) continue
                out.push({
                    kind: "clip", index: i, value: txt,
                    name: txt.replace(/\s+/g, " ").slice(0, 72),
                    folder: "Буфер обмена · " + (items[i].time || "") + " · Enter копирует"
                })
            }
            return out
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
        systemBridge.reloadApps(false)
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
        if (item.kind === "calc" || item.kind === "emoji" || item.kind === "clip") {
            systemBridge.copyText(item.value)
            bar.addEvent("Скопировано · " + String(item.value).slice(0, 40))
            panel.dismiss()
            return
        }
        if (item.kind === "file") {
            if (systemBridge.openPath(item.path)) panel.hide()
            else errorText.visible = true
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
            if (item.id === "filemode") { query.text = "/"; query.cursorPosition = 1; return }
            if (item.id === "emojimode") { query.text = ":"; query.cursorPosition = 1; return }
            if (item.id === "clipmode") { query.text = "> буфер "; query.cursorPosition = query.text.length; return }
            if (item.id === "gamemode") {
                const next = !services.state.gameMode
                services.option("gameMode", next)
                bar.addEvent(next ? "Игровой режим включён" : "Игровой режим выключен")
                panel.dismiss()
                return
            }
            if (item.id === "exporttheme") { panel.hide(); services.exportThemeDialog(); return }
            if (item.id === "importtheme") { panel.hide(); services.importThemeDialog(); return }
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

    // Standard vertical list (Apps + Favorites, Files, Calculator, Emoji, Clipboard, Commands, Schemes)
    ListView {
        id: list
        visible: !root.wallMode
        anchors { top: parent.top; bottom: search.top; left: parent.left; right: parent.right; margins: 16 }
        model: root.results
        clip: true; spacing: 4
        highlightMoveDuration: services.state.motion && !services.state.gameMode ? 240 : 0
        highlightMoveVelocity: -1
        highlight: Rectangle { width: list.width; height: 57; radius: 16; color: theme.hover }
        displaced: Transition { Motion { properties: "y"; kind: Motion.Standard } }
        delegate: Rectangle {
            required property int index
            required property var modelData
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
            Text {
                visible: modelData.kind === "emoji"
                x: 12; width: 30; anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 24; text: modelData.glyph || ""
            }
            Icon {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                visible: !appIcon.visible && modelData.kind !== "scheme" && modelData.kind !== "emoji"
                text: modelData.kind === "calc" ? "calculate"
                    : modelData.kind === "file" ? (modelData.isDir ? "folder" : "description")
                    : modelData.kind === "clip" ? "content_paste"
                    : modelData.glyph || "apps"
                color: modelData.kind === "calc" ? theme.tertiary : parent.ListView.isCurrentItem ? theme.primary : theme.dim
            }
            Column {
                x: 54; width: parent.width - 134; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                Label {
                    width: parent.width
                    text: modelData.name; color: parent.parent.ListView.isCurrentItem ? theme.primary : theme.text
                }
                Label {
                    width: parent.width; text: modelData.folder || ""
                    font.pixelSize: 13; color: theme.dim
                }
            }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.run(index) }
            // Favorite toggle button for apps
            Action {
                visible: modelData.kind === "app"
                x: parent.width - 78; anchors.verticalCenter: parent.verticalCenter
                width: 32; height: 32
                glyph: modelData.favorite ? "star" : "star_outline"
                ink: modelData.favorite ? theme.tertiary : theme.dim
                hint: modelData.favorite ? "Убрать из избранного" : "В избранное"
                onClicked: systemBridge.toggleFavorite(modelData.index)
            }
            // Delete button for clipboard history entries
            Action {
                visible: modelData.kind === "clip"
                x: parent.width - 78; anchors.verticalCenter: parent.verticalCenter
                width: 32; height: 32; glyph: "delete"; ink: theme.danger; hint: "Удалить запись"
                onClicked: systemBridge.removeClipboardItem(modelData.index)
            }
            Icon {
                visible: parent.ListView.isCurrentItem || (modelData.kind === "scheme" && services.state.scheme === modelData.id)
                x: parent.width - 38; anchors.verticalCenter: parent.verticalCenter
                text: modelData.kind === "scheme" && services.state.scheme === modelData.id ? "check" : "keyboard_return"
                color: theme.primary
            }
        }
        Label {
            visible: !list.count; anchors.centerIn: parent; color: theme.dim
            text: root.clipMode ? (services.state.clipboardHistory ? "История буфера пуста" : "История буфера отключена в настройках") : "Ничего не найдено"
        }
    }

    // Horizontal Wallpaper Carousel (`> обои`)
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
        Icon {
            x: 18; anchors.verticalCenter: parent.verticalCenter
            text: root.wallMode ? "wallpaper" : root.themeMode ? "palette" : root.fileMode ? "folder_open" : root.emojiMode ? "mood" : root.clipMode ? "content_paste" : "search"
        }
        TextInput {
            id: query
            x: 56; width: parent.width - (root.clipMode ? 154 : 110); anchors.verticalCenter: parent.verticalCenter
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
            Label { visible: !query.text && !query.preeditText; text: "Поиск · / файлы · : эмодзи · > команды/буфер · = расчёт"; color: theme.dim; font.pixelSize: 14; anchors.verticalCenter: parent.verticalCenter }
        }
        Action {
            visible: root.clipMode && systemBridge.clipboardItems.length > 0
            x: parent.width - 92; y: 9; glyph: "clear_all"; ink: theme.danger; hint: "Очистить буфер"
            onClicked: systemBridge.clearClipboard()
        }
        Action { x: parent.width - 47; y: 9; glyph: "close"; hint: "Закрыть"; onClicked: panel.dismiss() }
        Label { id: errorText; anchors.centerIn: parent; visible: false; text: "Ошибка запуска"; color: theme.danger; Timer { running: errorText.visible; interval: 1800; onTriggered: errorText.visible = false } }
    }
}
