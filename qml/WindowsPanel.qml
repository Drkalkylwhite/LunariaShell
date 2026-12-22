import QtQuick

Item {
    id: view
    property int revision: 0
    property int tabMode: bar.windowTabMode // 0=Overview thumbnails, 1=List, 2=Rules
    onTabModeChanged: bar.windowTabMode = tabMode
    property int thumbRev: 0
    onVisibleChanged: if (visible) thumbRev++
    Connections {
        target: tiler
        function onChanged() { view.revision++ }
    }
    Column {
        id: headerCol
        x: 18; y: 16; width: parent.width - 36; spacing: 8
        Row {
            width: parent.width; spacing: 6
            Action {
                width: parent.width - 134; glyph: "auto_awesome_mosaic"
                caption: tiler.enabled ? "Автотайлинг вкл." : "Автотайлинг выкл."
                chosen: tiler.enabled; base: theme.card
                onClicked: tiler.enabled = !tiler.enabled
            }
            Action { width: 128; glyph: "desktop_windows"; caption: "Столы"; base: theme.card; onClicked: { panel.hide(); services.shortcut("tasks") } }
        }
        // 5 Hyprland-style tiling layouts
        Row {
            width: parent.width; spacing: 4
            Repeater {
                model: [
                    { name: "Главное", icon: "view_quilt" },
                    { name: "Сетка", icon: "grid_view" },
                    { name: "Колонки", icon: "view_column" },
                    { name: "Спираль", icon: "dashboard_customize" },
                    { name: "Монокль", icon: "crop_square" }
                ]
                Action {
                    required property int index
                    required property var modelData
                    width: (parent.width - 16) / 5; height: 34; base: theme.card
                    chosen: tiler.layout === index
                    glyph: modelData.icon; hint: modelData.name
                    onClicked: tiler.layout = index
                }
            }
        }
        // Gap, Master ratio resize, Apply/Restore
        Row {
            width: parent.width; spacing: 5
            Action { width: 32; height: 32; glyph: "remove"; base: theme.card; hint: "Уменьшить отступ"; onClicked: tiler.gap = Math.max(0, tiler.gap - 2) }
            Label { width: 42; height: 32; text: tiler.gap + "px"; font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter }
            Action { width: 32; height: 32; glyph: "add"; base: theme.card; hint: "Увеличить отступ"; onClicked: tiler.gap = Math.min(32, tiler.gap + 2) }
            Action { width: 32; height: 32; glyph: "chevron_left"; base: theme.card; hint: "Уменьшить главную зону"; onClicked: tiler.adjustMasterRatio(-0.05) }
            Label { width: 38; height: 32; text: Math.round((tiler.masterRatio || 0.55) * 100) + "%"; font.pixelSize: 12; color: theme.primary; horizontalAlignment: Text.AlignHCenter }
            Action { width: 32; height: 32; glyph: "chevron_right"; base: theme.card; hint: "Увеличить главную зону"; onClicked: tiler.adjustMasterRatio(0.05) }
            Action { height: 32; caption: "Прим."; base: theme.card; hint: "Применить раскладку"; onClicked: systemBridge.tile(false) }
            Action { height: 32; caption: "Сброс"; base: theme.card; hint: "Вернуть позиции окон"; onClicked: systemBridge.tile(true) }
        }
        // View mode switcher: Overview Thumbnails / List / App Rules
        Row {
            width: parent.width; spacing: 6
            Repeater {
                model: [
                    { label: "Обзор", icon: "view_module" },
                    { label: "Список", icon: "view_list" },
                    { label: "Правила (" + tiler.rules.length + ")", icon: "rule" }
                ]
                Action {
                    required property int index
                    required property var modelData
                    width: (parent.width - 12) / 3; height: 34; base: theme.card
                    chosen: view.tabMode === index
                    glyph: modelData.icon; caption: modelData.label
                    onClicked: { view.tabMode = index; if (index === 0) view.thumbRev++ }
                }
            }
        }
    }

    // Tab 0: Window Overview Grid with live thumbnails + virtual desktop move + float toggle
    GridView {
        id: overviewGrid
        visible: view.tabMode === 0
        anchors { left: parent.left; right: parent.right; top: headerCol.bottom; bottom: parent.bottom; margins: 16; topMargin: 10 }
        clip: true
        cellWidth: Math.floor(width / 2)
        cellHeight: 146
        model: systemBridge.windows
        Label { visible: !overviewGrid.count; text: "Нет открытых окон"; color: theme.dim; anchors.centerIn: parent }
        delegate: Item {
            required property int index
            required property var modelData
            width: overviewGrid.cellWidth; height: overviewGrid.cellHeight
            readonly property bool isFloating: { view.revision; modelData; return systemBridge.floating(index) }
            readonly property bool isSelected: index === systemBridge.selected
            Rectangle {
                anchors.fill: parent; anchors.margins: 4; radius: 18
                color: isSelected ? Qt.alpha(theme.primary, 0.22) : ovHover.containsMouse ? theme.hover : theme.card
                border.width: isSelected ? 2 : 1
                border.color: isSelected ? theme.primary : Qt.alpha(theme.dim, 0.16)
                clip: true
                Image {
                    x: 8; y: 8; width: parent.width - 16; height: 86
                    source: view.visible && view.tabMode === 0 ? ("image://windows/thumb/" + systemBridge.icon(index) + "?" + view.thumbRev) : ""
                    fillMode: Image.PreserveAspectFit; asynchronous: true; smooth: true
                }
                MouseArea {
                    id: ovHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: { panel.hide(); systemBridge.activate(index) }
                }
                Row {
                    x: 8; y: 98; width: parent.width - 16; height: 34; spacing: 4
                    Image { width: 18; height: 18; anchors.verticalCenter: parent.verticalCenter; source: "image://windows/" + systemBridge.icon(index); asynchronous: true }
                    Label {
                        width: parent.width - 78; anchors.verticalCenter: parent.verticalCenter
                        text: modelData; font.pixelSize: 12; color: isSelected ? theme.primary : theme.text
                    }
                    Action {
                        width: 26; height: 26; glyph: "vertical_align_top"; base: theme.hover
                        hint: "Сделать главным"; onClicked: systemBridge.promoteMaster(index)
                    }
                    Action {
                        width: 26; height: 26; chosen: isFloating
                        glyph: isFloating ? "picture_in_picture" : "grid_view"
                        ink: theme.secondary; base: theme.hover; hint: "Плавающее окно"
                        onClicked: systemBridge.toggleFloat(index)
                    }
                }
            }
        }
    }

    // Tab 1: Detailed Window List with Move-to-Desktop & Always-Float Rule button
    ListView {
        id: openWindows
        visible: view.tabMode === 1
        anchors { left: parent.left; right: parent.right; top: headerCol.bottom; bottom: parent.bottom; margins: 16; topMargin: 10 }
        clip: true; spacing: 6; model: systemBridge.windows
        displaced: Transition { Motion { properties: "y"; kind: Motion.Standard } }
        Label { visible: !openWindows.count; text: "Нет открытых окон"; color: theme.dim; anchors.centerIn: parent }
        delegate: Rectangle {
            id: row
            required property int index
            required property var modelData
            width: openWindows.width; height: 74; radius: 20
            readonly property bool isFloating: { view.revision; modelData; return systemBridge.floating(index) }
            readonly property int deskCount: Math.min(5, Math.max(1, services.state.count || 1))
            color: index === systemBridge.selected ? Qt.alpha(theme.primary, 0.22) : hover.containsMouse ? theme.hover : theme.card
            border.width: index === systemBridge.selected ? 1.5 : 0
            border.color: theme.primary
            MouseArea { id: hover; hoverEnabled: true; anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { panel.hide(); systemBridge.activate(index) } }
            Image { x: 12; y: 12; width: 24; height: 24; source: "image://windows/" + systemBridge.icon(index); asynchronous: true }
            Label {
                x: 44; y: 12; width: parent.width - 154; height: 24
                font.pixelSize: 13; font.weight: Font.DemiBold
                color: index === systemBridge.selected ? theme.primary : theme.text
                text: modelData
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 8; y: 8; spacing: 4
                Action {
                    width: 30; height: 30; glyph: "vertical_align_top"; base: theme.hover
                    hint: "На главную позицию"; onClicked: systemBridge.promoteMaster(index)
                }
                Action {
                    width: 30; height: 30; glyph: "rule"; base: theme.hover; ink: theme.tertiary
                    hint: "Всегда плавающее для этого приложения"
                    onClicked: {
                        const exe = systemBridge.windowExe(index) || modelData
                        tiler.addRule(exe, "float")
                        bar.addEvent("Правило: " + exe + " → плавающее")
                    }
                }
                Action {
                    width: 30; height: 30; chosen: row.isFloating
                    glyph: row.isFloating ? "picture_in_picture" : "grid_view"
                    ink: theme.secondary; base: theme.hover; hint: "Плавающее окно"
                    onClicked: systemBridge.toggleFloat(index)
                }
            }
            // Move window to virtual desktop 1..N
            Row {
                x: 44; y: 42; spacing: 4
                Label { text: "Стол:"; font.pixelSize: 11; color: theme.dim; height: 24 }
                Repeater {
                    model: row.deskCount
                    Action {
                        required property int index
                        width: 24; height: 24; base: theme.hover
                        caption: String(index + 1)
                        hint: "Переместить на стол " + (index + 1)
                        onClicked: systemBridge.moveWindowToDesktop(row.index, index)
                    }
                }
            }
        }
    }

    // Tab 2: Per-app Window Rules editor
    Item {
        visible: view.tabMode === 2
        anchors { left: parent.left; right: parent.right; top: headerCol.bottom; bottom: parent.bottom; margins: 16; topMargin: 10 }
        Rectangle {
            id: ruleInputBox
            width: parent.width; height: 42; radius: 21; color: theme.card
            TextInput {
                id: ruleInput
                x: 16; width: parent.width - 118; anchors.verticalCenter: parent.verticalCenter
                color: theme.text; font.pixelSize: 14; clip: true; selectByMouse: true
                Label { visible: !ruleInput.text; text: "Имя .exe или заголовка (напр. Calc)"; color: theme.dim; font.pixelSize: 13 }
                onAccepted: if (text.trim()) { tiler.addRule(text.trim(), "float"); clear() }
            }
            Action {
                anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                height: 34; caption: "Float"; chosen: true
                onClicked: if (ruleInput.text.trim()) { tiler.addRule(ruleInput.text.trim(), "float"); ruleInput.clear() }
            }
        }
        ListView {
            anchors { left: parent.left; right: parent.right; top: ruleInputBox.bottom; bottom: parent.bottom; topMargin: 8 }
            clip: true; spacing: 6
            model: tiler.rules
            Label { visible: !parent.count; anchors.centerIn: parent; color: theme.dim; text: "Нет правил для приложений" }
            delegate: Rectangle {
                required property var modelData
                width: ListView.view.width; height: 46; radius: 16; color: theme.card
                Icon { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "picture_in_picture"; color: theme.secondary; font.pixelSize: 18 }
                Label { x: 42; width: parent.width - 120; anchors.verticalCenter: parent.verticalCenter; text: modelData.match; font.pixelSize: 14 }
                Label { anchors.right: delBtn.left; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: modelData.action; font.pixelSize: 12; color: theme.dim }
                Action {
                    id: delBtn; anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                    width: 32; height: 32; glyph: "delete"; ink: theme.danger
                    onClicked: tiler.removeRule(modelData.match)
                }
            }
        }
    }
}
