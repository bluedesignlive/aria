import QtQuick
import Chi 1.0
import Aria 1.0

Item {
    id: root

    property alias source: generator.source
    property real  progress: 0.0
    property real  duration: generator.durationMs
    property color activeColor: ChiTheme.colors.primary
    property color inactiveColor: ChiTheme.colors.surfaceContainerHighest

    signal seekTriggered(real position)

    implicitHeight: 80
    clip: false

    readonly property real barWidth: 3
    readonly property real barGap: 2
    readonly property real minBarRatio: 0.06

    property real  _previewPos: -1
    property bool  _dragging: false

    function _formatTime(ms) {
        var totalSec = Math.max(0, Math.floor(ms / 1000))
        var h = Math.floor(totalSec / 3600)
        var m = Math.floor((totalSec % 3600) / 60)
        var s = totalSec % 60
        var pad = function(n) { return n < 10 ? "0" + n : "" + n }
        return h > 0 ? h + ":" + pad(m) + ":" + pad(s)
                      : m + ":" + pad(s)
    }

    WaveformGenerator { id: generator }

    onSourceChanged: { _dragging = false; _previewPos = -1 }

    onProgressChanged:    canvas.requestPaint()
    onWidthChanged:       { canvas.requestPaint(); placeholder.requestPaint() }
    onHeightChanged:      { canvas.requestPaint(); placeholder.requestPaint() }
    onActiveColorChanged: canvas.requestPaint()
    on_PreviewPosChanged: canvas.requestPaint()

    Connections {
        target: generator
        function onSamplesChanged() { canvas.requestPaint() }
    }

    // ── Hover detection — pure pointer tracking ──
    HoverHandler {
        id: hover
        enabled: generator.ready
    }

    // ── Main waveform ──
    Canvas {
        id: canvas
        anchors.fill: parent
        visible: generator.ready
        renderStrategy: Canvas.Cooperative

        onPaint: {
            var ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)

            var samples = generator.samples
            if (!samples || samples.length === 0) return

            var totalBar = root.barWidth + root.barGap
            var count = Math.max(1, Math.floor(width / totalBar))
            var resLen = samples.length
            var displayProgress = root._dragging ? root._previewPos
                                                 : root.progress
            var cy = height / 2

            for (var i = 0; i < count; i++) {
                var sStart = Math.floor((i / count) * resLen)
                var sEnd   = Math.floor(((i + 1) / count) * resLen)
                sEnd = Math.max(sEnd, sStart + 1)

                var peak = 0
                for (var s = sStart; s < Math.min(sEnd, resLen); s++)
                    if (samples[s] > peak) peak = samples[s]

                if (peak < root.minBarRatio) peak = root.minBarRatio

                var barH = peak * height
                var x = i * totalBar
                var y = cy - barH / 2

                var barRatio = (i + 0.5) / count
                ctx.fillStyle = barRatio <= displayProgress
                    ? root.activeColor.toString()
                    : root.inactiveColor.toString()

                ctx.beginPath()
                var r = root.barWidth / 2
                ctx.roundedRect(x, y, root.barWidth, barH, r, r)
                ctx.fill()
            }
        }
    }

    // ── Loading placeholder ──
    Canvas {
        id: placeholder
        anchors.fill: parent
        visible: !generator.ready && source.toString() !== ""

        onWidthChanged:   requestPaint()
        onHeightChanged:  requestPaint()
        onVisibleChanged: if (visible) requestPaint()

        SequentialAnimation on opacity {
            running: generator.loading
            loops: Animation.Infinite
            NumberAnimation { to: 0.4; duration: 600;
                              easing.type: Easing.InOutSine }
            NumberAnimation { to: 1.0; duration: 600;
                              easing.type: Easing.InOutSine }
        }

        onPaint: {
            var ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            ctx.fillStyle = root.inactiveColor.toString()
            ctx.globalAlpha = 0.4
            var totalBar = root.barWidth + root.barGap
            var count = Math.floor(width / totalBar)
            var cy = height / 2
            var barH = height * 0.25
            for (var i = 0; i < count; i++) {
                var r = root.barWidth / 2
                ctx.beginPath()
                ctx.roundedRect(i * totalBar, cy - barH / 2,
                                root.barWidth, barH, r, r)
                ctx.fill()
            }
        }
        Component.onCompleted: requestPaint()
    }

    // ── Hover line — follows pointer, gone when pointer leaves ──
    Rectangle {
        visible: hover.hovered && !root._dragging
        x: Math.max(0, Math.min(hover.point.position.x, root.width))
        width: 1
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        color: root.activeColor
        opacity: 0.4
    }

    // ── Drag preview line ──
    Rectangle {
        visible: root._dragging
        x: root._previewPos * root.width
        width: 2
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        color: root.activeColor
        opacity: 0.8
    }

    // ── Time tooltip ──
    Rectangle {
        id: tooltip
        visible: (hover.hovered || root._dragging) && root.duration > 0

        x: {
            var trackX = root._dragging
                ? root._previewPos * root.width
                : Math.max(0, Math.min(hover.point.position.x, root.width))
            var centered = trackX - width / 2
            return Math.max(0, Math.min(centered, root.width - width))
        }
        y: -height - 10
        width: timeLabel.implicitWidth + 16
        height: timeLabel.implicitHeight + 8
        radius: 6
        color: ChiTheme.colors.inverseSurface

        Canvas {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.bottom
            width: 10; height: 5

            property color fillColor: tooltip.color
            onFillColorChanged: requestPaint()

            onPaint: {
                var ctx = getContext("2d")
                ctx.clearRect(0, 0, width, height)
                ctx.fillStyle = fillColor.toString()
                ctx.beginPath()
                ctx.moveTo(0, 0)
                ctx.lineTo(width / 2, height)
                ctx.lineTo(width, 0)
                ctx.closePath()
                ctx.fill()
            }
            Component.onCompleted: requestPaint()
        }

        Text {
            id: timeLabel
            anchors.centerIn: parent
            color: ChiTheme.colors.inverseOnSurface
            font.pixelSize: 11
            font.weight: Font.Medium
            text: {
                if (root.duration <= 0) return "0:00"
                var pos = root._dragging
                    ? root._previewPos
                    : Math.max(0, Math.min(1,
                        hover.point.position.x / root.width))
                return root._formatTime(pos * root.duration)
            }
        }
    }

    // ── Seek — press/drag/release only ──
    MouseArea {
        id: seekArea
        anchors.fill: parent
        cursorShape: generator.ready ? Qt.PointingHandCursor
                                     : Qt.ArrowCursor

        onPressed: function(mouse) {
            if (!generator.ready) { mouse.accepted = false; return }
            root._dragging = true
            root._previewPos = Math.max(0, Math.min(1, mouse.x / width))
        }
        onPositionChanged: function(mouse) {
            if (root._dragging)
                root._previewPos = Math.max(0, Math.min(1,
                                             mouse.x / width))
        }
        onReleased: function(mouse) {
            if (!root._dragging) return
            var pos = Math.max(0, Math.min(1, mouse.x / width))
            root._dragging = false
            root._previewPos = -1
            root.seekTriggered(pos)
        }
        onCanceled: {
            root._dragging = false
            root._previewPos = -1
        }
    }
}
