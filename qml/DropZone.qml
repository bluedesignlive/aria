import QtQuick
import Chi 1.0

Item {
    id: root
    signal filesDropped(var urls)
    signal clicked()
    signal folderClicked()
    signal recentFileClicked(string filePath)
    signal clearRecentsClicked()

    property var colors: ChiTheme.colors
    property var recentFiles: []
    property bool _hovering: dropArea.containsDrag
    property var _lastPlayed: recentFiles.length > 0 ? recentFiles[0] : null
    property var _olderRecents: recentFiles.length > 1 ? recentFiles.slice(1) : []
    property int _tick: 0

    Timer {
        interval: 60000; running: true; repeat: true
        onTriggered: root._tick++
    }

    readonly property string _greeting: {
        var h = new Date().getHours()
        if (h < 5) return "Good night"
        if (h < 12) return "Good morning"
        if (h < 17) return "Good afternoon"
        if (h < 21) return "Good evening"
        return "Good night"
    }

    function _relativeTime(ts) {
        if (!ts) return ""
        var diff = Date.now() - Number(ts)
        var m = Math.floor(diff / 60000)
        if (m < 1) return "Just now"
        if (m < 60) return m + " min ago"
        var h = Math.floor(m / 60)
        if (h < 24) return h + (h === 1 ? " hour ago" : " hours ago")
        var d = Math.floor(h / 24)
        if (d === 1) return "Yesterday"
        if (d < 7) return d + " days ago"
        var w = Math.floor(d / 7)
        return w + (w === 1 ? " week ago" : " weeks ago")
    }

    function _folderFromPath(path) {
        if (!path) return ""
        var dir = path.substring(0, path.lastIndexOf('/'))
        return dir.replace(/^\/home\/[^\/]+/, "~")
    }

    // ── Drag overlay ────────────────────────────────────────
    Rectangle {
        anchors.fill: parent; color: colors.primary
        opacity: _hovering ? 0.08 : 0; visible: _hovering
    }
    Rectangle {
        anchors.fill: parent; anchors.margins: 16
        radius: 20; color: "transparent"
        border.width: 2; border.color: colors.primary
        opacity: _hovering ? 0.5 : 0; visible: _hovering

        Column {
            anchors.centerIn: parent; spacing: 8
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "\uE2C6"; font.family: ChiTheme.iconFamily
                font.pixelSize: 40; color: colors.primary
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Drop to play"; font.family: ChiTheme.fontFamily
                font.pixelSize: 16; font.weight: Font.Medium; color: colors.primary
            }
        }
    }

    // ── Content ─────────────────────────────────────────────
    Flickable {
        anchors.fill: parent
        contentWidth: width
        contentHeight: mainCol.y + mainCol.height + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        visible: !_hovering

        Column {
            id: mainCol
            width: Math.min(parent.width - 64, 420)
            anchors.horizontalCenter: parent.horizontalCenter
            y: Math.max(36, (root.height - height) / 2)
            spacing: 0
            opacity: 0

            Component.onCompleted: entranceAnim.start()
            NumberAnimation {
                id: entranceAnim; target: mainCol; property: "opacity"
                from: 0; to: 1; duration: 450; easing.type: Easing.OutCubic
            }

            // ── Greeting ────────────────────────────
            Text {
                text: root._greeting
                font.family: ChiTheme.fontFamily
                font.pixelSize: 26; font.weight: Font.Medium
                color: colors.onSurface
            }
            Item { width: 1; height: 4 }
            Text {
                text: "What would you like to listen to?"
                font.family: ChiTheme.fontFamily; font.pixelSize: 14
                color: colors.onSurfaceVariant
            }

            Item { width: 1; height: 24 }

            // ── Quick Actions ───────────────────────
            Row {
                spacing: 12
                Button {
                    text: "Browse Files"; variant: "filled"; size: "medium"
                    onClicked: root.clicked()
                }
                Button {
                    text: "Open Folder"; variant: "tonal"; size: "medium"
                    onClicked: root.folderClicked()
                }
            }

            // ── Continue Listening ──────────────────
            Item { width: 1; height: 32; visible: root._lastPlayed !== null }

            Column {
                visible: root._lastPlayed !== null
                width: parent.width; spacing: 8

                Text {
                    text: "Continue Listening"
                    font.family: ChiTheme.fontFamily
                    font.pixelSize: 12; font.weight: Font.Medium
                    color: colors.onSurfaceVariant; leftPadding: 4
                }

                Item {
                    width: parent.width; height: 130

                    Rectangle {
                        id: clCard
                        anchors.fill: parent; radius: 20
                        color: colors.surfaceContainerHighest
                        scale: clMouse.containsMouse ? 1.02 : 1.0
                        transformOrigin: Item.Center

                        Behavior on scale {
                            NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
                        }

                        Row {
                            anchors.fill: parent
                            anchors.margins: 14
                            spacing: 16

                            Rectangle {
                                width: 102; height: 102; radius: 14
                                anchors.verticalCenter: parent.verticalCenter
                                color: clThumb.visible ? "transparent" : colors.surfaceContainerHigh
                                clip: true; layer.enabled: clThumb.visible

                                Image {
                                    id: clThumb; anchors.fill: parent
                                    source: root._lastPlayed
                                        ? "image://thumbnail/" + encodeURIComponent(root._lastPlayed.path)
                                        : ""
                                    sourceSize: Qt.size(204, 204)
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true; cache: true
                                    visible: status === Image.Ready && implicitWidth > 1
                                }
                                Text {
                                    anchors.centerIn: parent; text: "\uE405"
                                    font.family: ChiTheme.iconFamily; font.pixelSize: 36
                                    color: colors.onSurfaceVariant; opacity: 0.4
                                    visible: !clThumb.visible
                                }
                            }

                            Column {
                                anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 132
                                spacing: 4

                                // Row 1: Title
                                Text {
                                    width: parent.width
                                    text: root._lastPlayed ? root._lastPlayed.name : ""
                                    font.family: ChiTheme.fontFamily
                                    font.pixelSize: 16; font.weight: Font.Medium
                                    color: colors.onSurface
                                    elide: Text.ElideRight
                                    maximumLineCount: 2
                                    wrapMode: Text.WordWrap
                                }

                                // Row 2: Artist · time
                                Text {
                                    width: parent.width
                                    text: {
                                        var _t = root._tick
                                        if (!root._lastPlayed) return ""
                                        var parts = []
                                        var artist = root._lastPlayed.artist || ""
                                        if (artist) parts.push(artist)
                                        var t = _relativeTime(root._lastPlayed.timestamp)
                                        if (t) parts.push(t)
                                        return parts.join("  ·  ")
                                    }
                                    font.family: ChiTheme.fontFamily; font.pixelSize: 13
                                    color: colors.onSurfaceVariant
                                    elide: Text.ElideRight
                                }

                                Item { width: 1; height: 2 }

                                // Row 3: Resume
                                Row {
                                    spacing: 5
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "\uE037"
                                        font.family: ChiTheme.iconFamily
                                        font.pixelSize: 20; color: colors.primary
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "Resume"
                                        font.family: ChiTheme.fontFamily
                                        font.pixelSize: 13; font.weight: Font.Medium
                                        color: colors.primary
                                    }
                                }
                            }
                        }

                        MouseArea {
                            id: clMouse; anchors.fill: parent
                            hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                            onClicked: if (root._lastPlayed) root.recentFileClicked(root._lastPlayed.path)
                        }
                    }
                }
            }

            // ── Recent ─────────────────────────────
            Item { width: 1; height: 28; visible: recentSection.visible }

            Column {
                id: recentSection
                visible: root._olderRecents.length > 0
                width: parent.width; spacing: 2

                Row {
                    width: parent.width
                    Text {
                        width: parent.width / 2; text: "Recent"
                        font.family: ChiTheme.fontFamily
                        font.pixelSize: 12; font.weight: Font.Medium
                        color: colors.onSurfaceVariant; leftPadding: 4
                    }
                    Item {
                        width: parent.width / 2; height: parent.height
                        Text {
                            anchors.right: parent.right; text: "Clear"
                            font.family: ChiTheme.fontFamily; font.pixelSize: 12
                            color: colors.primary; rightPadding: 4
                            opacity: clearMA.containsMouse ? 1.0 : 0.7
                            MouseArea {
                                id: clearMA; anchors.fill: parent
                                hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: root.clearRecentsClicked()
                            }
                        }
                    }
                }

                Item { width: 1; height: 4 }

                Repeater {
                    model: root._olderRecents

                    Item {
                        required property var modelData
                        required property int index
                        width: recentSection.width; height: 52

                        Rectangle {
                            anchors.fill: parent; radius: 12
                            color: "transparent"
                            scale: rMA.containsMouse ? 1.015 : 1.0
                            transformOrigin: Item.Center

                            Behavior on scale {
                                NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
                            }

                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: 8; anchors.rightMargin: 8
                                spacing: 12

                                Rectangle {
                                    width: 38; height: 38; radius: 9
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: rThumb.visible ? "transparent" : colors.surfaceContainerHighest
                                    clip: true; layer.enabled: rThumb.visible

                                    Image {
                                        id: rThumb; anchors.fill: parent
                                        source: "image://thumbnail/" + encodeURIComponent(modelData.path)
                                        sourceSize: Qt.size(76, 76)
                                        fillMode: Image.PreserveAspectCrop
                                        asynchronous: true; cache: true
                                        visible: status === Image.Ready && implicitWidth > 1
                                    }
                                    Text {
                                        anchors.centerIn: parent; text: "\uE405"
                                        font.family: ChiTheme.iconFamily; font.pixelSize: 16
                                        color: colors.onSurfaceVariant; opacity: 0.5
                                        visible: !rThumb.visible
                                    }
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 64; spacing: 2
                                    Text {
                                        width: parent.width
                                        text: modelData.name || ""
                                        font.family: ChiTheme.fontFamily; font.pixelSize: 13
                                        color: colors.onSurface; elide: Text.ElideRight
                                    }
                                    Text {
                                        width: parent.width
                                        text: {
                                            var _t = root._tick
                                            var f = _folderFromPath(modelData.path)
                                            var t = _relativeTime(modelData.timestamp)
                                            return f + (t ? "  ·  " + t : "")
                                        }
                                        font.family: ChiTheme.fontFamily; font.pixelSize: 11
                                        color: colors.onSurfaceVariant; elide: Text.ElideRight
                                    }
                                }
                            }

                            MouseArea {
                                id: rMA; anchors.fill: parent
                                hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                onClicked: root.recentFileClicked(modelData.path)
                            }
                        }
                    }
                }
            }

            // ── Keyboard Shortcuts ──────────────────
            Item { width: 1; height: 32 }

            Column {
                width: parent.width; spacing: 10

                Text {
                    text: "Keyboard Shortcuts"
                    font.family: ChiTheme.fontFamily
                    font.pixelSize: 12; font.weight: Font.Medium
                    color: colors.onSurfaceVariant; leftPadding: 4
                }

                Row {
                    width: parent.width; spacing: 16

                    Column {
                        width: (parent.width - 16) / 2; spacing: 8
                        Repeater {
                            model: [
                                { key: "Space", desc: "Play / Pause" },
                                { key: "← →", desc: "Seek 5 seconds" },
                                { key: "Ctrl+O", desc: "Open files" }
                            ]
                            Row {
                                required property var modelData
                                spacing: 8; height: 24
                                Rectangle {
                                    width: skLbl.implicitWidth + 14; height: 22; radius: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: colors.surfaceContainerHighest
                                    Text {
                                        id: skLbl; anchors.centerIn: parent
                                        text: modelData.key; font.family: ChiTheme.fontFamily
                                        font.pixelSize: 11; font.weight: Font.Medium
                                        color: colors.onSurfaceVariant
                                    }
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.desc; font.family: ChiTheme.fontFamily
                                    font.pixelSize: 12; color: colors.onSurfaceVariant; opacity: 0.8
                                }
                            }
                        }
                    }

                    Column {
                        width: (parent.width - 16) / 2; spacing: 8
                        Repeater {
                            model: [
                                { key: "M", desc: "Toggle mute" },
                                { key: "↑ ↓", desc: "Adjust volume" },
                                { key: "Ctrl+B", desc: "Toggle sidebar" }
                            ]
                            Row {
                                required property var modelData
                                spacing: 8; height: 24
                                Rectangle {
                                    width: skRbl.implicitWidth + 14; height: 22; radius: 6
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: colors.surfaceContainerHighest
                                    Text {
                                        id: skRbl; anchors.centerIn: parent
                                        text: modelData.key; font.family: ChiTheme.fontFamily
                                        font.pixelSize: 11; font.weight: Font.Medium
                                        color: colors.onSurfaceVariant
                                    }
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: modelData.desc; font.family: ChiTheme.fontFamily
                                    font.pixelSize: 12; color: colors.onSurfaceVariant; opacity: 0.8
                                }
                            }
                        }
                    }
                }
            }

            // ── Supported Formats ───────────────────
            Item { width: 1; height: 28 }

            Column {
                width: parent.width; spacing: 8
                Text {
                    text: "Supported Formats"
                    font.family: ChiTheme.fontFamily
                    font.pixelSize: 12; font.weight: Font.Medium
                    color: colors.onSurfaceVariant; leftPadding: 4
                }
                Flow {
                    width: parent.width; spacing: 6
                    Repeater {
                        model: ["MP3", "FLAC", "WAV", "OGG", "M4A", "AAC", "OPUS", "WMA", "AIFF"]
                        Rectangle {
                            width: fmtLbl.implicitWidth + 14; height: 24; radius: 6
                            color: colors.surfaceContainerHighest
                            Text {
                                id: fmtLbl; anchors.centerIn: parent; text: modelData
                                font.family: ChiTheme.fontFamily; font.pixelSize: 11
                                font.weight: Font.Medium; color: colors.onSurfaceVariant
                            }
                        }
                    }
                }
            }

            // ── Drop hint ───────────────────────────
            Item { width: 1; height: 24 }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter; spacing: 6
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\uE2C6"; font.family: ChiTheme.iconFamily
                    font.pixelSize: 14; color: colors.onSurfaceVariant; opacity: 0.35
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "or drop files anywhere"; font.family: ChiTheme.fontFamily
                    font.pixelSize: 12; color: colors.onSurfaceVariant; opacity: 0.35
                }
            }
        }
    }

    DropArea {
        id: dropArea; anchors.fill: parent
        onDropped: function(drop) { if (drop.hasUrls) root.filesDropped(drop.urls) }
    }
}
