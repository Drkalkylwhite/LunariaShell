import QtQuick

Item {
    id: view
    property int revision: 0
    Connections {
        target: tiler
        function onChanged() { view.revision++ }
    }
    Column {
        x: 18; y: 18; spacing: 10
        Row {
            spacing: 8
            Action {
                width: 252; glyph: "auto_awesome_mosaic"; caption: tiler.enabled ? "Авторазмещение вкл." : "Авторазмещение выкл."
                chosen: tiler.enabled; base: theme.card
                onClicked: tiler.enabled = !tiler.enabled
            }
            Action { width: 124; glyph: "desktop_windows"; caption: "Столы"; base: theme.card; onClicked: { panel.hide(); services.shortcut("tasks") } }
        }
        Row {
            spacing: 6
            Repeater {
                model: ["Главное","Сетка","Колонки"]
                Action {
                    width: 124; base: theme.card; chosen: tiler.layout === index
                    glyph: ["view_quilt","grid_view","view_column"][index]
                    caption: modelData; onClicked: tiler.layout=index
                }
            }
        }
        Row {
            spacing: 6
            Action { glyph: "remove"; base: theme.card; hint: "Уменьшить отступ"; onClicked: tiler.gap=Math.max(0,tiler.gap-2) }
            Label { width: 62; height: 38; text: tiler.gap+" px"; horizontalAlignment: Text.AlignHCenter }
            Action { glyph: "add"; base: theme.card; hint: "Увеличить отступ"; onClicked: tiler.gap=Math.min(32,tiler.gap+2) }
            Action { caption: "Применить"; base: theme.card; onClicked: systemBridge.tile(false) }
            Action { caption: "Вернуть"; base: theme.card; onClicked: systemBridge.tile(true) }
        }
        Label { text: "Кнопка справа исключает окно из раскладки"; font.pixelSize: 13; color: theme.dim }
    }
    ListView {
        id: openWindows
        anchors.fill: parent; anchors.margins: 18; anchors.topMargin: 198
        clip: true; spacing: 5; model: systemBridge.windows
        add: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 180 } }
        displaced: Transition { NumberAnimation { property: "y"; duration: 240; easing.type: Easing.OutCubic } }
        Label { visible: !openWindows.count; text: "Нет открытых окон"; anchors.centerIn: parent }
        delegate: Rectangle {
            id: row
            width: openWindows.width; height: 52; radius: 26
            readonly property bool floating: { view.revision; modelData; return systemBridge.floating(index) }
            color: index === systemBridge.selected ? theme.primary : hover.containsMouse ? theme.hover : theme.card
            Image { x: 14; y: 12; width: 28; height: 28; source: "image://windows/"+systemBridge.icon(index); asynchronous: true }
            Label {
                anchors.fill: parent; anchors.leftMargin: 54; anchors.rightMargin: 56
                color: index === systemBridge.selected ? theme.bg : theme.text
                text: modelData
            }
            MouseArea { id: hover; hoverEnabled: true; anchors.fill: parent; onClicked: { panel.hide(); systemBridge.activate(index) } }
            Action {
                x: parent.width-46; y: 7; chosen: row.floating
                glyph: row.floating ? "picture_in_picture" : "grid_view"
                ink: theme.secondary; base: theme.hover; hint: "Плавающее окно"
                onClicked: systemBridge.toggleFloat(index)
            }
        }
    }
}
