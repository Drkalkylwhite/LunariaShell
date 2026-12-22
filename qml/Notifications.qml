import QtQuick

Item {
    id: center
    property bool confirm: false
    readonly property var collapsed: bar.notificationCollapsed
    property int filter: 0
    property string expanded: ""
    readonly property string todayKey: Qt.formatDate(bar.now, "yyyy-MM-dd")
    readonly property var all: Array.from(inbox.items).concat(bar.events)
    readonly property var groups: {
        const query = search.text.trim().toLowerCase()
        let map = new Map(), out = []
        const ordered = all.slice().sort((a, b) => (b.stamp || 0) - (a.stamp || 0))
        for (const n of ordered) {
            if ((filter === 1 && !n.system) || (filter === 2 && n.system)) continue
            const hay = ((n.app || "") + " " + (n.title || "") + " " + (n.detail || "")).toLowerCase()
            if (query && !hay.includes(query)) continue
            const appName = n.app || "Оболочка"
            if (!map.has(appName)) map.set(appName, [])
            map.get(appName).push(n)
        }
        map.forEach((items, app) => out.push({ app: app, items: items }))
        return out
    }
    function formatStamp(ms) {
        const d = new Date(ms || 0)
        return Qt.formatDate(d, "yyyy-MM-dd") === todayKey ? Qt.formatTime(d, "HH:mm") : Qt.formatDate(d, "dd.MM")
    }
    onVisibleChanged: {
        confirm = false
        expanded = ""
        if (visible) {
            search.clear()
            filter = 0
            scroll.contentY = 0
        }
    }

    Column {
        id: head
        x: 20; y: 20; width: parent.width - 40; spacing: 12
        Row {
            spacing: 8
            Label {
                width: head.width - 138; height: 38
                text: center.all.length ? ("Уведомления · " + center.all.length) : "Уведомления"
                font.pixelSize: 22; font.weight: Font.DemiBold
            }
            Action {
                glyph: services.state.banners ? "notifications_active" : "notifications_off"
                hint: "Баннеры оболочки"; base: theme.card
                onClicked: services.option("banners", !services.state.banners)
            }
            Action { glyph: "tune"; hint: "Управление"; base: theme.card; onClicked: bar.showPage("controls") }
            Action { glyph: "close"; hint: "Закрыть"; base: theme.card; onClicked: panel.dismiss() }
        }
        Rectangle {
            width: parent.width; height: 44; color: theme.card; radius: 22
            Icon { x: 14; anchors.verticalCenter: parent.verticalCenter; text: "search"; font.pixelSize: 20 }
            TextInput {
                id: search; x: 44; width: parent.width - 90; anchors.verticalCenter: parent.verticalCenter
                color: theme.text; font.pixelSize: 15; clip: true; selectByMouse: true
                Label { visible: !search.text && !search.preeditText; text: "Поиск по уведомлениям"; color: theme.dim; anchors.verticalCenter: parent.verticalCenter }
                Keys.onEscapePressed: panel.dismiss()
            }
            Action { visible: !!search.text; x: parent.width - 42; y: 3; glyph: "close"; hint: "Очистить поиск"; onClicked: search.clear() }
        }
        Row {
            spacing: 6
            Repeater {
                model: ["Все", "Windows", "Оболочка"]
                Action {
                    caption: modelData; chosen: center.filter === index; base: theme.card
                    width: (head.width - 12) / 3; height: 36; onClicked: center.filter = index
                }
            }
        }
        Rectangle {
            visible: !!inbox.status
            width: parent.width; height: statusText.implicitHeight + 14; radius: 14
            color: Qt.alpha(theme.card, 0.75)
            Icon { x: 10; anchors.verticalCenter: parent.verticalCenter; text: "info"; font.pixelSize: 16; color: theme.dim }
            Label {
                id: statusText; x: 34; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 44; wrapMode: Text.WordWrap
                text: inbox.status; color: theme.dim; font.pixelSize: 12
            }
        }
    }

    Flickable {
        id: scroll
        anchors {
            left: parent.left; right: parent.right
            top: head.bottom; bottom: footer.top
            leftMargin: 20; rightMargin: 20; topMargin: 12; bottomMargin: 12
        }
        clip: true
        contentWidth: width
        contentHeight: groupsCol.implicitHeight
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: groupsCol
            width: scroll.width
            spacing: 12
            Repeater {
                model: center.groups
                Column {
                    id: groupBlock
                    required property var modelData
                    readonly property string appName: modelData.app
                    readonly property bool isCollapsed: !!center.collapsed[appName]
                    width: groupsCol.width
                    spacing: 6

                    // Group header
                    Rectangle {
                        width: parent.width; height: 34; radius: 14
                        color: groupHit.containsMouse ? theme.hover : "transparent"
                        Behavior on color { ColorAnimation { duration: 120 } }
                        Icon {
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            text: "expand_more"; font.pixelSize: 20; color: theme.primary
                            rotation: groupBlock.isCollapsed ? -90 : 0
                            Behavior on rotation { Motion { kind: Motion.Fast } }
                        }
                        Label {
                            x: 34; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 80; color: theme.primary
                            font.pixelSize: 14; font.weight: Font.DemiBold
                            text: groupBlock.appName
                        }
                        Rectangle {
                            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(24, badgeText.implicitWidth + 12); height: 22; radius: 11
                            color: theme.card
                            Label {
                                id: badgeText; anchors.centerIn: parent
                                text: groupBlock.modelData.items.length
                                font.pixelSize: 12; font.weight: Font.DemiBold; color: theme.primary
                            }
                        }
                        MouseArea {
                            id: groupHit; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                let next = Object.assign({}, center.collapsed)
                                next[groupBlock.appName] = !next[groupBlock.appName]
                                bar.notificationCollapsed = next
                            }
                        }
                    }

                    // Individual notification cards inside group
                    Column {
                        width: parent.width; spacing: 6
                        visible: !groupBlock.isCollapsed
                        Repeater {
                            model: groupBlock.modelData.items
                            Rectangle {
                                id: card
                                required property var modelData
                                readonly property bool hasDetail: !!(modelData.detail && modelData.detail.trim().length > 0)
                                readonly property bool open: center.expanded === modelData.key
                                width: parent.width
                                height: hasDetail ? (titleRow.height + detailText.implicitHeight + 28) : 54
                                radius: 20
                                color: cardHit.containsMouse ? theme.hover : theme.card
                                Behavior on color { ColorAnimation { duration: 120 } }

                                Icon {
                                    x: 14
                                    y: card.hasDetail ? 15 : Math.round((parent.height - height) / 2)
                                    text: card.modelData.system ? "notifications" : "auto_awesome"
                                    font.pixelSize: 20; color: theme.tertiary
                                }
                                Item {
                                    id: titleRow
                                    x: 44
                                    y: card.hasDetail ? 13 : Math.round((parent.height - height) / 2)
                                    width: parent.width - 90
                                    height: 22
                                    Label {
                                        anchors.left: parent.left; anchors.right: stampLabel.left; anchors.rightMargin: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        color: theme.text; font.pixelSize: 14; font.weight: Font.DemiBold
                                        text: card.modelData.title || ""
                                    }
                                    Label {
                                        id: stampLabel
                                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                        color: theme.dim; font.pixelSize: 12
                                        text: center.formatStamp(card.modelData.stamp)
                                    }
                                }
                                Label {
                                    id: detailText
                                    visible: card.hasDetail
                                    x: 44; y: 39; width: parent.width - 90
                                    color: theme.dim; font.pixelSize: 13
                                    wrapMode: Text.Wrap
                                    maximumLineCount: card.open ? 24 : 2
                                    text: card.modelData.detail || ""
                                }
                                MouseArea {
                                    id: cardHit; anchors.fill: parent; hoverEnabled: true
                                    cursorShape: card.hasDetail ? Qt.PointingHandCursor : Qt.ArrowCursor
                                    onClicked: if (card.hasDetail) center.expanded = card.open ? "" : card.modelData.key
                                }
                                Action {
                                    x: parent.width - 42
                                    y: card.hasDetail ? 8 : Math.round((parent.height - height) / 2)
                                    glyph: "close"; ink: theme.dim
                                    hint: "Удалить уведомление"
                                    onClicked: {
                                        if (card.modelData.system) inbox.remove(card.modelData.key)
                                        else bar.events = bar.events.filter(n => n.key !== card.modelData.key)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Column {
            visible: center.groups.length === 0
            anchors.centerIn: parent; spacing: 12
            Icon { anchors.horizontalCenter: parent.horizontalCenter; text: "notifications_none"; font.pixelSize: 46; color: theme.dim }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter
                text: search.text ? "Ничего не найдено" : "Нет уведомлений"
                color: theme.dim
            }
        }
    }

    Column {
        id: footer
        x: 20; anchors.bottom: parent.bottom; anchors.bottomMargin: 18
        width: parent.width - 40; spacing: 8
        Label {
            visible: center.confirm
            text: "Очистить все карточки, включая Windows?"
            font.pixelSize: 13; color: theme.danger
        }
        Row {
            spacing: 8
            Action {
                width: footer.width - 136; glyph: center.confirm ? "undo" : "open_in_new"; base: theme.card
                caption: center.confirm ? "Отмена" : "Центр Windows"
                onClicked: {
                    if (center.confirm) center.confirm = false
                    else { panel.hide(); services.shortcut("notifications") }
                }
            }
            Action {
                width: 128; caption: center.confirm ? "Удалить" : "Очистить"; ink: theme.danger; base: theme.card
                chosen: center.confirm; enabled: center.all.length > 0
                onClicked: {
                    if (!center.confirm) { center.confirm = true; return }
                    inbox.clear(); bar.events = []; center.confirm = false
                }
            }
        }
        Action {
            visible: inbox.packaged && !systemBridge.preview
            width: parent.width; chosen: !inbox.connected
            caption: inbox.connected ? "Отключить уведомления Windows" : "Разрешить доступ к уведомлениям"
            onClicked: inbox.connected ? inbox.disconnectListener() : inbox.request()
        }
    }
}
