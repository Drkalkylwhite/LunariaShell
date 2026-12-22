import QtQuick

Item {
    id: trayPage
    Row {
        x: 18; y: 16; spacing: 10
        Label { width: 236; height: 40; font.pixelSize: 22; text: "Системный трей" }
        Action { glyph: "sort_by_alpha"; chosen: !!services.state.traySort; hint: "По алфавиту"; onClicked: services.option("traySort", !services.state.traySort) }
        Action { glyph: "refresh"; base: theme.card; hint: "Обновить без показа Windows"; onClicked: trayBridge.refresh(true) }
        Action { glyph: "settings"; base: theme.card; hint: "Панель задач"; onClicked: { panel.hide(); systemBridge.settings("taskbar") } }
    }
    Label { x: 18; y: 65; width: parent.width-36; color: theme.dim; font.pixelSize: 13; text: trayBridge.incomplete ? "Последний список; обновление через Windows" : "Щелчок — открыть, правый — меню"; wrapMode: Text.Wrap }
    ListView {
        id: view
        anchors.fill: parent; anchors.margins: 18; anchors.topMargin: 100; anchors.bottomMargin: 72
        clip: true; spacing: 5
        model: Array.from(trayBridge.items).map((item,i)=>Object.assign({slot:i},item)).sort((a,b)=>{
            const i=bar.pinnedKeys.indexOf(a.key), j=bar.pinnedKeys.indexOf(b.key)
            if (i>=0 || j>=0) return (i<0?999:i)-(j<0?999:j)
            return services.state.traySort ? a.title.localeCompare(b.title) : a.slot-b.slot
        })
        Label { anchors.centerIn: parent; text: trayBridge.busy ? "Получение значков…" : "Нет доступных значков"; visible: !view.count }
        delegate: Rectangle {
            width: view.width; height: 52; radius: 24
            color: area.containsMouse ? theme.hover : theme.card
            Behavior on color { ColorAnimation { duration: 130 } }
            Image { id: picture; x: 14; y: 14; width: 24; height: 24; source: modelData.image }
            Icon { visible: picture.status!==Image.Ready; x: 14; y: 14; text: ["apps","lan","volume_up","schedule"][index%4] }
            Label { x: 54; width: parent.width-(bar.pinnedKeys.includes(modelData.key)?198:126); height: 52; text: modelData.title }
            Icon { x: parent.width-70; y: 16; color: theme.dim; text: modelData.hidden ? "expand_less" : "arrow_outward"; font.pixelSize: 17 }
            MouseArea {
                id: area; anchors.fill: parent; hoverEnabled: true; enabled: !trayBridge.busy
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: mouse => { panel.hide(); trayBridge.activate(modelData.slot,mouse.button===Qt.RightButton) }
            }
            Row {
                visible: bar.pinnedKeys.includes(modelData.key)
                x: parent.width-144; y: 7
                Action { width:32; glyph:"arrow_upward"; enabled:bar.pinnedKeys.indexOf(modelData.key)>0; onClicked:bar.movePin(modelData.key,-1) }
                Action { width:32; glyph:"arrow_downward"; enabled:bar.pinnedKeys.indexOf(modelData.key)<bar.pinnedKeys.length-1; onClicked:bar.movePin(modelData.key,1) }
            }
            Action {
                x: parent.width-45; y: 7; glyph: "push_pin"
                hint: "Закрепить на панели"
                chosen: bar.pinnedKeys.includes(modelData.key)
                onClicked: bar.togglePin(modelData.key)
            }
        }
    }
    Action {
        anchors.horizontalCenter: parent.horizontalCenter; y: parent.height-56
        width: 384; base: theme.card; glyph: "refresh"; caption: "Обновить список из Windows"
        hint: "При явном обновлении Windows может показать системный трей"
        onClicked: trayBridge.refreshInteractive(true)
    }
}
