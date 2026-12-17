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
    readonly property bool software: GraphicsInfo.api === GraphicsInfo.Software || canvas.status === ShaderEffect.Error
    readonly property bool drawing: player.musicScene > 0
    readonly property bool meter: drawing && player.musicScene === 4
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
        visible: root.drawing && !root.software
        property int mode: root.player.musicScene
        property real aspect: width / Math.max(height, 1)
        property real clockTime: 0
        property real tint: .5
        property vector4d levels
        property vector4d spectrumA
        property vector4d spectrumB
        property vector4d spectrumC
        property vector4d spectrumD
        property vector4d waveA
        property vector4d waveB
        property vector4d waveC
        property vector4d waveD
        property vector4d waveE
        property vector4d waveF
        property vector4d waveG
        property vector4d waveH
        property vector4d stereo
        fragmentShader: "qrc:///shaders/MusicScene.frag.qsb"
        // Drive motion from the render loop, independently of the PCM block rate.
        // Exponential smoothing keeps the response consistent on 60–240 Hz screens.
        FrameAnimation {
            running: root.live && canvas.visible
            onRunningChanged: if (!running && root.player) root.player.stopMusicAnalysis()
            onTriggered: canvas.advance(Math.min(frameTime, .05))
        }
        function advance(dt) {
            if (canvas.mode !== 4) canvas.clockTime += dt * (.68 + .45 * canvas.levels.x + .54 * canvas.levels.w)
            const sample = root.player.musicLevels()
            const zero = Qt.vector4d(0,0,0,0)
            const a = 1 - Math.exp(-52 * dt)
            if (canvas.mode === 4) {
                const v = sample[6] || zero
                const old = canvas.stereo
                const attack = 1 - Math.exp(-dt * 19)
                const decay = 1 - Math.exp(-dt * 6)
                canvas.stereo = Qt.vector4d(old.x + (v.x-old.x)*(v.x > old.x ? attack : decay),
                    old.y + (v.y-old.y)*(v.y > old.y ? attack : decay),
                    Math.max(v.z,old.z*Math.exp(-dt*1.8)), Math.max(v.w,old.w*Math.exp(-dt*1.8)))
                return
            }
            if (canvas.mode === 6) {
                for (let i = 0; i < 8; i++) {
                    const key = "wave" + "ABCDEFGH"[i]
                    canvas[key] = canvas[key].times(1-a).plus((sample[i+7] || zero).times(a))
                }
            }
            canvas.levels = canvas.levels.times(1-a).plus((sample[0] || zero).times(a))
            canvas.tint = sample[1] === undefined ? .5 : sample[1]
            canvas.spectrumA = canvas.spectrumA.times(1-a).plus((sample[2] || zero).times(a))
            canvas.spectrumB = canvas.spectrumB.times(1-a).plus((sample[3] || zero).times(a))
            canvas.spectrumC = canvas.spectrumC.times(1-a).plus((sample[4] || zero).times(a))
            canvas.spectrumD = canvas.spectrumD.times(1-a).plus((sample[5] || zero).times(a))
        }
    }
    // The Windows layered window uses Qt Quick software rendering. Keep
    // animation work bounded independently of display refresh and resolution.
    Rectangle {
        id: raster
        objectName: "musicRaster"
        visible: root.drawing && root.software
        anchors.fill: parent
        clip: true
        color: "#090e20"
        readonly property int mode: canvas.mode
        readonly property real size: Math.min(width, height)
        readonly property bool columns: mode === 5 || mode === 7 || mode === 9
        readonly property bool wave: mode === 2 || mode === 3 || mode === 6
        function amplitude(i) {
            return canvas["spectrum" + "ABCD"[i >> 2]]["xyzw"[i % 4]]
        }
        function trace(i) {
            i = Math.min(i, 31)
            if (mode === 6)
                return -.45 * canvas["wave" + "ABCDEFGH"[i >> 2]]["xyzw"[i % 4]]
            const a = i * Math.PI / 16
            const t = canvas.clockTime
            const gain = .08 + .22 * amplitude(Math.min(15, i >> 1))
            return mode === 2 ? .09 - gain * Math.abs(Math.sin(3 * a + t))
                              : gain * Math.sin(a + t) * Math.cos(2 * a - t)
        }
        Timer {
            running: root.live && raster.visible
            interval: 33
            repeat: true
            onRunningChanged: if (!running && root.player) root.player.stopMusicAnalysis()
            onTriggered: canvas.advance(interval / 1000)
        }
        Repeater {
            model: !raster.visible || root.meter ? 0 : raster.columns ? (raster.mode === 9 ? 64 : 16)
                : raster.wave ? 31 : 48
            delegate: Rectangle {
                required property int index
                readonly property int mode: raster.mode
                readonly property int row: mode === 9 ? Math.floor(index / 16) : 0
                readonly property real dx: raster.width * (.052 - row * .004)
                readonly property real gain: raster.amplitude(index % 16)
                readonly property real angle: index * Math.PI / 24 + canvas.clockTime * .36
                readonly property real distance: raster.size * (.23 + .14 * gain +
                    (mode === 8 ? .09 * Math.sin(5 * angle + canvas.clockTime * 2) : 0))
                readonly property real start: raster.wave ? raster.trace(index) : 0
                readonly property real rise: raster.wave ? raster.height * (raster.trace(index + 1) - start) : 0
                readonly property real run: raster.width / 31
                color: Qt.hsla((.48 + index * .012 + canvas.tint * .14) % 1, .88, .64, 1)
                opacity: 1 - row * .19
                z: 4 - row
                width: raster.columns ? dx * (mode === 5 ? .32 : .8)
                    : raster.wave ? Math.sqrt(run * run + rise * rise) + 1
                    : raster.size * (mode === 10 ? .018 : .026)
                height: raster.columns ? 2 + raster.height * gain * (mode === 9 ? .27 : .5)
                    : raster.wave ? Math.max(2, raster.size * .006)
                    : mode === 1 ? width : raster.size * (.04 + gain * .21)
                radius: mode === 1 || mode === 3 ? height / 2 : 0
                x: raster.columns ? raster.width / 2 + (index % 16 - 7.5) * dx - width / 2
                    : raster.wave ? index * run
                    : raster.width / 2 + distance * Math.cos(angle) - width / 2
                y: raster.columns ? raster.height * (.76 - row * .1) - height
                    : raster.wave ? raster.height * (.5 + start) - height / 2
                    : raster.height / 2 + distance * Math.sin(angle) - height / 2
                transformOrigin: raster.wave ? Item.Left : Item.Center
                rotation: raster.columns ? 0 : raster.wave ? Math.atan2(rise, run) * 180 / Math.PI
                    : angle * 180 / Math.PI + (mode === 10 ? 120 : 90)
            }
        }
    }
    Loader {
        active: root.meter
        anchors.fill: parent
        sourceComponent: Item {
            readonly property real diameter: Math.min(width * .422, height * .735)
            Repeater {
                model: 2
                delegate: Item {
                    id: dial
                    required property int index
                    readonly property real rms: index ? canvas.stereo.y : canvas.stereo.x
                    readonly property real peak: index ? canvas.stereo.w : canvas.stereo.z
                    readonly property real db: 20 * Math.log(Math.max(.001, rms)) / Math.LN10
                    readonly property real peakDb: 20 * Math.log(Math.max(.001, peak)) / Math.LN10
                    function angle(value) { return -117 + 234 * Math.max(0, Math.min(1, 1 + value/48)) }
                    width: parent.diameter
                    height: width
                    x: parent.width/2 + (index ? .058 : -1.058)*width
                    y: parent.height*.445 - height/2
                    objectName: index ? "rightMeter" : "leftMeter"
                    Item {
                        anchors.fill: parent
                        layer.enabled: true
                        Repeater {
                            model: 49
                            delegate: Item {
                                required property int index
                                anchors.fill: parent
                                readonly property real value: index-48
                                rotation: -117 + index * 234/48
                                Rectangle {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    y: parent.height*.077
                                    width: Math.max(1, parent.width*(index%6 ? .003 : .006))
                                    height: parent.height*(index%6 ? .024 : .046)
                                    radius: width/2
                                    color: parent.value >= -3 ? "#ff5847" : parent.value >= -9 ? "#ffac54" : "#a3bed3"
                                }
                            }
                        }
                        Repeater {
                            model: [-48,-42,-36,-30,-24,-18,-12,-6,0]
                            delegate: Text {
                                required property int modelData
                                readonly property real rad: dial.angle(modelData) * Math.PI/180
                                x: parent.width*(.5+.336*Math.sin(rad))-width/2
                                y: parent.height*(.5-.336*Math.cos(rad))-height/2
                                text: modelData
                                font.pixelSize: parent.width*.046
                                font.weight: Font.DemiBold
                                color: modelData >= -3 ? "#ff7460" : "#e2edf6"
                            }
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: parent.height*.59
                            text: dial.index ? qsTr("RIGHT") : qsTr("LEFT")
                            font.letterSpacing: parent.width*.008
                            font.pixelSize: parent.width*.04
                            color: "#96aabf"; font.bold: true
                        }
                    }
                    Item {
                        anchors.fill: parent
                        rotation: dial.angle(dial.peakDb)
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: parent.height*.043
                            width: parent.width*.018; height: parent.height*.028; radius: width/3
                            color: dial.peakDb >= -3 ? "#ff5748" : "#ffbe6e"
                        }
                    }
                    Item {
                        anchors.fill: parent
                        rotation: dial.angle(dial.db)
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: parent.height*.065; width: parent.width*.012; height: parent.height*.061
                            radius: width/2; color: "#fff1ab"
                        }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: parent.height*.215; width: parent.width*.021; height: parent.height*.29
                            radius: width/2; color: "#32ff6821"
                        }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: parent.height*.214; width: parent.width*.009; height: parent.height*.35
                            radius: width/2
                            gradient: Gradient {
                                GradientStop { position: 0; color: "#fff5cd" }
                                GradientStop { position: .33; color: "#ff9341" }
                                GradientStop { position: 1; color: "#f24923" }
                            }
                        }
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width*.10; height: width; radius: width/2
                        border.width: Math.max(1,width*.07); border.color: "#617284"
                        gradient: Gradient {
                            GradientStop { position: 0; color: "#526173" }
                            GradientStop { position: 1; color: "#0a111b" }
                        }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: parent.height*.663
                        text: dial.db < -48 ? "−∞" : Math.round(dial.db)
                        color: "#ffe0ad"; font.pixelSize: parent.width*.09; font.weight: Font.DemiBold
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: parent.height*.788; text: "dBFS"
                        font.pixelSize: parent.width*.04; color: "#94a6be"
                    }
                }
            }
        }
    }
    Rectangle {
        id: details
        objectName: "musicDetails"
        // Child visibility inherits this panel's visibility, which depends on width.
        readonly property bool showSong: root.drawing && !root.meter
        readonly property bool showArtist: showSong && artistLine.text.length > 0 && root.height > 200 * root.scaleFactor
        visible: root.showDetails && root.player.showMusicInfo && root.quality.length > 0
            && root.height - root.bottomInset > 95 * root.scaleFactor && width > 0
        anchors.left: parent.left; anchors.bottom: parent.bottom
        anchors.leftMargin: 16 * root.scaleFactor
        anchors.bottomMargin: 16 * root.scaleFactor + root.bottomInset
        width: Math.min(parent.width - 32 * root.scaleFactor, Math.max(showSong ? song.implicitWidth : 0, showArtist ? artistLine.implicitWidth : 0, qualityLine.implicitWidth) + 32 * root.scaleFactor)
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
                visible: details.showSong
                font.pixelSize: 16 * root.scaleFactor; font.weight: Font.DemiBold
                textFormat: Text.PlainText; elide: Text.ElideRight
                color: "white"
            }
            Text {
                width: parent.width
                id: artistLine
                text: [root.artist, root.player.album].filter(Boolean).join("  ·  ")
                visible: details.showArtist
                textFormat: Text.PlainText; elide: Text.ElideRight
                font.pixelSize: 13 * root.scaleFactor; color: "#ced0df"
            }
            Text {
                id: qualityLine
                objectName: "musicQuality"
                width: parent.width
                text: (root.meter ? root.title + "   ·   " : "") + root.quality; textFormat: Text.PlainText; elide: Text.ElideRight
                font.pixelSize: 12 * root.scaleFactor; font.weight: Font.Medium
                color: Qt.lighter(root.accent, 1.45)
            }
        }
    }
}
