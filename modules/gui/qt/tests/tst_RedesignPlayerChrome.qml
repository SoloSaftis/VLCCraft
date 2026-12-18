// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtTest
import "../player/qml/redesign"

TestCase {
    id: testCase
    name: "JuxtopposedPlayerChrome"
    width: 1920; height: 1080
    visible: true; when: windowShown
    RedesignPlayerView {
        id: player
        anchors.fill: parent
        started: true; hasVideo: true; seekable: true
        hasPrevious: true; hasNext: true
        timeText: "00:02:10"; lengthText: "00:25:40"
        mediaTitle: "The Wand S01E11"; mediaFolderTitle: "S01"
        videoContent: Rectangle { color: "#2d2b29" }
    }
    SignalSpy { id: playSpy; target: player; signalName: "togglePlayback" }
    SignalSpy { id: volumeSpy; target: player; signalName: "volumeRequested" }
    SignalSpy { id: fullscreenSpy; target: player; signalName: "fullscreenRequested" }
    SignalSpy { id: closeSpy; target: player; signalName: "closeRequested" }
    function item(name) { return findChild(player, name) }
    function point(name) { return item(name).mapToItem(player, 0, 0) }
    function settledDefault() {
        tryVerify(() => player.layoutReady && player.controlsHeight === 54
                  && Math.abs(point("seekBar").x - 254) < 1
                  && Math.abs(item("seekBar").width - 1226) < 1
                  && item("mainMenuButton").parent.objectName !== "customHeaderLeft")
    }
    function init() {
        player.hdrStatus = ""
        player.playerLayout = JSON.stringify(player.layoutModel.inlineLayout()); player.layoutModel.reload()
        player.menuBarEntries = []; player.scaleFactor = 1; player.lightTheme = false
        player.libraryOpen = false; player.libraryExpanded = false
        player.addonPanels = []; player.panelOpen = ""; player.settingsPage = ""
        player.discMenu = false; player.resumeAvailable = false; player.autoHideMode = 1
        player.fullscreen = false; player.controlsHideTimeout = 1800
        player.fullscreenControlsOpacity = 1
        player.maximized = false
        player.showWindowButtons = true
        player.customMenuOpen = false
        testCase.width = 1920; testCase.height = 1080
        player.mediaTitle = "The Wand S01E11"; player.mediaFolderTitle = "S01"
        playSpy.clear(); volumeSpy.clear(); fullscreenSpy.clear(); closeSpy.clear()
        settledDefault()
    }
    SignalSpy { id: actionSpy; target: player; signalName: "customActionRequested" }
    function test_bottomLoops() {
        actionSpy.clear()
        player.playerLayout = ""; player.layoutModel.reload()
        tryVerify(() => player.layoutReady && item("customButton_repeat").visible)
        verify(waitForRendering(player))
        for (const id of ["repeat", "abLoop"]) {
            const button = item("customButton_" + id)
            verify(button.visible)
            verify(button.mapToItem(player, 0, 0).y > player.height - 80)
            mouseClick(button)
            compare(actionSpy.signalArguments[actionSpy.count - 1][0], id)
        }
        player.customControlStates = {abLoop: {enabled: false}, repeat: {checked: true, badge: "1"}}
        tryCompare(item("customButton_abLoop"), "enabled", false)
        compare(item("customButton_repeat").selected, true)
        player.customControlStates = ({})
    }
    function test_narrowVideoTimeline() {
        testCase.width = 517
        testCase.height = 617
        player.showWindowButtons = false
        player.playerLayout = ""
        player.layoutModel.reload()
        tryVerify(() => player.layoutReady && player.controlsHeight === 90)
        const elapsed = item("elapsedTimeLabel")
        const seek = item("seekBar")
        verify(elapsed.visible)
        compare(elapsed.color, Qt.rgba(1, 1, 1, 1))
        verify(point("elapsedTimeLabel").x + elapsed.width <= point("seekBar").x)
        compare(item("seekRail").height, 4)
        verify(seek.height >= 28)
        const row = item("playbackButtonRow")
        const left = item("customFooterLeft"), center = item("customFooterCenter"), right = item("customFooterRight")
        tryVerify(() => row.scale < 1 && row.scale > 0 && left.x + left.width <= center.x
                  && center.x + center.width <= right.x)
        fuzzyCompare(center.mapToItem(player, center.width / 2, 0).x, player.width / 2, 1)
        player.lightTheme = true
        compare(elapsed.color, Qt.rgba(1, 1, 1, 1))
        testCase.width = 1280
        tryCompare(row, "scale", 1)
    }
    function test_nativeTitleResizeAndMaximize() {
        player.showWindowButtons = false
        for (let i = 0; i < 12; ++i) {
            player.maximized = i % 2 === 0
            testCase.width = player.maximized ? 1920 : 640 + i
            testCase.height = player.maximized ? 1080 : 400 + i
            const header = item("redesignHeader")
            tryCompare(header, "width", testCase.width)
            verify(!item("windowTitleBanner").visible)
            verify(!item("windowCloseButton").visible)
            const button = item("fullscreenButton")
            tryVerify(() => button.visible && button.width > 0 &&
                button.mapToItem(player, button.width, 0).x <= player.width)
            mouseClick(button)
            compare(fullscreenSpy.count, i + 1)
        }
    }
    function test_titleScrollsOnlyOnOverflow() {
        testCase.width = 497
        player.playerLayout = ""
        player.layoutModel.reload()
        const banner = item("windowTitleBanner")
        tryVerify(() => banner.visible && banner.width > 100)
        verify(!banner.scrolling)
        player.mediaTitle = "Long title with a very long subtitle and an extended edition release date (2026)"
        tryVerify(() => banner.scrolling)
        const strip = banner.children[0]
        tryVerify(() => strip.mapToItem(banner, 0, 0).x < -1, 3500)
        testCase.width = 1440
        tryVerify(() => !banner.scrolling && strip.mapToItem(banner, 0, 0).x >= 0)
        testCase.width = 497
        tryVerify(() => banner.scrolling)
        player.mediaTitle = "Short title"
        tryVerify(() => !banner.scrolling)
    }
    QtObject {
        id: sender
        signal castRefresh()
        onSampleChanged: if (rendererManager.useRenderer) castRefresh()
        property QtObject rendererManager: QtObject { property bool useRenderer: false }
        property var sample: ({})
        function castStats() { return sample }
    }
    SignalSpy { id: dragFinishSpy; target: player; signalName: "seekDragFinished" }
    function test_castRefreshDuringSeek_data() {
        return [{tag: "Cast", protocol: "Google Cast"}, {tag: "AirPlay", protocol: "AirPlay 2"}]
    }
    function test_castRefreshDuringSeek(data) {
        const seek = item("seekBar")
        dragFinishSpy.clear()
        try {
            player.playerLayout = ""; player.layoutModel.reload()
            player.hasVideo = false
            player.castController = sender
            sender.rendererManager.useRenderer = true
            sender.sample = {protocol: data.protocol, device: "TV", video: "HEVC"}
            player.position = 0.15
            tryVerify(() => player.layoutReady && player.controlsHeight === 90 && seek.value === 0.15)
            verify(waitForRendering(player))
            mousePress(seek, seek.width / 2, seek.height / 2)
            mouseMove(seek, seek.width * 0.75, seek.height / 2)
            verify(seek.dragActive)
            const target = seek.value
            fuzzyCompare(target, 0.75, 0.02)
            // The receiver reports progress from before the seek until release.
            for (let tick = 1; tick <= 4; ++tick) {
                player.position = 0.15 + tick / 100
                sender.sample = Object.assign({}, sender.sample, {speed: tick + " Mbps"})
                tryCompare(item("castMetric_speed"), "text", tick + " Mbps")
                compare(seek.value, target)
                compare(dragFinishSpy.count, 0)
            }
            mouseRelease(seek, seek.width * 0.75, seek.height / 2)
            tryCompare(dragFinishSpy, "count", 1)
            compare(dragFinishSpy.signalArguments[0][1], true)
            fuzzyCompare(dragFinishSpy.signalArguments[0][0], target, 0.002)
            // Normal progress and intentional backward jumps must both get through.
            for (const position of [target, 0.8, 0, 0.01, 0.15, 0.08]) {
                player.position = position
                sender.castRefresh()
                tryCompare(seek, "value", position)
            }
            compare(dragFinishSpy.count, 1)
        } finally {
            if (seek.pressed) mouseRelease(seek)
            player.position = 0
            sender.sample = ({})
            sender.rendererManager.useRenderer = false
            player.castController = null
            player.hasVideo = true
        }
    }
    function test_castControlsAcrossWindowChanges() {
        try {
            player.playerLayout = ""; player.layoutModel.reload()
            player.castController = sender
            tryVerify(() => player.layoutReady && item("customButton_repeat").visible)
            actionSpy.clear()
            for (let i = 0; i < 9; ++i) {
                const protocol = ["AirPlay 2", "Google Cast", ""][i % 3]
                player.hasVideo = !protocol
                sender.rendererManager.useRenderer = !!protocol
                sender.sample = protocol ? {protocol: protocol, device: "Room", video: "HEVC"} : ({})
                sender.castRefresh()
                player.maximized = i % 2 === 0
                testCase.width = player.maximized ? 1920 : 630
                testCase.height = player.maximized ? 1080 : 440
                player.timeText = "00:00:0" + i
                tryCompare(item("elapsedTimeLabel"), "text", player.timeText)
                tryCompare(item("playbackQualityOverlay"), "visible", !!protocol)
                if (protocol) compare(player.castMetrics.protocol, protocol)
                const repeat = item("customButton_repeat")
                tryVerify(() => repeat.visible && repeat.mapToItem(player, 0, 0).y > player.height - 90)
                verify(waitForRendering(player))
                mouseClick(repeat)
                compare(actionSpy.count, i + 1)
                compare(actionSpy.signalArguments[i][0], "repeat")
                mouseClick(item("playButton"))
                compare(playSpy.count, i + 1)
            }
        } finally {
            player.timeText = "00:02:10"
            sender.sample = ({})
            sender.rendererManager.useRenderer = false
            player.castController = null
            player.hasVideo = true
        }
    }
    SignalSpy { id: metricsSpy; target: player; signalName: "castMetricsChanged" }
    function test_castRefreshOnlyPublishesChanges() {
        try {
            player.castController = sender
            sender.rendererManager.useRenderer = true
            sender.sample = {protocol: "AirPlay 2", device: "TV", speed: "12 Mbps"}
            tryCompare(item("castMetric_speed"), "text", "12 Mbps")
            metricsSpy.clear()
            for (let n = 0; n < 10; ++n)
                sender.castRefresh()
            sender.sample = {device: "TV", speed: "12 Mbps", protocol: "AirPlay 2"}
            compare(metricsSpy.count, 0)
            sender.sample = {protocol: "AirPlay 2", device: "TV", speed: "14 Mbps"}
            compare(metricsSpy.count, 1)
            tryCompare(item("castMetric_speed"), "text", "14 Mbps")
            sender.sample = {protocol: "AirPlay 2", device: "TV"}
            compare(metricsSpy.count, 2)
            verify(!item("castMetric_speed").visible)
        } finally {
            sender.sample = ({})
            sender.rendererManager.useRenderer = false
            player.castController = null
        }
    }
    function test_castStatsWithoutLocalVideo() {
        const panel = item("playbackQualityOverlay")
        try {
            player.hasVideo = false
            player.castController = sender
            sender.sample = {protocol: "Google Cast", device: "<b>Room</b>", source: "720×576",
                             video: "HEVC", audio: "AAC", scale: "3840×2160",
                             speed: "12 Mb/s", bitrate: "16 Mb/s"}
            verify(!panel.visible)
            sender.rendererManager.useRenderer = true
            sender.castRefresh()
            tryVerify(() => panel.visible)
            verify(panel.x + panel.width <= player.width && panel.x > player.width / 2)
            compare(item("castMetric_device").text, "<b>Room</b>")
            compare(item("castMetric_device").textFormat, Text.PlainText)
            compare(item("castMetric_speed").text, "12 Mb/s")
            compare(item("castMetric_bitrate").text, "16 Mb/s")
            mouseClick(item("closeQuality"))
            tryVerify(() => !panel.visible)
            sender.sample = Object.assign({}, sender.sample, {speed: "14 Mb/s"})
            tryCompare(item("castMetric_speed"), "text", "14 Mb/s", 2200)
            verify(!panel.visible)
            mouseClick(item("qualityToggle"))
            tryVerify(() => panel.visible)
            player.showStatistics = true
            testCase.width = 480
            tryVerify(() => !item("playbackStatisticsOverlay").visible)
            sender.sample = {protocol: "AirPlay 2", device: "Speaker", audio: "ALAC"}
            tryCompare(item("castMetric_audio"), "text", "ALAC", 2200)
            verify(!item("castMetric_video").visible)
            sender.sample = {protocol: "AirPlay 2", device: "TV", status: "Connecting…",
                             link: "Unknown", decoder: "80 Mbps"}
            tryCompare(item("castMetric_status"), "text", "Connecting…", 2200)
            compare(item("castMetric_decoder").text, "80 Mbps")
            compare(item("castMetric_link").text, "Unknown")
            mouseClick(item("closeQuality"))
            verify(!panel.visible)
            sender.sample = Object.assign({}, sender.sample, {status: "Disconnected"})
            tryCompare(item("castMetric_status"), "text", "Disconnected", 2200)
            verify(panel.visible)
            sender.sample = ({})
            sender.rendererManager.useRenderer = false
            tryVerify(() => !panel.visible)
            verify(!player.showQuality)
            verify(item("playbackStatisticsOverlay").visible)
        } finally {
            player.castController = null
            sender.rendererManager.useRenderer = false
            player.showStatistics = false
            player.hasVideo = true
            testCase.width = 1920
        }
    }
    function test_qualityOverlay() {
        player.videoQuality = ["3840×2160", "HEVC", "HDR PQ", "23.976 fps"]
        player.audioQuality = ["Dolby Digital", "5.1", "48 kHz", "640 kb/s"]
        player.outputProfile = "Receiver · HDMI · 8 ch PCM"
        player.hdrStatus = "HDR10+ → SDR"
        compare(player.qualityBadge, "2160p  ·  HDR10+ → SDR")
        compare(player.videoDetails, "3840×2160  ·  HEVC  ·  23.976 fps")
        const overlay = item("playbackQualityOverlay")
        verify(!overlay.visible)
        mouseClick(item("qualityToggle"))
        tryVerify(() => overlay.visible)
        player.videoQuality = ["1920×1080", "H.264"]
        player.hdrStatus = ""
        player.interlaced = true
        compare(player.qualityBadge, "1080i")
        mouseClick(item("closeQuality"))
        tryVerify(() => !overlay.visible)
        player.interlaced = false
        player.videoQuality = []
        player.audioQuality = []
        player.outputProfile = ""
    }
    function test_upscaleBadge() {
        player.videoQuality = ["720×576", "MPEG-2"]
        player.interlaced = true
        player.upscaleStatus = "720×576 → 3840×2160"
        compare(player.qualityBadge, "AI  720×576 → 3840×2160")
        compare(player.videoDetails, "720×576  ·  MPEG-2")
        for (const engine of ["Intel VSR", "AMD VideoSR", "RTX VSR", "LiveActionSR", "LiveActionSR Balanced", "LiveActionSR Quality"]) {
            player.upscaleEngine = engine
            compare(player.qualityBadge, engine + "  720×576 → 3840×2160")
        }
        player.upscaleEngine = ""
        player.scaleState = "fallback"
        player.upscaleStatus = "1280×720 → 3779×2126"
        compare(player.qualityBadge, "Standard scaling (fallback)  1280×720 → 3779×2126")
        player.upscaleStatus = "1280×720 → 3840×2160"
        compare(player.qualityBadge, "Standard scaling (fallback)  1280×720 → 3840×2160")
        player.scaleState = "standard"
        compare(player.qualityBadge, "Standard scaling  1280×720 → 3840×2160")
        player.upscaleStatus = "720×576 → 720×576"
        compare(player.qualityBadge, "576i")
        player.upscaleStatus = "1280×720 → 3840×2160"
        player.scaleState = "starting"
        compare(player.qualityBadge, "Preparing upscaler  1280×720 → 3840×2160")
        player.scaleState = ""
        player.upscaleStatus = "fallback"
        compare(player.qualityBadge, "576i  ·  Standard scaling (fallback)")
        player.upscaleStatus = ""
        compare(player.qualityBadge, "576i")
        player.interlaced = false
        player.videoQuality = []
    }
    function test_hdrBadge() {
        const badge = item("hdrStatusBadge")
        verify(!badge.visible)
        player.hdrStatus = "Dolby Vision → HDR10"
        tryVerify(() => badge.visible)
        player.hasVideo = false
        verify(!badge.visible)
        player.hasVideo = true
        player.playerLayout = ""; player.layoutModel.reload()
        tryVerify(() => player.layoutReady && badge.visible)
        player.hdrStatus = ""
        verify(!badge.visible)
    }
    function alternate() {
        const model = player.layoutModel
        model.begin(); model.move("timeline", "above", 0)
        for (const id of ["previous", "play", "next"]) model.move(id, "footerCenter", model.layout.zones.footerCenter.length)
        for (const id of ["menu", "library", "divider:1", "folder", "title"]) model.move(id, "footerLeft", model.layout.zones.footerLeft.length)
        model.move("fullscreen", "footerRight", model.layout.zones.footerRight.length)
        tryVerify(() => item("mainMenuButton").parent.objectName === "customFooterLeft")
        tryVerify(() => Math.abs(point("seekBar").x - 104) < 1 && Math.abs(point("seekBar").y - 986) < 1)
    }
    function test_defaultEpisodesButtonSitsBetweenSettingsAndQueue() {
        verify(!item("episodesButton").visible)
        player.addonPanels = [{id: "org.hakone.episodes/episodes", name: "Episodes", label: "Show the other episodes", available: true,
            iconMarkup: "<path d=\"M4 6h16\" stroke=\"COLOR\"/>"}]
        compare(player.layoutModel.layout.zones.footerRight.slice(-3), ["settings", "addon:org.hakone.episodes/episodes", "queue"])
        compare(item("episodesButton").iconMarkup, "<path d=\"M4 6h16\" stroke=\"COLOR\"/>")
        tryVerify(() => item("episodesButton").visible
            && point("playbackSettingsButton").x + item("playbackSettingsButton").width <= point("episodesButton").x
            && point("episodesButton").x + item("episodesButton").width <= point("queueButton").x)
    }
    function test_settingsPanelFollowsButton() {
        const panel = item("redesignRightPanel")
        const button = item("playbackSettingsButton")
        const right = player.width - panel.width - 20
        mouseClick(button)
        compare(player.settingsPage, "playback")
        tryCompare(panel, "x", right)
        mouseClick(button)

        player.playerLayout = ""
        player.layoutModel.reload()
        tryVerify(() => point("playbackSettingsButton").x < player.width / 2)
        mouseClick(button)
        tryCompare(panel, "x", 20)
        player.settingsPage = "audio"
        compare(panel.x, 20)
        mouseClick(item("libraryToggleButton"))
        tryCompare(player, "settingsPage", "")
        verify(player.libraryOpen)
        mouseClick(button)
        tryCompare(player, "libraryOpen", false)
        compare(player.settingsPage, "playback")
        mouseClick(item("queueButton"))
        tryCompare(player, "queueOpen", true)
        compare(panel.x, right)
        mouseClick(item("queueButton"))
    }
    function test_settingsButtonClosesEverySettingsPage_data() {
        return ["playback", "video", "audio", "subtitles"].map(page => ({tag: page, page: page}))
    }
    function test_settingsButtonClosesEverySettingsPage(data) {
        const button = item("playbackSettingsButton")
        player.settingsPage = data.page
        verify(button.selected)
        mouseClick(button)
        compare(player.settingsPage, "")
        verify(!button.selected)
        mouseClick(button)
        compare(player.settingsPage, "playback")
        mouseClick(button)
        compare(player.settingsPage, "")
    }
    function test_alternateNavigationUsesReferenceDividerSpacing_data() {
        return [{tag: "normal", scale: 1}, {tag: "fractional", scale: 1.125}]
    }
    function test_alternateNavigationUsesReferenceDividerSpacing(data) {
        alternate()
        player.scaleFactor = data.scale
        // Qt layouts round each control independently at fractional scales.
        const tolerance = data.scale === 1 ? 1 : 3
        const divider = player.chromeItems["divider:1"]
        // The text menu has no fixed width. Exercise it with a real entry.
        player.menuBarEntries = [{key: "media", text: "Media"}]
        tryVerify(() => item("mainMenuButton").width > 0)
        const menuWidth = () => item("mainMenuButton").width
        tryVerify(() => Math.abs(divider.mapToItem(player, 0, 0).x - menuWidth() - 69 * data.scale) < tolerance)
        const folderIcon = findChild(item("mediaFolderButton"), "redesignButtonIcon")
        verify(folderIcon)
        tryVerify(() => Math.abs(folderIcon.mapToItem(player, 0, 0).x - menuWidth() - 81 * data.scale) < tolerance)
        const saved = player.layoutModel.serialize()
        player.layoutModel.finish(true)
        player.playerLayout = JSON.stringify(player.layoutModel.inlineLayout())
        player.layoutModel.reload()
        player.scaleFactor = 1
        settledDefault()
        player.scaleFactor = data.scale
        player.playerLayout = saved
        tryVerify(() => Math.abs(divider.mapToItem(player, 0, 0).x - menuWidth() - 69 * data.scale) < tolerance)
        tryVerify(() => Math.abs(folderIcon.mapToItem(player, 0, 0).x - menuWidth() - 81 * data.scale) < tolerance)
    }
    function test_fullscreenOpacityBlendsBackgroundWithoutFadingControls_data() {
        return [{tag: "dark quarter", light: false, alpha: 0.25},
                {tag: "light quarter", light: true, alpha: 0.25},
                {tag: "dark solid", light: false, alpha: 1},
                {tag: "light solid", light: true, alpha: 1}]
    }
    function test_fullscreenOpacityBlendsBackgroundWithoutFadingControls(data) {
        player.lightTheme = data.light
        player.fullscreenControlsOpacity = data.alpha
        player.fullscreen = true
        player.controlsHideTimeout = 10000
        player.revealControls()
        tryCompare(player, "topVisible", true); tryCompare(player, "bottomVisible", true)
        const header = item("redesignHeader"), toolbar = item("redesignToolbar")
        const alpha = Math.min(Qt.platform.os === "linux" ? 0.58 : 0.78, data.alpha)
        fuzzyCompare(header.color.a, alpha, 0.0001)
        fuzzyCompare(toolbar.color.a, alpha, 0.0001)
        compare(header.opacity, 1); compare(toolbar.opacity, 1); compare(item("playButton").opacity, 1)
        wait(30)
        const image = testImages.grabWindow(player)
        const video = Qt.color("#2d2b29")
        for (const y of [2, player.height - 2]) {
            const chrome = y === 2 && !data.light ? Qt.color("black") : player.theme.background
            const expected = ["r", "g", "b"].map(channel => Math.round(255 * (video[channel] * (1 - alpha) + chrome[channel] * alpha)))
            const p = image.point(player, 400, y)
            verify(Math.abs(image.red(p.x, p.y) - expected[0]) <= 2)
            verify(Math.abs(image.green(p.x, p.y) - expected[1]) <= 2)
            verify(Math.abs(image.blue(p.x, p.y) - expected[2]) <= 2)
        }
        player.fullscreen = false
        fuzzyCompare(header.color.a, alpha, 0.0001); fuzzyCompare(toolbar.color.a, alpha, 0.0001)
    }
    function test_windowButtonsRecoverAfterScaledCustomLayout() {
        alternate(); player.scaleFactor = 1.125
        wait(20)
        player.playerLayout = JSON.stringify(player.layoutModel.inlineLayout()); player.layoutModel.reload(); player.scaleFactor = 1
        settledDefault()
        player.maximized = true
        const close = item("windowCloseButton")
        tryCompare(close, "width", 42); tryCompare(close, "height", 40)
        tryVerify(() => close.mapToItem(player, close.width, 0).x === player.width
                  && close.mapToItem(player, close.width, 0).y === 0)
    }
    function test_closeReachesScreenCornerWithoutMovingIcon_data() {
        return [{tag: "maximized", max: true, scale: 1},
                {tag: "fullscreen", full: true, scale: 1},
                {tag: "scaled", max: true, scale: 1.5}]
    }
    function test_closeReachesScreenCornerWithoutMovingIcon(data) {
        player.scaleFactor = data.scale
        const close = item("windowCloseButton")
        verify(close !== null)
        const icon = findChild(close, "redesignButtonIcon")
        tryVerify(() => close.visible && close.mapToItem(player, close.width, 0).x === player.width - player.theme.dp(6))
        // Let hover and press animations from the previous case settle.
        mouseMove(player, width / 2, height / 2)
        tryCompare(icon.parent, "scale", 1)
        const before = icon.mapToItem(player, 0, 0)
        const titleWidth = item("mediaTitleControl").width
        player.maximized = !!data.max; player.fullscreen = !!data.full
        tryVerify(() => close.mapToItem(player, close.width, 0).x === player.width && close.mapToItem(player, 0, 0).y === 0)
        compare(close.mapToItem(player, close.width, 0).x, player.width)
        compare(close.mapToItem(player, 0, 0).y, 0)
        compare(icon.mapToItem(player, 0, 0), before)
        compare(item("mediaTitleControl").width, titleWidth)
        mouseClick(player, player.width - 1, 0)
        compare(closeSpy.count, 1)
        close.forceActiveFocus(); keyClick(Qt.Key_Space)
        compare(closeSpy.count, 2)
    }
    function test_customCloseCornerFollowsTheActualControl() {
        player.maximized = true
        alternate()
        player.playerLayout = player.layoutModel.serialize()
        tryVerify(() => !player.layoutModel.editing)
        verify(waitForRendering(player))
        mouseClick(player, player.width - 1, 0)
        compare(closeSpy.count, 1)
        player.layoutModel.begin()
        player.layoutModel.move("close", "footerRight", player.layoutModel.layout.zones.footerRight.length)
        player.playerLayout = player.layoutModel.serialize()
        tryVerify(() => item("windowCloseButton").parent.objectName === "customFooterRight")
        mouseClick(player, player.width - 1, 0)
        compare(closeSpy.count, 1)
        mouseClick(item("windowCloseButton"))
        compare(closeSpy.count, 2)
    }
    function test_hiddenWindowButtonsKeepTheirOuterMargin() {
        player.showWindowButtons = false; player.maximized = true
        const fullscreen = item("fullscreenButton")
        tryVerify(() => fullscreen.mapToItem(player, fullscreen.width, 0).x === player.width - player.theme.dp(6))
        mouseClick(player, player.width - 1, 0)
        compare(closeSpy.count, 0)
    }
    function test_referenceAlternateMovesRealControls_data() {
        return [{tag: "dark"}, {tag: "light", light: true}]
    }
    function test_referenceAlternateMovesRealControls(data) {
        player.lightTheme = !!data.light
        const seek = item("seekBar"), play = item("playButton"), volume = item("volumeSlider")
        const video = item("redesignViewport")
        const originalHeight = video.height
        alternate()
        compare(item("seekBar"), seek); compare(item("playButton"), play); compare(item("volumeSlider"), volume)
        compare(player.controlsHeight, 108)
        compare(item("seekBar").width, 1712)
        compare(point("playButton").x + play.width / 2, width / 2)
        compare(item("fullscreenButton").parent.objectName, "customFooterRight")
        compare(item("mediaTitleControl").parent.objectName, "customFooterLeft")
        compare(video.height, originalHeight)
        compare(video.height, player.height)
        compare(player.positionSliderY, point("seekBar").y)
        mouseClick(play); compare(playSpy.count, 1)
        mouseClick(item("fullscreenButton")); compare(fullscreenSpy.count, 1)
        mouseClick(volume, volume.width / 2, volume.height / 2); verify(volumeSpy.count > 0)
    }
    function test_cancelRestoresOriginalParentsAndGeometry() {
        const menuParent = item("mainMenuButton").parent
        const playParent = item("playButton").parent
        const timelineParent = item("timelineControl").parent
        alternate(); player.layoutModel.cancel()
        settledDefault()
        compare(item("mainMenuButton").parent, menuParent)
        compare(item("playButton").parent, playParent)
        compare(item("timelineControl").parent, timelineParent)
        compare(player.controlsHeight, 54)
        compare(point("playButton").x, 58)
        compare(player.positionSliderY, point("seekBar").y)
    }
    function test_removedControlAndRestoredControl() {
        player.layoutModel.begin(); player.layoutModel.remove("subtitles")
        tryVerify(() => !item("subtitleButton").visible)
        player.layoutModel.move("subtitles", "headerLeft", 0)
        tryVerify(() => item("subtitleButton").visible && item("subtitleButton").parent.objectName === "customHeaderLeft")
        mouseClick(item("subtitleButton"))
        player.layoutModel.cancel(); settledDefault()
        verify(item("subtitleButton").visible)
    }
    function test_discMenuIdleEdges() {
        player.controlsHideTimeout = 60
        player.fullscreen = true
        player.discMenu = true
        player.resumeAvailable = true
        player.autoHideMode = 0
        mouseMove(player, width / 2, height / 2)
        tryCompare(player, "topVisible", false)
        tryCompare(player, "bottomVisible", false)
        mouseMove(player, width / 2, 2)
        tryCompare(player, "topVisible", true)
        verify(!player.bottomVisible)
        tryCompare(player, "topVisible", false)
        mouseMove(player, width / 2, height - 2)
        tryCompare(player, "bottomVisible", true)
        verify(!player.topVisible)
        tryCompare(player, "bottomVisible", false)
        player.customMenuOpen = true
        wait(100)
        verify(player.topVisible && player.bottomVisible)
        player.customMenuOpen = false
        player.discMenu = false
        verify(player.topVisible && player.bottomVisible)
    }
    function test_fullscreenHeaderReturnsToBlackAndHidesAtRest() {
        player.controlsHideTimeout = 60
        player.lightTheme = false
        player.discMenu = false
        for (let i = 0; i < 3; ++i) {
            player.fullscreen = true
            mouseMove(player, 450, 100); mouseMove(player, 450, 2)
            const header = item("redesignHeader")
            verify(header.visible)
            compare(header.color.r + header.color.g + header.color.b, 0)
            tryCompare(player, "topVisible", false)
            mouseMove(player, 450, 2); wait(30)
            verify(!header.visible)
            player.fullscreen = false
            verify(header.visible)
        }
    }
    function test_editingKeepsFullscreenControlsVisible() {
        player.controlsHideTimeout = 30; player.fullscreen = true
        player.layoutModel.begin()
        mouseMove(player, width / 2, height / 2)
        wait(60)
        verify(player.topVisible); verify(player.bottomVisible)
        player.layoutModel.cancel()
        tryCompare(player, "topVisible", false)
        tryCompare(player, "bottomVisible", false)
    }
    function test_customMenuKeepsFullscreenControlsVisible() {
        player.controlsHideTimeout = 30; player.fullscreen = true
        player.customMenuOpen = true
        mouseMove(player, width / 2, height / 2)
        wait(60)
        verify(player.topVisible); verify(player.bottomVisible)
        player.customMenuOpen = false
        tryCompare(player, "topVisible", false); tryCompare(player, "bottomVisible", false)
    }
    function test_savedLayoutAppliesWithoutEditor() {
        alternate()
        const saved = player.layoutModel.serialize()
        player.playerLayout = saved
        verify(!player.layoutModel.editing)
        // Saving collapses the editor's drop row to the 36 px timeline.
        tryVerify(() => Math.abs(point("seekBar").y - 998) < 1)
        compare(player.controlsHeight, 90)
        player.playerLayout = JSON.stringify(player.layoutModel.inlineLayout()); settledDefault()
        compare(player.controlsHeight, 54)
    }
    function test_panelsDoNotMoveVideoWithAlternateLayout() {
        alternate()
        const video = item("redesignViewport"), bounds = video.mapToItem(player, 0, 0), size = Qt.size(video.width, video.height)
        player.libraryOpen = true; player.settingsPage = "video"
        wait(170)
        compare(video.mapToItem(player, 0, 0), bounds); compare(Qt.size(video.width, video.height), size)
        player.settingsPage = ""; player.queueOpen = true
        compare(video.mapToItem(player, 0, 0), bounds); compare(Qt.size(video.width, video.height), size)
        player.queueOpen = false
    }
    function test_alternateLayoutAtSmallSizesAndScale_data() {
        return [{tag: "small", w: 640, h: 360, scale: 1},
                {tag: "medium", w: 900, h: 600, scale: 1},
                {tag: "wide", w: 1280, h: 720, scale: 1},
                {tag: "scaled", w: 1920, h: 1080, scale: 1.5}]
    }
    function test_alternateLayoutAtSmallSizesAndScale(data) {
        alternate()
        player.mediaTitle = "A long media title that must not cover the playback controls"
        player.mediaFolderTitle = "A long folder name that must not cover the playback controls"
        testCase.width = data.w; testCase.height = data.h; player.scaleFactor = data.scale
        const left = item("customFooterLeft"), center = item("customFooterCenter"), right = item("customFooterRight")
        tryVerify(() => {
            const l = left.mapToItem(player, 0, 0), c = center.mapToItem(player, 0, 0), r = right.mapToItem(player, 0, 0)
            return l.x + left.width + 10 * data.scale <= c.x && c.x + center.width + 10 * data.scale <= r.x
        })
        compare(item("mediaTitleControl").visible, data.w > 1200 * data.scale)
        tryVerify(() => Math.abs(point("seekBar").y - (data.h - 94 * data.scale)) <= 1)
        compare(player.positionSliderY, point("seekBar").y)
        mouseClick(item("playButton")); compare(playSpy.count, 1)
    }
}
