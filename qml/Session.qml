import QtQuick

Item {
    id: root
    property string pending: ""
    property string label: ""
    Row {
        anchors.centerIn: parent; spacing: 8; visible: !root.pending
        Repeater {
            model: ["lock","logout","hibernate","restart","shutdown","close"]
            Column {
                spacing: 12
                Action {
                    width: 74; height: 74
                    base: theme.card
                    ink: [theme.primary,theme.primary,theme.secondary,theme.tertiary,theme.danger,theme.dim][index]
                    glyph: ["lock","logout","bedtime","restart_alt","power_settings_new","close"][index]
                    hint: title.text
                    onClicked: {
                        if(modelData === "close") Qt.quit()
                        else if(modelData === "lock") { panel.hide(); systemBridge.lock() }
                        else { root.label = ["","Выйти из Windows?","Перевести компьютер в гибернацию?","Перезагрузить компьютер?","Выключить компьютер?"][index]; root.pending = modelData }
                    }
                }
                Label {
                    id: title; anchors.horizontalCenter: parent.horizontalCenter; font.pixelSize: 12
                    text: ["Блокировка","Выйти","Гибернация","Перезапуск","Выключить","Закрыть"][index]
                }
            }
        }
    }
    Column {
        visible: !!root.pending; anchors.centerIn: parent; spacing: 20
        Label { anchors.horizontalCenter: parent.horizontalCenter; text: root.label; font.pixelSize: 20 }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter; spacing: 12
            Action { caption: "Отмена"; base: theme.card; onClicked: root.pending="" }
            Action { caption: "Подтвердить"; chosen: true; ink: theme.danger; onClicked: { panel.hide(); services.session(root.pending); root.pending="" } }
        }
    }
}
