import QtQuick

Item {
    id: view
    property bool bt: false
    readonly property var result: bt ? radios.bluetooth : radios.wifi
    readonly property bool hasPowerState: view.result.enabled !== undefined
    readonly property bool powerOn: view.result.enabled !== false
    property string selected: ""
    function scan() {
        secret.clear()
        selected=""
        if (radios.busy) { pendingPage=bt?2:1; return }
        pendingPage=-1
        radios.request(bt,"","")
    }
    function settings() { systemBridge.settings(bt ? "bluetooth" : "network-status") }
    property int pendingPage: -1
    Connections {
        target:radios
        function onChanged() {
            if (!radios.busy && view.visible && view.pendingPage>=0) {
                view.pendingPage=-1
                view.scan()
            }
        }
    }
    onBtChanged: { secret.clear(); selected="" }
    onVisibleChanged: if (!visible) { secret.clear(); selected="" }
    Row {
        id: toolbar
        spacing: 8
        Action {
            visible: view.hasPowerState
            caption: view.powerOn ? "Вкл." : "Выкл."
            glyph: view.bt ? (view.powerOn ? "bluetooth" : "bluetooth_disabled") : (view.powerOn ? "wifi" : "wifi_off")
            chosen: view.powerOn; enabled: !radios.busy; base: theme.hover
            onClicked: radios.togglePower(view.bt, !view.powerOn)
        }
        Action {
            caption: radios.busy ? "Поиск…" : "Обновить"
            glyph: "refresh"; chosen: true; enabled: !radios.busy; onClicked: view.scan()
        }
        Action { caption:"Параметры Windows"; glyph:"open_in_new"; base:theme.hover; onClicked:view.settings() }
    }
    Label {
        y: 52; width:parent.width; color:theme.dim; font.pixelSize:13
        text: radios.busy ? "Ожидаем ответ Windows…" : view.result.status ||
              (view.bt ? "Bluetooth Classic и BLE · заряд по данным Windows" : "WPA2/WPA3 · пароли новых сетей не сохраняются")
    }
    Rectangle {
        id: auth
        y: 82; width: parent.width; height: visible ? 60 : 0; visible: !!view.selected
        radius: 22; color:theme.hover
        function connectNetwork() {
            if (secret.text.length<8 || radios.busy) return
            radios.request(false,view.selected,secret.text)
            secret.clear()
            view.selected=""
        }
        TextInput {
            id:secret
            x:18; width:parent.width-198; anchors.verticalCenter:parent.verticalCenter
            color:theme.text; font.pixelSize:16; echoMode:TextInput.Password
            clip:true; maximumLength:63; onAccepted:auth.connectNetwork()
            Label { visible: !secret.text; text:"Пароль WPA2/WPA3 · от 8 символов"; color:theme.dim }
        }
        Action { anchors.right:parent.right; anchors.rightMargin:12; anchors.verticalCenter:parent.verticalCenter
            caption:"Подключить"; chosen:true; enabled:secret.text.length>=8; onClicked:auth.connectNetwork() }
    }
    ListView {
        id: list
        y: 82 + auth.height + (auth.visible ? 10 : 0)
        width:parent.width; height:Math.max(0,parent.height-y)
        model: view.result.rows || []
        spacing:6; clip:true; boundsBehavior:Flickable.StopAtBounds
        delegate: Rectangle {
            id: row
            required property var modelData
            width:list.width; height:74; radius:24
            color: modelData.active ? Qt.alpha(theme.primary,0.17) : theme.bg
            Icon {
                x:18; anchors.verticalCenter:parent.verticalCenter
                text:view.bt ? (row.modelData.active ? "bluetooth_connected":"bluetooth") :
                    row.modelData.level>65?"wifi":row.modelData.level>35?"wifi_2_bar":"wifi_1_bar"
                color:row.modelData.active ? theme.primary : theme.secondary; font.pixelSize:26
            }
            Column {
                x:62; width:parent.width-290; spacing:4; anchors.verticalCenter:parent.verticalCenter
                Label { width:parent.width; text:row.modelData.name; font.pixelSize:16; font.weight:Font.DemiBold }
                Label {
                    width:parent.width; font.pixelSize:13; color:theme.dim
                    text:row.modelData.detail + (row.modelData.level>=0 ?
                        " · "+(view.bt?"Заряд ":"Сигнал ")+row.modelData.level+"%" : "")
                }
            }
            Row {
                anchors.right:parent.right; anchors.rightMargin:14; anchors.verticalCenter:parent.verticalCenter; spacing:6
                Action {
                    visible: (!view.bt && !!row.modelData.saved) || (view.bt && !!row.modelData.paired && !row.modelData.ble)
                    width: 36; height: 36; glyph: "delete"; ink: theme.danger; base: theme.hover
                    enabled: !radios.busy; hint: view.bt ? "Удалить устройство" : "Забыть сеть"
                    onClicked: radios.forget(view.bt, row.modelData.id)
                }
                Action {
                    caption: view.bt && row.modelData.active ? "Управление" : row.modelData.external ? "В Windows" :
                        row.modelData.active ? "Отключить" : view.bt && !row.modelData.paired ? "Сопряжение" : "Подключить"
                    enabled: !radios.busy; base:theme.hover; chosen:!row.modelData.active && !row.modelData.external
                    onClicked: {
                        secret.clear()
                        view.selected=""
                        if (row.modelData.external || (view.bt && row.modelData.active)) view.settings()
                        else if (row.modelData.password) { view.selected=row.modelData.id; secret.forceActiveFocus() }
                        else radios.request(view.bt,(!view.bt && row.modelData.active ? "disconnect:" : "")+row.modelData.id,"")
                    }
                }
            }
        }
    }
}
