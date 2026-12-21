import QtQuick

Item {
    id: dash
    property int offset: 0
    readonly property date first: new Date(bar.now.getFullYear(), bar.now.getMonth()+offset, 1)
    readonly property var ru: Qt.locale("ru_RU")
    onVisibleChanged: if (!visible) offset = 0

    readonly property var track: services.media
    readonly property var weather: services.weather

    Rectangle {
        x: 18; y: 14; width: 253; height: 72; radius: 32; color: theme.card
        Icon {
            x: 18; anchors.verticalCenter: parent.verticalCenter
            text: dash.weather.temperature_2m === undefined ? "partly_cloudy_day" : dash.weather.weather_code < 2 ? "sunny" : dash.weather.weather_code < 50 ? "cloud" : "rainy"
            font.pixelSize: 36; color: theme.secondary
        }
        Column {
            x: 68; anchors.verticalCenter: parent.verticalCenter; spacing: 2
            Label {
                font.pixelSize: 18; color: theme.secondary
                text: dash.weather.temperature_2m === undefined ? "Погода" : Math.round(dash.weather.temperature_2m)+"°C"
            }
            Label { width: 165; text: dash.weather.name || "Выберите город"; font.pixelSize: 13; color: theme.dim }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.page="weather" }
    }
    Rectangle {
        x: 281; y: 14; width: 363; height: 72; radius: 32; color: theme.card
        Rectangle {
            x: 10; y: 10; width: 52; height: 52; radius: 26; color: theme.primary
            Label { anchors.centerIn: parent; text: services.state.user.charAt(0).toUpperCase(); font.pixelSize: 24; color: theme.bg }
        }
        Column {
            x: 76; anchors.verticalCenter: parent.verticalCenter; spacing: 2
            Label { text: services.state.user; width: 215; font.pixelSize: 18 }
            Label { text: dash.ru.toString(bar.now,"dddd, d MMMM"); color: theme.dim; font.pixelSize: 13 }
        }
        Action { x: 307; y: 17; glyph: "settings"; hint: "Оформление"; base: theme.hover; onClicked: bar.showPage("style") }
    }
    Rectangle {
        x: 18; y: 96; width: 105; height: 312; radius: 28; color: theme.card
        Column {
            anchors.centerIn: parent; spacing: 4
            Repeater {
                model: ["HH","•••","mm"]
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: index === 1 ? modelData : Qt.formatTime(bar.now, modelData)
                    color: index === 1 ? theme.secondary : theme.primary
                    font.pixelSize: index === 1 ? 24 : 52; font.weight: Font.DemiBold
                }
            }
        }
    }
    Rectangle {
        x: 133; y: 96; width: 344; height: 312; radius: 26; color: theme.card
        Action { x: 14; y: 12; glyph: "chevron_left"; hint: "Предыдущий месяц"; onClicked: dash.offset-- }
        Action { x: 292; y: 12; glyph: "chevron_right"; hint: "Следующий месяц"; onClicked: dash.offset++ }
        Label {
            y: 12; height: 38; anchors.horizontalCenter: parent.horizontalCenter
            text: dash.ru.standaloneMonthName(dash.first.getMonth()) + " " + dash.first.getFullYear()
            font.pixelSize: 18; font.weight: Font.DemiBold
            MouseArea { anchors.fill: parent; onClicked: dash.offset = 0 }
        }
        Grid {
            x: 18; y: 55; columns: 7
            Repeater {
                model: ["Пн","Вт","Ср","Чт","Пт","Сб","Вс"]
                Label { width: 44; height: 30; horizontalAlignment: Text.AlignHCenter; color: theme.tertiary; text: modelData; font.pixelSize: 13 }
            }
            Repeater {
                model: 42
                Item {
                    width: 44; height: 36
                    property date day: new Date(dash.first.getFullYear(),dash.first.getMonth(),index+1-(dash.first.getDay()+6)%7)
                    property bool today: day.toDateString() === bar.now.toDateString()
                    Rectangle { anchors.centerIn: parent; width: 34; height: 34; radius: 17; color: theme.primary; visible: parent.today }
                    Label {
                        anchors.centerIn: parent; text: parent.day.getDate()
                        color: parent.today ? theme.bg : theme.text
                        opacity: parent.day.getMonth() === dash.first.getMonth() ? 1 : 0.32
                    }
                }
            }
        }
    }
    Rectangle {
        x: 487; y: 96; width: 157; height: 312; radius: 28; color: theme.card
        Column {
            anchors.centerIn: parent; spacing: 16
            Repeater {
                model: ["cpu","ram","disk"]
                Row {
                    spacing: 10
                    property color accent: [theme.primary,theme.secondary,theme.tertiary][index]
                    Item {
                        width: 66; height: 66
                        Canvas {
                            anchors.fill: parent
                            property int usage: bar.stats[modelData]
                            property color ink: parent.parent.accent
                            onInkChanged: requestPaint()
                            onUsageChanged: if(visible) requestPaint()
                            onVisibleChanged: if(visible) requestPaint()
                            onPaint: {
                                const ctx = getContext("2d")
                                ctx.reset(); ctx.lineWidth=6; ctx.lineCap="round"
                                ctx.strokeStyle=theme.hover; ctx.beginPath(); ctx.arc(33,33,28,0,Math.PI*2); ctx.stroke()
                                ctx.strokeStyle=ink; ctx.beginPath(); ctx.arc(33,33,28,-Math.PI/2,Math.PI*(usage/50-0.5)); ctx.stroke()
                            }
                        }
                        Label { anchors.centerIn: parent; text: bar.stats[modelData]+"%"; font.pixelSize: 13 }
                    }
                    Label { width: 42; height: 66; text: ["ЦП","ОЗУ","Диск"][index]; color: parent.accent; font.pixelSize: 14 }
                }
            }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.page="resources" }
    }
    Rectangle {
        x: 654; y: 14; width: 258; height: 394; radius: 42; color: theme.card
        Rectangle {
            x: 24; y: 22; width: 210; height: 210; radius: 105; color: theme.hover
            Repeater {
                model: 4
                Rectangle {
                    anchors.centerIn: parent
                    width: 188-index*20; height: width; radius: width/2; color: "transparent"
                    border.width: 1; border.color: Qt.alpha(theme.tertiary,0.22)
                }
            }
            Rectangle {
                width: 92; height: 92; radius: 46; color: theme.tertiary; anchors.centerIn: parent
                Icon { text: "music_note"; color: theme.bg; font.pixelSize: 48; anchors.centerIn: parent }
            }
            Image {
                anchors.fill: parent; fillMode: Image.PreserveAspectFit
                source: dash.track.cover || ""; asynchronous: true
            }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.page="music" }
        }
        Label { y: 248; x: 18; width: 222; text: dash.track.title || "Нет воспроизведения"; horizontalAlignment: Text.AlignHCenter; font.pixelSize: 17 }
        Label { y: 275; x: 18; width: 222; text: dash.track.artist || "Музыка"; horizontalAlignment: Text.AlignHCenter; color: theme.dim; font.pixelSize: 14 }
        Rectangle {
            x: 30; y: 305; width: 198; height: 5; radius: 3; color: theme.hover
            Rectangle {
                width: dash.track.duration > 0 ? Math.max(0,Math.min(1,dash.track.position/dash.track.duration))*parent.width : 0
                height: 5; radius: 3; color: theme.tertiary
            }
        }
        Row {
            y: 324; anchors.horizontalCenter: parent.horizontalCenter; spacing: 12
            Repeater {
                model: ["previous","play","next"]
                Action {
                    enabled: !!dash.track.title; chosen: index===1; width: index===1 ? 72 : 44; height: 46
                    glyph: ["skip_previous",dash.track.playing ? "pause" : "play_arrow","skip_next"][index]
                    onClicked: services.play(modelData)
                }
            }
        }
    }
}
