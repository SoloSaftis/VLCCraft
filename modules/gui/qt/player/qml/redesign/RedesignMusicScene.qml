// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Window

Item {
    id: root
    required property var player
    required property bool showDetails
    required property real bottomInset
    required property bool playing
    required property bool reducedMotion
    required property real scaleFactor
    required property string title
    required property string artist
    required property color accent
    readonly property bool live: visible && playing && !reducedMotion &&
        !!Window.window && Window.window.visibility !== Window.Minimized
    readonly property bool drawing: player.musicScene > 0 && GraphicsInfo.api !== GraphicsInfo.Software
        && canvas.status !== ShaderEffect.Error
    property string quality: ""
    function refreshInfo() { quality = visible && player.showMusicInfo ? player.musicQuality() : "" }
    onVisibleChanged: refreshInfo()
    Component.onCompleted: refreshInfo()
    Component.onDestruction: if (player) player.stopMusicAnalysis()
    Connections {
        target: root.player
        function onInputChanged() { root.refreshInfo() }
        function onShowMusicInfoChanged() { root.refreshInfo() }
    }
    Connections {
        target: root.player.audioTracks
        function onDataChanged() { root.refreshInfo() }
        function onCountChanged() { root.refreshInfo() }
    }
    Timer {
        running: root.visible && root.player.showMusicInfo && root.playing
        interval: 1000; repeat: true
        onTriggered: root.refreshInfo()
    }
    ShaderEffect {
        id: canvas
        objectName: "musicCanvas"
        anchors.fill: parent
        visible: root.drawing
        property int mode: root.player.musicScene
        property real aspect: width / Math.max(height, 1)
        property real clockTime: 0
        property real tint: .5
        property vector4d levels
        property vector4d spectrumA
        property vector4d spectrumB
        property vector4d spectrumC
        property vector4d spectrumD
        fragmentShader: "qrc:///shaders/MusicScene.frag.qsb"
        FrameAnimation {
            running: root.live && canvas.visible
            onRunningChanged: if (!running && root.player) root.player.stopMusicAnalysis()
            onTriggered: {
                const dt = Math.min(frameTime, .05)
                canvas.clockTime += dt * (.68 + .45 * canvas.levels.x + .54 * canvas.levels.w)
                const sample = root.player.musicLevels()
                const zero = Qt.vector4d(0,0,0,0)
                const a = Math.min(1, 42 * dt)
                canvas.levels = canvas.levels.times(1-a).plus((sample[0] || zero).times(a))
                canvas.tint = sample[1] === undefined ? .5 : sample[1]
                canvas.spectrumA = canvas.spectrumA.times(1-a).plus((sample[2] || zero).times(a))
                canvas.spectrumB = canvas.spectrumB.times(1-a).plus((sample[3] || zero).times(a))
                canvas.spectrumC = canvas.spectrumC.times(1-a).plus((sample[4] || zero).times(a))
                canvas.spectrumD = canvas.spectrumD.times(1-a).plus((sample[5] || zero).times(a))
            }
        }
    }
    Rectangle {
        objectName: "musicDetails"
        visible: root.showDetails && root.player.showMusicInfo && root.quality.length > 0
            && root.height - root.bottomInset > 95 * root.scaleFactor && width > 0
        anchors.left: parent.left; anchors.bottom: parent.bottom
        anchors.leftMargin: 16 * root.scaleFactor
        anchors.bottomMargin: 16 * root.scaleFactor + root.bottomInset
        width: Math.min(parent.width - 32 * root.scaleFactor, Math.max(song.visible ? song.implicitWidth : 0, artistLine.visible ? artistLine.implicitWidth : 0, qualityLine.implicitWidth) + 32 * root.scaleFactor)
        height: info.height + 18 * root.scaleFactor
        radius: 9 * root.scaleFactor
        color: "#d00b0c14"
        border.color: "#30ffffff"
        Column {
            id: info
            anchors.centerIn: parent
            width: Math.max(0, parent.width - 32 * root.scaleFactor)
            spacing: 4 * root.scaleFactor
            Text {
                width: parent.width
                id: song
                text: root.title
                visible: root.drawing
                font.pixelSize: 16 * root.scaleFactor; font.weight: Font.DemiBold
                textFormat: Text.PlainText; elide: Text.ElideRight
                color: "white"
            }
            Text {
                width: parent.width
                id: artistLine
                text: [root.artist, root.player.album].filter(Boolean).join("  ·  ")
                visible: root.drawing && text.length && root.height > 200 * root.scaleFactor
                textFormat: Text.PlainText; elide: Text.ElideRight
                font.pixelSize: 13 * root.scaleFactor; color: "#ced0df"
            }
            Text {
                id: qualityLine
                objectName: "musicQuality"
                width: parent.width
                text: root.quality; textFormat: Text.PlainText; elide: Text.ElideRight
                font.pixelSize: 12 * root.scaleFactor; font.weight: Font.Medium
                color: Qt.lighter(root.accent, 1.45)
            }
        }
    }
}
