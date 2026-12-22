import QtQuick

Item {
    id: dash
    property int offset: 0
    readonly property date first: new Date(bar.now.getFullYear(),bar.now.getMonth()+offset,1)
    readonly property var ru: Qt.locale("ru_RU")
    readonly property var song: services.media
    readonly property var weather: services.weather
    readonly property int uptime: bar.stats.uptime
    onVisibleChanged: if (!visible) offset=0

    Rectangle {
        width: 275; height: 122; radius: 32; color: theme.card
        Row {
            anchors.centerIn: parent; spacing: 16
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                text: {
                    if (dash.weather.temperature_2m === undefined) return "partly_cloudy_day"
                    const c = dash.weather.weather_code || 0
                    if (c <= 1) return "sunny"
                    if (c === 2) return "partly_cloudy_day"
                    if (c <= 48) return "cloud"
                    if ((c >= 71 && c <= 77) || (c >= 85 && c <= 86)) return "weather_snowy"
                    if (c >= 95) return "thunderstorm"
                    return "rainy"
                }
                font.pixelSize: 64; color: theme.secondary
            }
            Column {
                spacing: 6
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    font.pixelSize: dash.weather.temperature_2m === undefined ? 25 : 36
                    font.weight: Font.DemiBold; color: theme.primary
                    text: dash.weather.temperature_2m === undefined ? "Погода" : Math.round(dash.weather.temperature_2m)+"°C"
                }
                Label {
                    width: 143; horizontalAlignment: Text.AlignHCenter; font.pixelSize: 14
                    text: dash.weather.name?.split(",")[0] || "Выберите город"
                }
            }
        }
        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.page="weather" }
    }
    Rectangle {
        x: 287; width: 340; height: 122; radius: 28; color: theme.card
        Rectangle {
            id: avatarFrame
            x: 16; y: 17; width: 88; height: 88; radius: 44; color: theme.hover
            Image {
                id: avatarPhoto
                anchors.fill: parent
                source: services.state.avatar || ""
                asynchronous: true; smooth: true
                visible: status === Image.Ready
            }
            Image {
                anchors.centerIn: parent; visible: !avatarPhoto.visible
                source: "../assets/logo.svg"; sourceSize: Qt.size(66,66)
            }
            Rectangle {
                anchors.fill: parent; radius: 44; color: Qt.alpha(theme.bg, 0.55)
                opacity: avatarHit.containsMouse ? 1 : 0
                Behavior on opacity { Motion { kind: Motion.Effect } }
                Icon { anchors.centerIn: parent; text: "person_edit"; font.pixelSize: 28; color: theme.primary }
            }
            MouseArea {
                id: avatarHit; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                onClicked: { panel.hide(); services.chooseAvatar() }
            }
        }
        Rectangle {
            x: 122; y: 13; height: 36; width: Math.min(196,who.implicitWidth+54)
            radius: 18; color: Qt.alpha(theme.secondary,0.17)
            Icon { x: 11; y: 8; text: "person"; font.pixelSize: 19; color: theme.secondary }
            Label { id: who; x: 37; height: 36; width: parent.width-46; text: services.state.user; color: theme.secondary }
        }
        Rectangle { x: 124; y: 43; width: 14; height: 14; radius: 7; color: Qt.tint(theme.card,Qt.alpha(theme.secondary,0.17)) }
        Rectangle { x: 110; y: 53; width: 9; height: 9; radius: 5; color: Qt.alpha(theme.secondary,0.17) }
        Icon { x: 132; y: 61; text: "desktop_windows"; font.pixelSize: 18 }
        Label { x: 162; y: 60; text: "Windows 11"; font.pixelSize: 15 }
        Icon { x: 132; y: 88; text: "schedule"; color: theme.tertiary; font.pixelSize: 18 }
        Label { x: 162; y: 88; text: Math.floor(dash.uptime/60)+" ч "+dash.uptime%60+" мин"; font.pixelSize: 14 }
        Action { x: 288; y: 70; glyph: "settings"; hint: "Оформление"; onClicked: bar.showPage("settings") }
    }
    Rectangle {
        y: 134; width: 110; height: 280; radius: 16; color: theme.card
        Column {
            anchors.centerIn: parent; spacing: 0
            Repeater {
                model: ["HH","•••","mm"]
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: index === 1 ? modelData : Qt.formatTime(bar.now, modelData)
                    color: index === 1 ? theme.primary : theme.secondary
                    font.pixelSize: index === 1 ? 24 : 42; font.weight: Font.DemiBold
                }
            }
            Label {
                anchors.horizontalCenter: parent.horizontalCenter; topPadding: 16
                text: dash.ru.toString(bar.now,"ddd, d"); color: theme.tertiary
            }
        }
    }
    Rectangle {
        id: calendar
        x: 122; y: 134; width: 365; height: 280; radius: 16; color: theme.card
        Action { x: 10; y: 4; glyph: "chevron_left"; hint: "Предыдущий месяц"; onClicked: dash.offset-- }
        Action { x: 317; y: 4; glyph: "chevron_right"; hint: "Следующий месяц"; onClicked: dash.offset++ }
        Label {
            y: 4; height: 38; anchors.horizontalCenter: parent.horizontalCenter
            text: dash.ru.standaloneMonthName(dash.first.getMonth())+" "+dash.first.getFullYear()
            font.pixelSize: 16; color: theme.primary; font.weight: Font.DemiBold; font.capitalization: Font.Capitalize
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: dash.offset=0 }
        }
        Grid {
            x: 18; y: 44; columns: 7
            Repeater {
                model: ["Пн","Вт","Ср","Чт","Пт","Сб","Вс"]
                Label { width: 47; height: 27; horizontalAlignment: Text.AlignHCenter; color: index>=5 ? theme.tertiary : theme.text; text: modelData; font.pixelSize: 13; font.weight: Font.DemiBold }
            }
            Repeater {
                model: 42
                Item {
                    width: 47; height: 33
                    property date day: new Date(dash.first.getFullYear(),dash.first.getMonth(),index+1-(dash.first.getDay()+6)%7)
                    property bool today: day.toDateString()===bar.now.toDateString()
                    Rectangle {
                        anchors.centerIn: parent; width: 30; height: 30; radius: 15; color: theme.primary
                        scale: parent.today ? 1 : 0
                        Behavior on scale { Motion { kind: Motion.Fast } }
                    }
                    Label {
                        anchors.centerIn: parent; text: parent.day.getDate(); font.pixelSize: 14
                        color: parent.today ? theme.bg : index%7>=5 ? theme.tertiary : theme.text
                        opacity: parent.day.getMonth()===dash.first.getMonth() ? 1 : 0.35
                    }
                }
            }
        }
        WheelHandler { onWheel: event => dash.offset += event.angleDelta.y<0 ? 1 : -1 }
    }
    Rectangle {
        x: 499; y: 134; width: 128; height: 280; radius: 16; color: theme.card
        Column {
            anchors.centerIn: parent; spacing: 12
            Repeater {
                model: ["cpu","ram","disk"]
                UsageRing {
                    required property int index
                    required property string modelData
                    width: 74; height: width
                    percent: bar.stats[modelData]
                    ink: [theme.primary,theme.tertiary,theme.secondary][index]
                    glyph: ["memory","memory_alt","hard_disk"][index]
                }
            }
        }
    }
    Rectangle {
        x: 639; width: 208; height: 414; radius: 48; color: theme.card
        Record {
            width: 184; height: width; x: 12; y: 12
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: panel.page="music" }
        }
        Column {
            x: 14; y: 191; width: 180; spacing: 6
            Label {
                width: parent.width; text: dash.song.title || "Нет музыки"; color: theme.primary
                font.pixelSize: 17; font.weight: Font.DemiBold; horizontalAlignment: Text.AlignHCenter
            }
            Label {
                width: parent.width; text: dash.song.album || "—"; color: theme.dim
                font.pixelSize: 13; horizontalAlignment: Text.AlignHCenter
            }
            Label {
                width: parent.width; text: dash.song.artist || "Открыть плеер"; color: theme.secondary
                font.pixelSize: 14; horizontalAlignment: Text.AlignHCenter
            }
        }
        MouseArea { x: 14; y: 190; width: 180; height: 74; cursorShape: Qt.PointingHandCursor; onClicked: panel.page="music" }
        Row {
            y: 272; anchors.horizontalCenter: parent.horizontalCenter; spacing: 4
            Repeater {
                model: ["previous","play","next"]
                Action {
                    enabled: !!dash.song.title; chosen: index===1; width: index===1 ? 76 : 46; height: 44
                    base: theme.hover
                    glyph: ["skip_previous",dash.song.playing ? "pause" : "play_arrow","skip_next"][index]
                    onClicked: services.play(modelData)
                }
            }
        }
        Companion { x: 34; y: 324; width: 140; height: 74 }
    }
}
