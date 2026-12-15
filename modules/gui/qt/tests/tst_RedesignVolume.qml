// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtTest
import "../player/qml/redesign"

TestCase {
    id: testCase
    name: "JuxtopposedVolume"
    width: 1280; height: 720
    visible: true; when: windowShown
    property var wheelEvents: []
    RedesignPlayerView {
        id: player
        anchors.fill: parent
        started: true; hasVideo: true
        volume: 0.75
        maxVolume: 1.25
        onVolumeRequested: value => volume = value
        onVolumeWheelRequested: event => testCase.wheelEvents.push({x: event.angleDelta.x, y: event.angleDelta.y})
    }
    SignalSpy { id: moved; target: player; signalName: "volumeRequested" }
    SignalSpy { id: mute; target: player; signalName: "muteRequested" }
    function slider() { return findChild(player, "volumeSlider") }
    function init() {
        slider().focus = false
        testCase.forceActiveFocus()
        player.presentationOnly = false
        player.volume = 0.75
        player.muted = false
        player.maxVolume = 1.25
        wheelEvents = []; moved.clear(); mute.clear()
        mouseMove(testCase, 600, 300)
    }
    function test_sliderForwardsVerticalAndHorizontalWheelInput() {
        mouseWheel(slider(), 40, 14, 0, 120)
        compare(wheelEvents.length, 1); compare(wheelEvents[0].y, 120)
        mouseWheel(slider(), 40, 14, 0, -240)
        compare(wheelEvents.length, 2); compare(wheelEvents[1].y, -240)
        mouseWheel(slider(), 40, 14, 120, 0)
        compare(wheelEvents.length, 3); compare(wheelEvents[2].x, 120)
        compare(moved.count, 0) // Scrolling does not use the clamped drag value.
    }
    function test_presentationDoesNotChangeVolume() {
        player.presentationOnly = true
        mouseWheel(slider(), 40, 14, 0, 120)
        compare(wheelEvents.length, 0)
    }
    function test_smallWheelDeltasAreNotRoundedToFullSteps() {
        for (let i = 0; i < 8; ++i)
            mouseWheel(slider(), 40, 14, 0, 15)
        compare(wheelEvents.length, 8)
        compare(wheelEvents.reduce((sum, event) => sum + event.y, 0), 120)
        compare(moved.count, 0)
    }
    function test_muteButtonForwardsWheelAndStillAcceptsClicks() {
        const button = findChild(player, "muteButton")
        mouseWheel(button, button.width / 2, button.height / 2, 0, 120)
        compare(wheelEvents.length, 1); compare(wheelEvents[0].y, 120)
        compare(mute.count, 0)
        mouseClick(button)
        compare(mute.count, 1)
    }
    function test_draggingStillWorks() {
        mousePress(slider(), 20, 14)
        mouseMove(slider(), 70, 14)
        mouseRelease(slider(), 70, 14)
        verify(moved.count > 0)
        verify(player.volume > 0.75 && player.volume <= player.maxVolume)
    }
    function test_unavailableVolumeDoesNotShowOrSendANegativeLevel() {
        player.volume = -1
        const control = slider()
        verify(!control.enabled)
        compare(findChild(control, "redesignToolTip").text, "Volume")
        compare(findChild(player, "muteButton").iconName, "volume")
        mouseWheel(control, 40, 14, 0, 120)
        mouseClick(control, 50, 14)
        compare(wheelEvents.length, 0)
        compare(moved.count, 0)
        player.volume = 0.5
        verify(control.enabled)
        compare(findChild(control, "redesignToolTip").text, "50%")
        mouseWheel(control, 40, 14, 0, 120)
        compare(wheelEvents.length, 1)
    }
    function test_lineShowsFilledAndEmptySections() {
        const control = slider()
        const track = findChild(control, "volumeLineBackground")
        const fill = findChild(control, "volumeLineFill")
        verify(waitForRendering(control))
        const image = testImages.grabWindow(testCase)
        for (const [fraction, color] of [[.25, control.theme.accent], [.9, control.theme.hover]]) {
            const p = image.point(track, track.width * fraction, track.height / 2)
            for (const [channel, value] of [["red", color.r], ["green", color.g], ["blue", color.b]])
                fuzzyCompare(image[channel](p.x, p.y), Math.round(value * 255), 1)
        }
        compare(fill.height, track.height)
    }
    function test_handleFollowsLevelAndTooltipShowsActualVolume() {
        const control = slider()
        const fill = findChild(control, "volumeLineFill")
        const handle = findChild(control, "volumeLineHandle")
        for (const level of [0, 0.25, 0.75, 1.25, 2, 1, 0.5]) {
            player.volume = level
            compare(control.currentVolume, level)
            const width = control.width - control.leftPadding - control.rightPadding
            fuzzyCompare(fill.width, Math.min(level / player.maxVolume, 1) * width, 0.01)
            fuzzyCompare(handle.x + handle.width / 2, fill.width, 0.01)
            compare(findChild(control, "redesignToolTip").text, Math.round(level * 100) + "%")
        }
        player.muted = true
        verify(fill.parent.opacity < 1)
        // Wheel input uses the backend level even above the displayed range.
        player.volume = 2
        mouseWheel(control, 40, 14, 0, -120)
        compare(wheelEvents.length, 1)
        compare(moved.count, 0)
        compare(control.currentVolume, 2)
    }
}
