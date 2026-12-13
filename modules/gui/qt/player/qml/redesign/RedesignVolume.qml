// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Templates as T
import QtQuick.Controls.Basic as C

T.Slider {
    id: root
    property real scaleFactor: 1
    property color accentColor: "#d37918"
    property bool lightTheme: false
    property bool muted: false
    // The audio level can exceed the slider's configured visual range.
    property real currentVolume: value
    readonly property bool volumeAvailable: Number.isFinite(currentVolume) && currentVolume >= 0
    enabled: volumeAvailable
    signal wheelRequested(var event)
    readonly property RedesignTheme theme: RedesignTheme { scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor }
    implicitWidth: theme.dp(130)
    implicitHeight: theme.dp(28)
    from: 0
    to: 1.25
    stepSize: 0.05
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.name: qsTr("Volume")
    padding: 0
    handle: Item { width: 0; height: 0 }
    // Keep wheel input separate from slider dragging: VLC's volume commands
    // can reach 200%, regardless of the configured drag range.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        onWheel: event => {
            root.wheelRequested(event)
            event.accepted = true
        }
    }
    // A thin line filled with the accent colour up to the level, and the level
    // in percent next to it.
    readonly property real shownVolume: volumeAvailable ? (pressed ? value : currentVolume) : 0
    rightPadding: theme.dp(40)
    background: Item {
        id: line
        readonly property real trackWidth: Math.max(0, root.width - root.leftPadding - root.rightPadding)
        Item {
            x: root.leftPadding; width: line.trackWidth; height: parent.height
            opacity: !root.enabled ? 0.35 : root.muted ? 0.4 : 1
            Rectangle {
                objectName: "volumeLineBackground"
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width; height: theme.dp(4); radius: height / 2
                color: theme.hover
            }
            Rectangle {
                objectName: "volumeLineFill"
                anchors.verticalCenter: parent.verticalCenter
                width: root.visualPosition * parent.width; height: theme.dp(4); radius: height / 2
                color: theme.accent
            }
            // 100 %: the range of the line goes above it.
            Rectangle {
                visible: root.to > 1
                x: parent.width / root.to - width / 2
                anchors.verticalCenter: parent.verticalCenter
                width: theme.dp(1); height: theme.dp(10)
                color: theme.foreground; opacity: 0.6
            }
            Rectangle {
                objectName: "volumeLineHandle"
                x: root.visualPosition * parent.width - width / 2
                anchors.verticalCenter: parent.verticalCenter
                width: theme.dp(root.hovered || root.pressed ? 12 : 8); height: width; radius: width / 2
                color: theme.accent
            }
        }
        Text {
            objectName: "volumePercent"
            x: root.leftPadding + line.trackWidth + theme.dp(8)
            anchors.verticalCenter: parent.verticalCenter
            width: root.rightPadding - theme.dp(8)
            text: root.volumeAvailable ? qsTr("%1%").arg(Math.round(root.shownVolume * 100)) : ""
            color: root.lightTheme ? theme.bright : "#ffffff"
            opacity: root.muted ? 0.5 : 1
            font.pixelSize: theme.dp(12)
            horizontalAlignment: Text.AlignLeft
        }
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            radius: theme.dp(4)
            border.width: root.visualFocus ? theme.dp(1) : 0
            border.color: theme.accent
        }
    }
    RedesignToolTip { theme: root.theme; text: root.volumeAvailable ? qsTr("%1%").arg(Math.round((root.pressed ? root.value : root.currentVolume) * 100)) : root.Accessible.name; visible: root.hovered || root.visualFocus || root.pressed; delay: 0 }
}
