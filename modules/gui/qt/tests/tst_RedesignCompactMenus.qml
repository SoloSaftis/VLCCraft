// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtTest
import "../player/qml/redesign"

TestCase {
    id: testCase
    name: "JuxtopposedCompactMenus"
    width: 1100; height: 900
    visible: true; when: windowShown
    QtObject {
        id: redesignAppearance
        property bool compactMenus: false
        property bool backdropBlurEnabled: true
    }
    ListModel { id: recentFiles; Component.onCompleted: append({id: 42, url: "/videos/cat.mkv"}) }
    RedesignMenu {
        id: menu; parent: testCase
        recentModel: recentFiles
        profiles: [{id: "movies", name: "Movies"}]
        selectedProfile: "movies"
    }
    RedesignActionMenu {
        id: actions; parent: testCase
        entries: [{action: "play", label: "Play", icon: "play"},
                  {action: "shuffle", label: "Shuffle", icon: "shuffle", checked: true}]
    }
    RedesignComboBox {
        id: combo; x: 500; y: 20; width: 280
        model: [{label: "Flat", curve: [0,0,0], iconName: "visual-waveform"}, {label: "Bass", curve: [6,2,0], iconName: "visual-scope"}]
        textRole: "label"; showCurvePreviews: true; showIcons: true
    }
    QtObject {
        id: store
        property int revision: 0
        property var playerPresets: [{id: "movies", name: "Movies"}]
        property string selectedPlayerPreset: "movies"
        property string errorMessage: ""
        property bool pendingPlayerPreset: false
        function selectPlayerPreset(id) { selectedPlayerPreset = id; revision++ }
    }
    RedesignPlayerPreset { id: preset; x: 500; y: 650; width: 320; backend: store }
    RedesignTrackPopup { id: tracks; parent: testCase; placementArea: testCase }
    SignalSpy { id: triggered; target: actions; signalName: "actionRequested" }

    function init() {
        redesignAppearance.compactMenus = false
        menu.scaleFactor = actions.scaleFactor = combo.scaleFactor = preset.scaleFactor = tracks.scaleFactor = 1
        triggered.clear()
    }
    function cleanup() {
        menu.dismiss(); actions.dismiss(); combo.popup.close(); tracks.close()
        tracks.page = "subtitles"
        tracks.audioTracks = tracks.subtitleTracks = undefined
        streams.clear()
        trackSelection.clear()
        findChild(preset, "playerPresetActions").dismiss()
        findChild(preset, "playerPresetMenu").close()
        redesignAppearance.compactMenus = false
    }
    function test_mainAndNestedMenusUpdateLive() {
        menu.popup(testCase, Qt.point(20,20))
        tryCompare(menu, "opened", true)
        for (const compact of [true, false, true]) {
            redesignAppearance.compactMenus = compact
            compare(menu.width, compact ? 280 : 375)
            compare(menu.itemAt(0).implicitHeight, compact ? 28 : 48)
            compare(menu.itemAt(0).contentItem.children[0].visible, !compact)
            menu.currentIndex = 8
            menu.itemAt(8).forceActiveFocus()
            keyClick(Qt.Key_Right)
            const submenu = menu.itemAt(8).subMenu
            tryCompare(submenu, "opened", true)
            compare(submenu.itemAt(0).implicitHeight, compact ? 28 : 48)
            verify(submenu.itemAt(0).contentItem.children[0].visible)
            verify(submenu.itemAt(0).checked)
            keyClick(Qt.Key_Escape)
            tryCompare(submenu, "visible", false)
        }
    }
    function test_actionIconsHideAndSelectionMarksRemain() {
        actions.popup(testCase, Qt.point(20,20))
        tryCompare(actions, "opened", true)
        redesignAppearance.compactMenus = true
        compare(actions.itemAt(0).implicitHeight, 28)
        verify(!actions.itemAt(0).contentItem.children[0].visible)
        verify(actions.itemAt(1).contentItem.children[2].visible)
        compare(actions.itemAt(1).contentItem.children[2].opacity, 1)
        actions.itemAt(0).forceActiveFocus()
        keyClick(Qt.Key_Return)
        compare(triggered.count, 1)
        compare(triggered.signalArguments[0][0], "play")
    }
    function test_comboChoicesHidePreviewsAndKeepSelection() {
        combo.popup.open()
        tryCompare(combo.popup, "opened", true)
        const list = combo.popup.contentItem
        tryVerify(() => list.itemAtIndex(0) !== null)
        const row = list.itemAtIndex(0)
        compare(row.implicitHeight, 34)
        redesignAppearance.compactMenus = true
        compare(row.implicitHeight, 28)
        verify(!findChild(row, "choiceCurvePreview").visible)
        verify(!findChild(row, "choiceIcon").visible)
        verify(findChild(row, "choiceSelectionMark").visible)
        compare(combo.currentIndex, 0)
        redesignAppearance.compactMenus = false
        compare(row.implicitHeight, 34)
        verify(findChild(row, "choiceCurvePreview").visible)
        verify(findChild(row, "choiceIcon").visible)
    }
    function test_presetActionsRemainAccessible() {
        redesignAppearance.compactMenus = true
        const dropdown = findChild(preset, "playerPresetMenu")
        dropdown.open()
        tryCompare(dropdown, "opened", true)
        compare(dropdown.contentItem.currentItem.height, 28)
        keyClick(Qt.Key_Right)
        const submenu = findChild(preset, "playerPresetActions")
        tryCompare(submenu, "opened", true)
        compare(submenu.itemAt(0).implicitHeight, 28)
        compare(submenu.itemAt(0).text, "Rename")
    }
    function test_tracksRetainSelectionAndTextActions() {
        redesignAppearance.compactMenus = true
        tracks.open()
        tryCompare(tracks, "opened", true)
        tryVerify(() => tracks.height < 524)
        const embedded = findChild(tracks, "embeddedTrackChoices")
        compare(findChild(embedded, "disableTracks").implicitHeight, 28)
        const external = findChild(tracks, "externalTrackChoices")
        compare(findChild(external, "addExternalTracks").caption, "Add")
        compare(findChild(external, "addExternalTracks").iconName, "")
        verify(findChild(findChild(embedded, "disableTracks"), "selectionMark").visible)
    }
    ListModel { id: streams; dynamicRoles: true }
    SignalSpy { id: trackSelection; target: tracks; signalName: "selectionRequested" }
    // ListModel converts JS arrays to nested models. Give Array.from the
    // same indexed strings it would see from the native QStringList role.
    function quality(fields) {
        const result = {length: fields.length}
        fields.forEach((field, index) => result[index] = field)
        return result
    }
    function test_trackMetadataAndScrolling() {
        for (let i = 0; i < 12; ++i) {
            const title = "English · Dolby TrueHD 7.1 (" + (i + 1) + ")"
            streams.append({display: title, displayLabel: title, checked: i === 0,
                            trackQuality: quality(["ENG", "Dolby TrueHD", "7.1", "Lossless", "24-bit", "96 kHz", "4480 kb/s"])})
        }
        tracks.audioTracks = streams
        tracks.page = "audio"
        tracks.open()
        tryCompare(tracks, "opened", true)
        const embedded = findChild(tracks, "embeddedTrackChoices")
        const row = findChild(embedded, "trackChoice_11")
        const view = findChild(tracks, "trackScrollView").contentItem
        tryVerify(() => view.contentHeight > view.height)
        compare(row.text, "English · Dolby TrueHD 7.1 (12)")
        compare(row.details, "ENG  ·  Lossless  ·  24-bit  ·  96 kHz  ·  4480 kb/s")
        verify(row.description.includes("4480 kb/s"))
        row.forceActiveFocus(Qt.TabFocusReason)
        tryVerify(() => view.contentY > 0 && row.mapToItem(view, 0, row.height).y <= view.height + 1)
        keyClick(Qt.Key_Space)
        compare(trackSelection.count, 1)
        compare(trackSelection.signalArguments[0][1], 11)
        tracks.page = "subtitles"
        tryCompare(view, "contentY", 0)
    }
    function test_externalSubtitleDetailsWrap() {
        redesignAppearance.compactMenus = true
        streams.append({display: "Norwegian", displayLabel: "Norwegian (2)", checked: true,
                        external: true, sourceName: "movie.mks", sourceUri: "file:///movie.mks",
                        trackQuality: quality(["NOR", "Blu-ray PGS", "Bitmap", "Forced"])})
        const area = createTemporaryObject(smallArea, testCase)
        const popup = createTemporaryObject(smallPopup, area, {placementArea: area, subtitleTracks: streams})
        popup.open()
        tryCompare(popup, "opened", true)
        const row = findChild(findChild(popup, "externalTrackChoices"), "trackChoice_0")
        const details = findChild(row, "trackDetails")
        compare(row.text, "movie.mks")
        compare(row.details, "Norwegian (2)  ·  NOR  ·  Blu-ray PGS  ·  Bitmap  ·  Forced")
        tryVerify(() => details.lineCount > 1 && !details.truncated)
        tryVerify(() => details.mapToItem(row, 0, details.height).y <= row.height)
        verify(row.description.includes("file:///movie.mks"))
        verify(row.description.includes("Blu-ray PGS"))
        popup.close()
    }
    Component { id: smallArea; Item { width: 360; height: 520 } }
    Component { id: smallPopup; RedesignTrackPopup {} }
    function test_compactGeometryScales() {
        redesignAppearance.compactMenus = true
        menu.scaleFactor = actions.scaleFactor = 1.5
        compare(menu.width, 420)
        compare(menu.itemAt(0).implicitHeight, 42)
        actions.popup(testCase, Qt.point(20,20))
        tryCompare(actions, "opened", true)
        compare(actions.itemAt(0).implicitHeight, 42)
    }
}
