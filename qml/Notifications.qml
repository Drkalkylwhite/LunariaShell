import QtQuick

Item {
    id: center
    property bool confirm: false
    property var collapsed: ({})
    property int filter: 0
    property string expanded: ""
    readonly property var all: Array.from(inbox.items).concat(bar.events)
    readonly property var rows: {
        const query = search.text.trim().toLowerCase()
        let groups = new Map(), out = []
        const ordered = all.slice().sort((a,b)=>b.stamp-a.stamp)
        for (const n of ordered) {
            if ((filter===1 && !n.system) || (filter===2 && n.system)) continue
            if (query && !(n.app+" "+n.title+" "+n.detail).toLowerCase().includes(query)) continue
            if (!groups.has(n.app)) groups.set(n.app,[])
            groups.get(n.app).push(n)
        }
        groups.forEach((list,name)=>{
            out.push({header:true,app:name,count:list.length})
            if (!collapsed[name]) out.push(...list)
        })
        return out
    }
    onVisibleChanged: { confirm=false; expanded=""; if(visible) {search.clear(); filter=0} }
    Column {
        id: head
        x: 22; y: 24; width: parent.width-44; spacing: 14
        Row {
            spacing: 8
            Label { width: head.width-138; height: 38; text: "Уведомления"; font.pixelSize: 24; font.weight: Font.DemiBold }
            Action {
                glyph: services.state.banners ? "notifications_active" : "notifications_off"
                hint: "Баннеры оболочки"; base: theme.card
                onClicked: services.option("banners",!services.state.banners)
            }
            Action { glyph: "tune"; hint: "Управление"; base: theme.card; onClicked: bar.showPage("controls") }
            Action { glyph: "close"; hint: "Закрыть"; base: theme.card; onClicked: panel.dismiss() }
        }
        Rectangle {
            width: parent.width; height: 46; color: theme.card; radius: 23
            Icon { x: 14; y: 12; text: "search" }
            TextInput {
                id: search; x: 48; width: parent.width-94; anchors.verticalCenter: parent.verticalCenter
                color: theme.text; font.pixelSize: 15; clip: true; selectByMouse: true
                Label { visible: !search.text; text: "Поиск по уведомлениям"; color: theme.dim }
                Keys.onEscapePressed: panel.dismiss()
            }
            Action { visible: !!search.text; x: parent.width-44; y: 4; glyph: "close"; onClicked: search.clear() }
        }
        Row {
            spacing: 6
            Repeater {
                model: ["Все","Windows","Оболочка"]
                Action {
                    caption: modelData; chosen: center.filter===index; base: theme.card
                    width: (head.width-12)/3; onClicked: center.filter=index
                }
            }
        }
        Label {
            width: parent.width; wrapMode: Text.WordWrap
            visible: !!inbox.status; text: inbox.status
            color: theme.dim; font.pixelSize: 13
        }
    }
    ListView {
        id: list
        populate: Transition {
            ParallelAnimation {
                NumberAnimation { property: "opacity"; from: 0; to: 1; duration: services.state.motion ? 170 : 0 }
                NumberAnimation { property: "x"; from: 22; to: 0; duration: services.state.motion ? 265 : 0; easing.type: Easing.OutCubic }
            }
        }
        anchors.fill: parent; anchors.margins: 20; anchors.topMargin: head.y+head.height+10; anchors.bottomMargin: footer.height+30
        clip: true; spacing: 6; model: center.rows
        displaced: Transition { NumberAnimation { property: "y"; duration: 230; easing.type: Easing.OutCubic } }
        Column {
            visible: !list.count; anchors.centerIn: parent; spacing: 14
            Icon { anchors.horizontalCenter: parent.horizontalCenter; text: "notifications_none"; font.pixelSize: 46; color: theme.dim }
            Label { anchors.horizontalCenter: parent.horizontalCenter; text: search.text ? "Ничего не найдено" : "Нет уведомлений"; color: theme.dim }
        }
        delegate: Item {
            id: card
            width: list.width
            readonly property var entry: modelData
            readonly property bool header: !!entry.header
            readonly property bool open: !header && center.expanded === entry.key
            height: header ? 38 : 54 + (entry.detail ? detail.height+6 : 0)
            Behavior on height { NumberAnimation { duration: services.state.motion ? 185 : 0; easing.type: Easing.OutCubic } }
            Rectangle {
                anchors.fill: parent; color: card.header ? "transparent" : hit.containsMouse ? theme.hover : theme.card
                radius: 22; clip: true
                Icon {
                    x: 12; y: card.header ? 8 : 16
                    text: card.header ? (center.collapsed[card.entry.app] ? "chevron_right" : "expand_more") : card.entry.system ? "notifications" : "auto_awesome"
                    color: card.header ? theme.primary : theme.tertiary
                }
                Label {
                    x: 46; y: card.header ? 8 : 16; width: parent.width-(card.header ? 60 : 146)
                    color: card.header ? theme.primary : theme.text; font.weight: Font.DemiBold
                    text: card.header ? card.entry.app+"   "+card.entry.count : card.entry.title
                }
                Label {
                    visible: !card.header; x: parent.width-98; y: 18; width: 54; color: theme.dim; font.pixelSize: 12
                    text: card.header ? "" : Qt.formatDateTime(new Date(card.entry.stamp),new Date(card.entry.stamp).toDateString()===bar.now.toDateString() ? "HH:mm" : "dd.MM")
                }
                Label {
                    id: detail; x: 46; y: 42; width: parent.width-68
                    color: theme.dim; text: card.entry.detail || ""; wrapMode: Text.Wrap
                    maximumLineCount: card.open ? 100 : 2; font.pixelSize: 14
                }
                MouseArea {
                    id: hit; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (card.header) {
                            let next = Object.assign({},center.collapsed)
                            next[card.entry.app] = !next[card.entry.app]
                            center.collapsed = next
                        } else center.expanded=card.open ? "" : card.entry.key
                    }
                }
                Action {
                    visible: !card.header; x: parent.width-42; y: 6; glyph: "close"; ink: theme.dim
                    hint: "Удалить уведомление"
                    onClicked: {
                        if (card.entry.system) inbox.remove(card.entry.key)
                        else bar.events=bar.events.filter(n=>n.key!==card.entry.key)
                    }
                }
            }
        }
    }
    Column {
        id: footer; x: 22; y: parent.height-height-20; width: parent.width-44; spacing: 8
        Label { visible: center.confirm; text: "Очистить все карточки, включая Windows?"; font.pixelSize: 14; color: theme.danger }
        Row {
            spacing: 8
            Action {
                width: footer.width-136; glyph: center.confirm ? "undo" : "open_in_new"; base: theme.card
                caption: center.confirm ? "Отмена" : "Центр Windows"
                onClicked: {
                    if (center.confirm) center.confirm=false
                    else { panel.hide(); services.shortcut("notifications") }
                }
            }
            Action {
                width: 128; caption: center.confirm ? "Удалить" : "Очистить"; ink: theme.danger; base: theme.card
                chosen: center.confirm; enabled: center.all.length>0
                onClicked: {
                    if (!center.confirm) { center.confirm=true; return }
                    inbox.clear(); bar.events=[]; center.confirm=false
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
