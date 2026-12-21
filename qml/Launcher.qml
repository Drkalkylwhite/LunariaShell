import QtQuick

Item {
    id: root
    readonly property int panelHeight: 101 + 61*Math.max(1,Math.min(list.count,8))
    readonly property var commands: [
        { kind: "cmd", id: "dash", glyph: "dashboard", name: "Обзор", folder: "Открыть панель Dashboard" },
        { kind: "cmd", id: "music", glyph: "queue_music", name: "Музыка", folder: "Открыть вкладку плеера" },
        { kind: "cmd", id: "resources", glyph: "speed", name: "Ресурсы", folder: "Процессор, память и диск" },
        { kind: "cmd", id: "weather", glyph: "cloud", name: "Погода", folder: "Прогноз на 7 дней" },
        { kind: "cmd", id: "notifications", glyph: "notifications", name: "Уведомления", folder: "Центр уведомлений" },
        { kind: "cmd", id: "tray", glyph: "expand_less", name: "Системный трей", folder: "Значки приложений Windows" },
        { kind: "cmd", id: "windows", glyph: "grid_view", name: "Окна и тайлинг", folder: "Управление раскладкой окон" },
        { kind: "cmd", id: "style", glyph: "palette", name: "Оформление", folder: "Тема, обои и параметры оболочки" },
        { kind: "cmd", id: "theme", glyph: services.state.light ? "dark_mode" : "light_mode", name: services.state.light ? "Тёмная тема" : "Светлая тема", folder: "Переключить светлую / тёмную тему" },
        { kind: "cmd", id: "wallpaper", glyph: "wallpaper", name: "Выбрать обои Windows", folder: "Сменить системные обои и палитру" },
        { kind: "cmd", id: "taskbar", glyph: "desktop_windows", name: taskbar.hidden ? "Показать панель Windows" : "Скрыть панель Windows", folder: "Переключить скрытие штатной панели" },
        { kind: "cmd", id: "lock", glyph: "lock", name: "Блокировка", folder: "Заблокировать компьютер" },
        { kind: "cmd", id: "session", glyph: "power_settings_new", name: "Меню питания", folder: "Выход, выключение, перезапуск" }
    ]
    readonly property var results: {
        const raw = query.text.trim()
        if (raw.startsWith(">")) {
            const sub = raw.slice(1).trim().toLowerCase()
            return commands.filter(c => !sub || (c.name + " " + c.folder + " " + c.id).toLowerCase().includes(sub))
        }
        return systemBridge.search(query.text)
    }
    function reset() {
        query.clear()
        list.currentIndex = 0
        list.positionViewAtBeginning()
        query.forceActiveFocus()
    }
    function run(i) {
        if (i < 0 || i >= list.count) return
        const item = list.model[i]
        if (item.kind === "calc") {
            systemBridge.copyText(item.value)
            bar.addEvent("Скопировано · " + item.value)
            panel.dismiss()
            return
        }
        if (item.kind === "cmd") {
            if (item.id === "theme") { services.option("light", !services.state.light); panel.dismiss() }
            else if (item.id === "wallpaper") { panel.hide(); services.chooseWallpaper() }
            else if (item.id === "taskbar") { taskbar.hidden = !taskbar.hidden; panel.dismiss() }
            else if (item.id === "lock") { panel.hide(); systemBridge.lock() }
            else if (item.id === "tray") bar.openTray()
            else bar.showPage(item.id)
            return
        }
        if (systemBridge.launch(item.index)) panel.hide()
        else errorText.visible = true
    }
    ListView {
        id: list
        anchors { top: parent.top; bottom: search.top; left: parent.left; right: parent.right; margins: 16 }
        model: root.results
        clip: true; spacing: 4
        highlightMoveDuration: services.state.motion ? 270 : 0
        highlightMoveVelocity: -1
        highlight: Rectangle { width: list.width; height: 57; radius: 16; color: theme.hover }
        displaced: Transition { Motion { properties: "y"; kind: Motion.Standard } }
        delegate: Rectangle {
            width: list.width; height: 57; radius: 16
            color: mouse.containsMouse ? Qt.alpha(theme.primary,.09) : "transparent"
            Behavior on color { ColorAnimation { duration: 100 } }
            Image {
                id: appIcon
                visible: modelData.kind === "app" && !systemBridge.preview && status === Image.Ready
                asynchronous: true; smooth: true; width: 28; height: 28
                x: 12; anchors.verticalCenter: parent.verticalCenter
                source: modelData.kind === "app" && !systemBridge.preview && root.visible ? "image://windows/app/" + modelData.index : ""
            }
            Icon {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                visible: !appIcon.visible
                text: modelData.kind === "calc" ? "calculate" : modelData.glyph || "apps"
                color: modelData.kind === "calc" ? theme.tertiary : parent.ListView.isCurrentItem ? theme.primary : theme.dim
            }
            Column {
                x: 54; width: parent.width-102; anchors.verticalCenter: parent.verticalCenter; spacing: 3
                Label {
                    width: parent.width
                    text: modelData.name; color: parent.parent.ListView.isCurrentItem ? theme.primary : theme.text
                }
                Label {
                    width: parent.width; text: modelData.folder
                    font.pixelSize: 13; color: theme.dim
                }
            }
            Icon { visible: parent.ListView.isCurrentItem; x: parent.width-38; anchors.verticalCenter: parent.verticalCenter; text: "keyboard_return"; color: theme.primary }
            MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: root.run(index) }
        }
        Label { visible: !list.count; anchors.centerIn: parent; text: "Приложения не найдены"; color: theme.dim }
    }
    Rectangle {
        id: search
        height: 56; radius: 28; color: theme.card
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right; margins: 16 }
        Icon { x: 18; anchors.verticalCenter: parent.verticalCenter; text: "search" }
        TextInput {
            id: query
            x: 56; width: parent.width - 110; anchors.verticalCenter: parent.verticalCenter
            color: theme.text; font.pixelSize: 18; clip: true; selectByMouse: true
            onTextChanged: { list.currentIndex = list.count ? 0 : -1; errorText.visible = false }
            Keys.onDownPressed: list.incrementCurrentIndex()
            Keys.onUpPressed: list.decrementCurrentIndex()
            Keys.onTabPressed: list.incrementCurrentIndex()
            Keys.onBacktabPressed: list.decrementCurrentIndex()
            Keys.onEscapePressed: panel.dismiss()
            onAccepted: root.run(list.currentIndex)
            Label { visible: !query.text && !query.preeditText; text: "Поиск · «>» команды · «=» расчёт"; color: theme.dim; anchors.verticalCenter: parent.verticalCenter }
        }
        Action { x: parent.width - 47; y: 9; glyph: "close"; hint: "Закрыть"; onClicked: panel.dismiss() }
        Label { id: errorText; anchors.centerIn: parent; visible: false; text: "Ошибка запуска"; color: theme.danger; Timer { running: errorText.visible; interval: 1800; onTriggered: errorText.visible = false } }
    }
}
