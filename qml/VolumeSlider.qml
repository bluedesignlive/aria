import QtQuick
import Chi 1.0

Item {
    id: root

    property real volume: 0.75
    property bool muted: false

    readonly property var colors: ChiTheme.colors
    readonly property real _vol: muted ? 0 : volume
    property real _savedVol: 0.75
    property bool _open: false

    width: _open ? 120 : 36
    height: 36

    // Everything shares one curve, one duration — parallel, no sequencing
    Behavior on width { NumberAnimation { duration: 250; easing.type: Easing.OutCubic } }

    Timer {
        id: _collapse
        interval: 350
        onTriggered: root._open = false
    }

    Rectangle {
        id: pill
        anchors.fill: parent
        radius: height / 2
        color: colors.surfaceContainerHigh
        clip: true
        scale: _drag.pressed ? 0.96 : 1.0
        Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutCubic } }

        // Rail
        Rectangle {
            height: 4; radius: 2
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: pill.height / 2
            anchors.rightMargin: 28
            color: colors.outlineVariant
            opacity: root._open ? 0.5 : 0
            Behavior on opacity { NumberAnimation { duration: 250; easing.type: Easing.OutCubic } }
        }

        // Fill
        Rectangle {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: Math.max(pill.height, parent.width * root._vol)
            radius: pill.radius
            color: root.muted ? colors.surfaceContainerHighest : colors.primary
            opacity: root._open ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 250; easing.type: Easing.OutCubic } }
            Behavior on color   { ColorAnimation  { duration: 250 } }
        }

        // Max dot
        Rectangle {
            width: 5; height: 5; radius: 2.5
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            color: root.muted ? colors.outlineVariant : colors.primary
            opacity: root._open && root._vol <= 0.92 ? 0.6 : 0
            Behavior on opacity { NumberAnimation { duration: 250; easing.type: Easing.OutCubic } }
        }

        // Icon
        Text {
            anchors.left: parent.left
            anchors.leftMargin: (pill.height - width) / 2
            anchors.verticalCenter: parent.verticalCenter
            font.family: ChiTheme.iconFamily
            font.pixelSize: 20

            color: (root._open && !root.muted && root.volume > 0.01)
                   ? colors.onPrimary : colors.onSurfaceVariant

            text: root.muted         ? "volume_off"
                : root.volume < 0.01 ? "volume_mute"
                : root.volume < 0.4  ? "volume_down"
                                     : "volume_up"

            Behavior on color { ColorAnimation { duration: 250; easing.type: Easing.OutCubic } }
        }

        MouseArea {
            id: _drag
            anchors.fill: parent
            hoverEnabled: true
            preventStealing: true
            cursorShape: Qt.PointingHandCursor

            property bool _iconTap: false

            onContainsMouseChanged: {
                if (containsMouse) {
                    _collapse.stop()
                    root._open = true
                } else if (!pressed) {
                    _collapse.restart()
                }
            }

            onPressed: function(mouse) {
                _collapse.stop()
                if (mouse.x < pill.height) {
                    _iconTap = true
                } else if (root._open) {
                    _iconTap = false
                    _setVol(mouse.x)
                }
            }

            onPositionChanged: function(mouse) {
                if (!pressed) return
                _iconTap = false
                if (root._open) _setVol(mouse.x)
            }

            onReleased: function(mouse) {
                if (_iconTap) _toggleMute()
                if (!containsMouse) _collapse.restart()
            }

            onWheel: function(wheel) {
                root.volume = Math.max(0, Math.min(1,
                    root.volume + (wheel.angleDelta.y > 0 ? 0.05 : -0.05)))
                if (root.volume < 0.01) root.muted = true
                else if (root.muted) root.muted = false
            }

            function _setVol(x) {
                root.volume = Math.max(0, Math.min(1, x / pill.width))
                if (root.volume < 0.01) root.muted = true
                else if (root.muted) root.muted = false
            }
        }
    }

    function _toggleMute() {
        if (muted) {
            muted = false
            if (volume < 0.01) volume = _savedVol
        } else {
            _savedVol = Math.max(0.1, volume)
            muted = true
        }
    }
}
