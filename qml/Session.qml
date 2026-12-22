import QtQuick

Item {
    id: root
    property string pending: ""
    property string label: ""
    readonly property var actions: ["logout","shutdown","lock","hibernate","restart","close"]
    readonly property var captions: ["Выйти","Выключить","Блокировка","Гибернация","Перезапуск","Закрыть"]
    onVisibleChanged: if(visible && !pending) choices.itemAt(0)?.forceActiveFocus()
    function choose(i) {
        const action=actions[i]
        if(action==="close") Qt.quit()
        else if(action==="lock") { panel.hide(); systemBridge.lock() }
        else {
            label=["Выйти из Windows?","Выключить компьютер?","","Перейти в гибернацию?","Перезагрузить компьютер?"][i]
            pending=action
        }
    }
    Column {
        id: stack
        spacing: 16
        width: 80; height: 560
        anchors.centerIn: parent
        scale: Math.min(1,(parent.height-24)/height)
        visible: !root.pending
        Repeater {
            id: choices
            model: root.actions
            Rectangle {
                id: choice
                width: 80; height: 80
                readonly property bool highlighted: pick.containsMouse || activeFocus
                color: highlighted ? theme.primary : theme.card
                radius: pick.pressed ? 12 : highlighted ? 28 : 20
                Behavior on radius { Motion { kind: Motion.Fast } }
                Behavior on color { ColorAnimation { duration: services.state.motion ? 150 : 0 } }
                scale: pick.pressed ? .92 : highlighted ? 1.07 : 1
                Behavior on scale { Motion { kind: Motion.Fast } }
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: root.captions[index]
                Accessible.onPressAction: root.choose(index)
                Keys.onReturnPressed: root.choose(index)
                Keys.onDownPressed: choices.itemAt((index+1)%6).forceActiveFocus()
                Keys.onUpPressed: choices.itemAt((index+5)%6).forceActiveFocus()
                Icon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 12; font.pixelSize: 32
                    text: ["logout","power_settings_new","lock","bedtime","restart_alt","close"][index]
                    color: choice.highlighted ? theme.bg : index===1 ? theme.danger : theme.primary
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 53; font.pixelSize: 11; text: root.captions[index]
                    color: choice.highlighted ? theme.bg : theme.text
                }
                MouseArea {
                    id: pick; anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                    hoverEnabled: true; onClicked: root.choose(index)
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
