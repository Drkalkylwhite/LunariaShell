import QtQuick

Item {
    id: hub
    readonly property var pages: ["dash","music","resources","weather"]
    readonly property var track: services.media
    readonly property var forecast: services.weather
    readonly property bool metering: panel.visible && panel.page === "music"
    onMeteringChanged: services.listen(metering)
    property var samples: Array(62).fill(0)
    property var history: [[],[],[]]
    Connections {
        target: services
        function onPeakChanged() {
            hub.samples = hub.samples.slice(1).concat([Math.sqrt(services.peak)])
        }
    }
    Connections {
        target: systemBridge
        function onStatsChanged() {
            hub.history = ["cpu","ram","disk"].map((k,i)=>hub.history[i].slice(-79).concat([systemBridge.stats[k]]))
        }
    }
    Row {
        x: 18; y: 12; spacing: 4
        Repeater {
            model: ["Обзор","Музыка","Ресурсы","Погода"]
            Action {
                width: 220; height: 42
                glyph: ["dashboard","queue_music","speed","cloud"][index]
                caption: modelData
                chosen: panel.page === hub.pages[index]
                onClicked: panel.page = hub.pages[index]
            }
        }
    }
    Dashboard { y: 58; width: parent.width; height: 426; visible: panel.page === "dash" }
    Rectangle {
        x: 169; y: 102; width: 592; height: 328; radius: 26
        color: theme.card; visible: panel.page === "music"
        Icon { y: 22; anchors.horizontalCenter: parent.horizontalCenter; text: "album"; font.pixelSize: 48; color: theme.tertiary }
        Label {
            x: 24; y: 78; width: 544; horizontalAlignment: Text.AlignHCenter
            text: hub.track.title || (hub.track.error ? "Нет доступа к медиасессии" : "Нет активного плеера")
            font.pixelSize: 23; font.weight: Font.DemiBold
        }
        Label {
            x: 24; y: 114; width: 544; horizontalAlignment: Text.AlignHCenter
            color: theme.dim; text: hub.track.artist || (hub.track.title ? "" : "Включите музыку в приложении или браузере")
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter; y: 144
            height: 72; spacing: 3
            Repeater {
                model: 62
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 5; height: 5 + 65 * (hub.samples[index] || 0)
                    radius: 3; color: Qt.tint(theme.primary,Qt.alpha(theme.tertiary,index/62))
                    Behavior on height { NumberAnimation { duration: 50 } }
                }
            }
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter; y: 235; spacing: 14
            Repeater {
                model: ["previous","play","next"]
                Action {
                    enabled: !!hub.track.title
                    glyph: ["skip_previous",hub.track.playing ? "pause" : "play_arrow","skip_next"][index]
                    width: index === 1 ? 104 : 62; height: 60
                    chosen: index === 1; base: theme.hover
                    onClicked: services.play(modelData)
                }
            }
        }
    }
    Column {
        visible: panel.page === "resources"; spacing: 10; x: 169; y: 102
        Repeater {
            model: ["cpu","ram","disk"]
            Rectangle {
                width: 592; height: 102; color: theme.card; radius: 24
                property color accent: [theme.primary,theme.secondary,theme.tertiary][index]
                Label { x: 24; y: 17; text: ["Процессор","Память","Диск"][index]; color: theme.dim }
                Label { x: 24; y: 42; text: bar.stats[modelData]+"%"; font.pixelSize: 32; color: parent.accent }
                Canvas {
                    x: 168; y: 17; width: 398; height: 68
                    property var dataPoints: hub.history[index]
                    property color ink: parent.accent
                    onInkChanged: requestPaint()
                    onDataPointsChanged: if (visible) requestPaint()
                    onVisibleChanged: if (visible) requestPaint()
                    onPaint: {
                        const ctx=getContext("2d")
                        ctx.reset(); ctx.strokeStyle=ink; ctx.lineWidth=3; ctx.lineJoin="round"
                        ctx.beginPath()
                        const points = dataPoints.length > 1 ? dataPoints : [bar.stats[modelData],bar.stats[modelData]]
                        for(let i=0;i<points.length;i++){
                            const x=i*width/(points.length-1), y=height-3-(height-6)*points[i]/100
                            if(i) ctx.lineTo(x,y); else ctx.moveTo(x,y)
                        }
                        ctx.stroke()
                    }
                }
            }
        }
    }
    Rectangle {
        visible: panel.page === "weather"; x: 169; y: 102; width: 592; height: 328; radius: 26; color: theme.card
        Rectangle {
            x: 24; y: 22; width: 486; height: 50; radius: 25; color: theme.hover
            Icon { x: 14; y: 13; text: "location_on" }
            TextInput {
                id: city; x: 48; width: 385; anchors.verticalCenter: parent.verticalCenter
                text: services.state.city; font.pixelSize: 17; color: theme.text; clip: true
                maximumLength: 80; selectByMouse: true
                onAccepted: services.forecast(text)
                Label { visible: !city.text; text: "Введите город"; color: theme.dim }
            }
            Action { x: 442; y: 6; glyph: "close"; hint: "Отключить погоду"; onClicked: { city.clear(); services.forecast("") } }
        }
        Action { x: 518; y: 22; width: 50; height: 50; glyph: "search"; chosen: true; onClicked: services.forecast(city.text) }
        Column {
            anchors.horizontalCenter: parent.horizontalCenter; y: 104; spacing: 14
            visible: hub.forecast.temperature_2m !== undefined
            Label { anchors.horizontalCenter: parent.horizontalCenter; text: hub.forecast.name || ""; font.pixelSize: 20 }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter; spacing: 12
                Icon { text: hub.forecast.weather_code < 2 ? "sunny" : hub.forecast.weather_code < 50 ? "cloud" : "rainy"; font.pixelSize: 54; color: theme.tertiary }
                Label { text: Math.round(hub.forecast.temperature_2m || 0)+"°"; font.pixelSize: 48 }
            }
            Label { color: theme.dim; text: "Ощущается " + Math.round(hub.forecast.apparent_temperature || 0)+"°    ·    Влажность "+(hub.forecast.relative_humidity_2m || 0)+"%    ·    Ветер "+(hub.forecast.wind_speed_10m || 0)+" км/ч" }
        }
        Label {
            visible: hub.forecast.temperature_2m === undefined
            anchors.centerIn: parent; text: hub.forecast.status || "Укажите город для прогноза"
            font.pixelSize: 19
        }
        Label { y: 284; anchors.horizontalCenter: parent.horizontalCenter; color: theme.dim; font.pixelSize: 13
            text: "Поиск и погода · Open-Meteo / GeoNames · обновление каждые 30 мин" }
    }
}
