import QtQuick

Item {
    id: root
    function reset() {
        query.clear()
        list.currentIndex = 0
        list.positionViewAtBeginning()
        query.forceActiveFocus()
    }
    function run(i) {
        if (i < 0 || i >= list.count) return
        if (systemBridge.launch(list.model[i].index)) panel.hide()
        else errorText.visible = true
    }
    ListView {
        id: list
        anchors { top: parent.top; bottom: search.top; left: parent.left; right: parent.right; margins: 16 }
        model: systemBridge.search(query.text)
        clip: true; spacing: 4
        highlightMoveDuration: 130
        highlightFollowsCurrentItem: false
        delegate: Rectangle {
            width: list.width; height: 50; radius: 25
            color: ListView.isCurrentItem ? theme.primary : mouse.containsMouse ? theme.hover : "transparent"
            Behavior on color { ColorAnimation { duration: 100 } }
            Image {
                id: appIcon
                visible: !systemBridge.preview && status === Image.Ready
                asynchronous: true; smooth: true; width: 28; height: 28
                x: 12; anchors.verticalCenter: parent.verticalCenter
                source: !systemBridge.preview && root.visible ? "image://windows/app/" + modelData.index : ""
            }
            Icon {
                x: 14; anchors.verticalCenter: parent.verticalCenter
                visible: !appIcon.visible; text: "apps"; color: parent.ListView.isCurrentItem ? theme.bg : theme.primary
            }
            Label {
                x: 50; width: parent.width-96; anchors.verticalCenter: parent.verticalCenter
                text: modelData.name; color: parent.ListView.isCurrentItem ? theme.bg : theme.text
            }
            Icon { visible: parent.ListView.isCurrentItem; x: parent.width-38; anchors.verticalCenter: parent.verticalCenter; text: "keyboard_return"; color: theme.bg }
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
            Keys.onEscapePressed: panel.dismiss()
            onAccepted: root.run(list.currentIndex)
            Label { visible: !query.text && !query.preeditText; text: "Поиск приложений"; color: theme.dim; anchors.verticalCenter: parent.verticalCenter }
        }
        Action { x: parent.width - 47; y: 9; glyph: "close"; hint: "Закрыть"; onClicked: panel.hide() }
        Label { id: errorText; anchors.centerIn: parent; visible: false; text: "Ошибка запуска"; color: theme.danger; Timer { running: errorText.visible; interval: 1800; onTriggered: errorText.visible = false } }
    }
}
