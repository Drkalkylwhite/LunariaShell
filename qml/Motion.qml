import QtQuick

// Spatial and effect timings from Caelestia plugin/src/Caelestia/Config/tokens.hpp.
NumberAnimation {
    id: motion
    enum Kind { Spatial, Fast, Slow, Effect, Standard, Exit, DefaultEffect, SlowEffect }
    property int kind: Motion.Spatial
    property real factor: 1
    property bool instant: false
    duration: instant || !services.state.motion || services.state.gameMode ? 0 : Math.round([500,350,650,150,400,200,200,300][kind]*factor)
    easing.type: Easing.BezierSpline
    easing.bezierCurve: [
        [0.38,1.21,0.22,1,1,1],
        [0.42,1.67,0.21,0.9,1,1],
        [0.39,1.29,0.35,0.98,1,1],
        [0.31,0.94,0.34,1,1,1],
        [0.2,0,0,1,1,1],
        [0.3,0,0.8,0.15,1,1],
        [0.34,0.8,0.34,1,1,1],
        [0.34,0.88,0.34,1,1,1]
    ][kind]
}
