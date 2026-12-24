import QtQuick

Item {
    id: view
    property int tabMode: Math.min(1, bar.windowTabMode) // 0=Overview thumbnails, 1=List
    onTabModeChanged: bar.windowTabMode = tabMode
    objectName: "windowOverview"
    property alias query: search.text
    property int deskFilter: 0 // 0=All, 1=Current, 2=Other
    readonly property int currentDesktop: services.state.current ?? -1
    property var desktopSnapshot: ({})
    function refreshDesktops() {
        const next = systemBridge.windowDesktops()
        if (JSON.stringify(next) !== JSON.stringify(desktopSnapshot))
            desktopSnapshot = next
    }
    function desktopOf(handle) { return desktopSnapshot[handle] ?? -1 }
    function desktopLabel(handle) {
        const desktop = desktopOf(handle)
        return desktop >= 0 ? "Стол " + (desktop + 1) : "Стол неизвестен"
    }
    Timer {
        interval: 1200; repeat: true
        running: view.visible && panel.visible && panel.page === "windows"
        onTriggered: view.refreshDesktops()
    }
    Connections {
        target: systemBridge
        function onWindowsChanged() { if (view.visible && panel.visible) view.refreshDesktops() }
    }
    onCurrentDesktopChanged: if (visible && panel.visible) refreshDesktops()
    onDeskFilterChanged: selectedHandle = ""
    readonly property var matches: {
        const words = query.toLowerCase().trim().split(/\s+/)
        return Array.from(systemBridge.windows, (title, slot) => ({
            title, slot, handle: systemBridge.icon(slot)
        })).filter(row => {
            const desktop = desktopOf(row.handle)
            const desktopMatch = deskFilter === 0 || (currentDesktop >= 0 &&
                (deskFilter === 1 ? desktop === currentDesktop : desktop >= 0 && desktop !== currentDesktop))
            return desktopMatch && words.every(word => row.title.toLowerCase().includes(word))
        })
    }
    property string selectedHandle: ""
    readonly property int cursor: {
        const chosen = matches.findIndex(row => row.handle === selectedHandle)
        if (chosen >= 0) return chosen
        const active = matches.findIndex(row => row.slot === systemBridge.selected)
        return active >= 0 ? active : matches.length ? 0 : -1
    }
    readonly property int selectedSlot: matches[cursor]?.slot ?? -1
    property int thumbRev: 0
    property string feedback: ""
    property bool failed: false
    Timer { id: clearFeedback; interval: 3500; onTriggered: view.feedback = "" }
    function choose(delta) {
        if (!matches.length) return
        const target = Math.max(0, Math.min(matches.length-1, cursor+delta))
        selectedHandle = matches[target].handle
    }
    function activateWindow(item) {
        if (!item || systemBridge.icon(item.slot) !== item.handle) return
        systemBridge.activate(item.slot)
        panel.hide()
    }
    function transfer(item, desktop) {
        selectedHandle = item.handle
        failed = systemBridge.icon(item.slot) !== item.handle ||
                 !systemBridge.moveWindowToDesktop(item.slot, desktop)
        if (!failed) refreshDesktops()
        feedback = failed ? "Windows не разрешила перенос. Попробуйте Win+Tab" :
                   "Окно перенесено на стол " + (desktop+1)
        clearFeedback.restart()
    }
    onQueryChanged: { selectedHandle = ""; feedback = "" }
    Component.onCompleted: { refreshDesktops(); search.forceActiveFocus() }
    onVisibleChanged: if (visible) { refreshDesktops(); thumbRev++ }
    Column {
        id: headerCol
        x: 18; y: 16; width: parent.width - 36; spacing: 8
        Action {
            width: parent.width; glyph: "desktop_windows"; caption: "Рабочие столы"; base: theme.card
            onClicked: { panel.hide(); services.shortcut("tasks") }
        }
        Rectangle {
            width: parent.width; height: 44; radius: 22; color: theme.card
            border.width: 1
            border.color: search.activeFocus ? Qt.alpha(theme.primary,0.65) : theme.hover
            Icon { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "search" }
            TextInput {
                id: search
                x: 46; width: parent.width-100; anchors.verticalCenter: parent.verticalCenter
                color: theme.text; font.pixelSize: 15; clip: true; selectByMouse: true
                Label { visible: !search.text && !search.preeditText; text: "Поиск по заголовку окна"; color: theme.dim }
                Keys.onUpPressed: view.choose(view.tabMode ? -1 : -2)
                Keys.onDownPressed: view.choose(view.tabMode ? 1 : 2)
                Keys.onLeftPressed: event => { if (!text) view.choose(-1); else event.accepted=false }
                Keys.onRightPressed: event => { if (!text) view.choose(1); else event.accepted=false }
                Keys.onTabPressed: view.tabMode = 1-view.tabMode
                onAccepted: view.activateWindow(view.matches[view.cursor])
            }
            Action {
                x: parent.width-42; y: 3; visible: !!search.text; glyph: "close"; hint: "Очистить поиск"
                onClicked: { search.clear(); search.forceActiveFocus() }
            }
        }
        Row {
            width: parent.width; spacing: 6
            Repeater {
                model: [
                    { label: "Обзор", icon: "view_module" },
                    { label: "Список", icon: "view_list" }
                ]
                Action {
                    required property int index
                    required property var modelData
                    width: (parent.width - 6) / 2; height: 34; base: theme.card
                    chosen: view.tabMode === index
                    glyph: modelData.icon; caption: modelData.label
                    onClicked: { view.tabMode = index; search.forceActiveFocus(); if (index === 0) view.thumbRev++ }
                }
            }
        }
        Row {
            width: parent.width; spacing: 6
            Repeater {
                model: ["Все столы", "Этот стол", "Другие"]
                Action {
                    required property int index
                    required property string modelData
                    width: (parent.width - 12) / 3; height: 32; base: theme.card
                    chosen: view.deskFilter === index
                    caption: modelData
                    enabled: index === 0 || view.currentDesktop >= 0
                    onClicked: { view.deskFilter = index; search.forceActiveFocus() }
                }
            }
        }
    }

    Label {
        id: status
        x:18; width:parent.width-36; y:headerCol.y+headerCol.height+8; height:20
        text: view.feedback || ("Окон " + view.matches.length + " из " + systemBridge.windows.length + "    ·    Tab  сменить вид    ·    Enter  открыть")
        color: view.feedback ? (view.failed ? theme.danger : theme.primary) : theme.dim
        font.pixelSize: 13
    }

    // Tab 0: Window Overview Grid with live thumbnails
    GridView {
        id: overviewGrid
        visible: view.tabMode === 0
        anchors { left: parent.left; right: parent.right; top: status.bottom; bottom: parent.bottom; margins: 16; topMargin: 10 }
        clip: true
        cellWidth: Math.floor(width / 2)
        cellHeight: 146
        model: view.matches
        currentIndex: view.cursor
        Label { visible: !overviewGrid.count; text: view.query.trim() || view.deskFilter ? "Нет совпадений" : "Нет открытых окон"; color: theme.dim; anchors.centerIn: parent }
        delegate: Item {
            required property int index
            required property var modelData
            width: overviewGrid.cellWidth; height: overviewGrid.cellHeight
            readonly property bool isSelected: index === view.cursor
            Rectangle {
                anchors.fill: parent; anchors.margins: 4; radius: 18
                color: isSelected ? Qt.alpha(theme.primary, 0.22) : ovHover.containsMouse ? theme.hover : theme.card
                border.width: isSelected ? 2 : 1
                border.color: isSelected ? theme.primary : Qt.alpha(theme.dim, 0.16)
                clip: true
                Image {
                    x: 8; y: 8; width: parent.width - 16; height: 86
                    source: view.visible && view.tabMode === 0 ? ("image://windows/thumb/" + modelData.handle + "?" + view.thumbRev) : ""
                    fillMode: Image.PreserveAspectFit; asynchronous: true; smooth: true
                }
                MouseArea {
                    id: ovHover; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: view.activateWindow(modelData)
                }
                Row {
                    x: 8; y: 98; width: parent.width - 16; height: 34; spacing: 4
                    Image { width: 18; height: 18; anchors.verticalCenter: parent.verticalCenter; source: "image://windows/" + modelData.handle; asynchronous: true }
                    Label {
                        width: parent.width - 24; anchors.verticalCenter: parent.verticalCenter
                        text: modelData.title; font.pixelSize: 12; color: isSelected ? theme.primary : theme.text
                    }
                }
                Label {
                    x: 8; y: 8; height: 19; width: Math.min(115, implicitWidth + 12)
                    horizontalAlignment: Text.AlignHCenter; color: theme.text; font.pixelSize: 10
                    text: view.desktopLabel(modelData.handle)
                    Rectangle { anchors.fill: parent; radius: 8; color: theme.card; z: -1 }
                }
            }
        }
    }

    // Tab 1: Detailed Window List with native Move-to-Desktop
    ListView {
        id: openWindows
        visible: view.tabMode === 1
        anchors { left: parent.left; right: parent.right; top: status.bottom; bottom: parent.bottom; margins: 16; topMargin: 10 }
        clip: true; spacing: 6; model: view.matches
        currentIndex: view.cursor
        displaced: Transition { Motion { properties: "y"; kind: Motion.Standard } }
        Label { visible: !openWindows.count; text: view.query.trim() || view.deskFilter ? "Нет совпадений" : "Нет открытых окон"; color: theme.dim; anchors.centerIn: parent }
        delegate: Rectangle {
            id: row
            required property int index
            required property var modelData
            width: openWindows.width; height: 74; radius: 20
            readonly property int deskCount: Math.max(1, services.state.count || 1)
            color: index === view.cursor ? Qt.alpha(theme.primary, 0.22) : hover.containsMouse ? theme.hover : theme.card
            border.width: index === view.cursor ? 1.5 : 0
            border.color: theme.primary
            MouseArea { id: hover; hoverEnabled: true; anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: view.activateWindow(modelData) }
            Image { x: 12; y: 12; width: 24; height: 24; source: "image://windows/" + modelData.handle; asynchronous: true }
            Label {
                x: 44; y: 12; width: parent.width - 56; height: 24
                font.pixelSize: 13; font.weight: Font.DemiBold
                color: index === view.cursor ? theme.primary : theme.text
                text: modelData.title
            }
            readonly property int desktop: view.desktopOf(modelData.handle)
            Label { x:44; y:41; height:26; text:row.desktop < 0 ? "Стол ?" : "Стол"; color:theme.dim; font.pixelSize:12 }
            ListView {
                x:84; y:39; width:parent.width-96; height:30
                clip:true; orientation:ListView.Horizontal; spacing:4
                model:row.deskCount
                currentIndex:row.desktop
                delegate:Action {
                    required property int index
                    width:32; height:28; base:theme.hover
                    chosen:index===row.desktop
                    caption:String(index+1)
                    hint:chosen ? "Текущий стол" : "Переместить на стол " + (index+1)
                    onClicked: if (!chosen) view.transfer(row.modelData,index)
                }
            }
        }
    }
}
