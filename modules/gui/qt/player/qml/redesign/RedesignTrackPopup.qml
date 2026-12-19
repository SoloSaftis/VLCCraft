// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C

C.Popup {
    id: root
    property Component videoBackdropContent
    // The device list is read once upstream; re-read it so hotplugged outputs show up.
    onAboutToShow: {
        if (root.audioDevices) root.audioDevices.refresh()
        scroll.contentItem.contentY = 0
    }
    onPageChanged: if (visible) scroll.contentItem.contentY = 0

    function reveal(choice) {
        const view = scroll.contentItem
        const top = choice.mapToItem(trackChoices, 0, 0).y
        if (top < view.contentY)
            view.contentY = top
        else if (top + choice.height > view.contentY + view.height)
            view.contentY = Math.min(top, top + choice.height - view.height)
    }
    // Cheap: copies the list PipeWire already keeps; refresh() is a no-op when unchanged.
    property int deviceRefreshInterval: 2000
    Timer {
        interval: root.deviceRefreshInterval
        repeat: true
        running: root.opened && root.page === "audio" && !!root.audioDevices
        onTriggered: root.audioDevices.refresh()
    }
    Timer {
        interval: 6000
        repeat: true
        triggeredOnStart: true
        running: root.opened && root.page === "audio" && !!root.audioDevices
        onTriggered: if (root.audioDevices?.refreshReceiver) root.audioDevices.refreshReceiver()
    }
    property real scaleFactor: 1
    property color accentColor: "#d37918"
    property bool lightTheme: false
    property string page: "subtitles"
    property Item placementArea: parent
    readonly property Item tooltipTrigger: parent && ("tooltipEnabled" in parent) ? parent : null
    // Cancel a pending hint while this button owns an open popup.
    Binding {
        target: root.tooltipTrigger
        property: "tooltipEnabled"
        value: false
        when: root.visible && !!root.tooltipTrigger
        restoreMode: Binding.RestoreBindingOrValue
    }

    property real bottomLimit: placementArea ? placementArea.height - theme.dp(54) : 0
    property bool qualityAvailable: false
    readonly property bool dense: qualityAvailable && page !== "subtitles" && height < theme.dp(440)
    property bool qualityVisible: false
    property string hdrStatus: ""
    signal qualityRequested()
    property var videoTracks
    property var audioTracks
    property var subtitleTracks
    property bool canAddTracks: true
    property var audioDevices
    readonly property var currentTracks: page === "video" ? videoTracks : page === "audio" ? audioTracks : subtitleTracks
    readonly property RedesignTheme theme: RedesignTheme { scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor }
    signal preferencesRequested(string page)
    signal selectionRequested(var model, int index, bool selected)
    signal disableRequested(var model)
    signal addTracksRequested(string page)
    signal editTracksRequested(string page)
    width: Math.max(0, Math.min(placementArea.width - theme.dp(40), theme.dp(520)))
    height: Math.max(0, Math.min(bottomLimit - theme.dp(80), theme.dp(524),
        theme.compactMenus ? trackChoices.implicitHeight + theme.dp(82) : Infinity))
    padding: 0
    margins: theme.dp(20)
    topMargin: theme.dp(60)
    bottomMargin: placementArea ? placementArea.height - bottomLimit + theme.dp(20) : 0
    focus: true
    closePolicy: C.Popup.CloseOnEscape | C.Popup.CloseOnPressOutsideParent
    background: Rectangle {
        color: theme.floatingPanel; radius: theme.dp(10)
        Loader {
            anchors.fill: parent
            z: -1
            active: root.visible
            sourceComponent: root.videoBackdropContent
        }
    }
    function toggleFrom(anchor, requestedPage) {
        if (visible && page === requestedPage) { close(); return }
        page = requestedPage
        // Exclude the opening button from outside-click dismissal. Its next
        // click must close this popup, rather than dismiss and reopen it.
        parent = anchor
        const left = Math.max(theme.dp(20), Math.min(anchor.mapToItem(placementArea, 0, 0).x, placementArea.width - width - theme.dp(20)))
        const top = Math.max(theme.dp(60), bottomLimit - height - theme.dp(20))
        const point = placementArea.mapToItem(anchor, left, top)
        x = point.x; y = point.y
        open()
    }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: theme.dp(theme.compactMenus || root.dense ? 34 : 50)
            Layout.maximumHeight: theme.dp(theme.compactMenus || root.dense ? 34 : 50)
            color: theme.field
            radius: theme.dp(10)
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: parent.height / 2; color: parent.color }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: theme.dp(14); anchors.rightMargin: theme.dp(14)
                spacing: theme.dp(18)
                Repeater {
                    model: [{key: "video", label: qsTr("Video"), icon: "video"}, {key: "audio", label: qsTr("Audio"), icon: "audio"}, {key: "subtitles", label: qsTr("Subtitles"), icon: "subtitles"}]
                    RedesignButton {
                        required property var modelData
                        objectName: "trackTab_" + modelData.key
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1
                        scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
                        text: modelData.label; caption: theme.compactMenus || root.width > theme.dp(360) ? text : ""; iconName: theme.compactMenus ? "" : "nav-" + modelData.key
                        iconSize: theme.dp(20); captionFontSize: 12; captionSpacing: 8
                        topPadding: 0; bottomPadding: theme.dp(2)
                        selected: root.page === modelData.key
                        selectedIconName: modelData.key + "-two-tone"
                        selectedForeground: theme.foreground
                        selectedIconForeground: modelData.key === "video" ? theme.accent : theme.playerLabel
                        iconForeground: root.lightTheme ? Qt.lighter(theme.foreground, 1.5) : "#404040"
                        foreground: root.lightTheme ? Qt.lighter(theme.foreground, 1.5) : theme.playerLabel
                        iconDetailColor: selected ? modelData.key === "video" ? theme.playerLabel : theme.menuAccent : iconForeground
                        background: Rectangle { color: parent.hovered ? theme.hover : "transparent"; border.width: parent.visualFocus ? 1 : 0; border.color: theme.accent }
                        onClicked: root.page = modelData.key
                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: parent.width; height: root.theme.dp(2)
                            color: root.theme.accent
                            visible: root.page === parent.modelData.key
                        }
                    }
                }
            }
        }
        C.ScrollView {
            id: scroll
            objectName: "trackScrollView"
            Layout.fillWidth: true; Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true
            ColumnLayout {
                id: trackChoices
                width: scroll.availableWidth
                spacing: 0
                RedesignButton {
                    visible: root.qualityAvailable && root.page !== "subtitles"
                    objectName: "toggleQualityOverlay"
                    Layout.fillWidth: true
                    Layout.preferredHeight: theme.dp(root.dense ? 24 : 32)
                    Layout.margins: theme.dp(root.dense ? 4 : 8)
                    scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
                    caption: root.qualityVisible ? qsTr("Hide playback quality") : qsTr("Show playback quality")
                    text: caption
                    background: Rectangle { color: parent.hovered ? root.theme.hover : root.theme.field; radius: root.theme.dp(5) }
                    onClicked: { root.qualityRequested(); root.close() }
                }
                Text {
                    readonly property string profile: root.audioDevices && root.audioDevices.outputProfile || ""
                    visible: root.page === "audio" && profile.length > 0
                    Layout.fillWidth: true
                    Layout.leftMargin: theme.dp(14)
                    Layout.rightMargin: theme.dp(14)
                    readonly property string receiver: root.audioDevices?.receiverStatus || ""
                    text: receiver.length ? profile + "\n" + receiver : profile
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    font.pixelSize: theme.dp(12)
                    color: theme.settingsHeading
                }
                RedesignTracks {
                    objectName: "embeddedTrackChoices"
                    Layout.fillWidth: true
                    scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
                    menuMode: true; dense: root.dense
                    onRevealRequested: choice => root.reveal(choice)
                    heading: count > 1 && root.page === "video" ? qsTr("Embedded · Highest resolution first")
                        : count > 1 && root.page === "audio" ? qsTr("Embedded · Best match first")
                        : qsTr("Embedded Tracks")
                    hdrStatus: root.page === "video" ? root.hdrStatus : ""
                    trackModel: root.currentTracks
                    allowDisable: true
                    trackGroup: 0
                    onSelectionRequested: (index, selected) => root.selectionRequested(trackModel, index, selected)
                    onDisableRequested: root.disableRequested(trackModel)
                }
                RedesignTracks {
                    id: externalChoices
                    objectName: "externalTrackChoices"
                    Layout.fillWidth: true
                    Layout.topMargin: root.theme.dp(9)
                    visible: root.page === "subtitles" || count > 0
                    scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
                    menuMode: true; dense: root.dense
                    onRevealRequested: choice => root.reveal(choice)
                    heading: qsTr("External Tracks"); trackModel: root.currentTracks
                    hdrStatus: root.page === "video" ? root.hdrStatus : ""
                    trackGroup: 1; showEmptyMessage: false
                    editableTracks: root.page !== "video"; canEditTracks: root.canAddTracks
                    onSelectionRequested: (index, selected) => root.selectionRequested(trackModel, index, selected)
                    onEditRequested: { root.close(); root.editTracksRequested(root.page) }
                    onAddRequested: { root.close(); root.addTracksRequested(root.page) }
                }
                Rectangle {
                    visible: root.page === "audio"
                    Layout.fillWidth: true; Layout.preferredHeight: theme.dp(1)
                    Layout.topMargin: theme.dp(12)
                    color: theme.border
                }
                RedesignTracks {
                    objectName: "outputDeviceChoices"
                    Layout.fillWidth: true
                    visible: root.page === "audio"
                    scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
                    menuMode: true; dense: root.dense
                    onRevealRequested: choice => root.reveal(choice)
                    heading: qsTr("Output Device"); trackModel: root.audioDevices
                    refreshable: true
                    onRefreshRequested: if (root.audioDevices) root.audioDevices.refresh()
                    onSelectionRequested: (index, selected) => root.selectionRequested(trackModel, index, selected)
                }

            }
        }
        RedesignButton {
            objectName: "trackPreferencesButton"
            Layout.fillWidth: true
            Layout.preferredHeight: theme.dp(32); Layout.maximumHeight: theme.dp(32)
            Layout.margins: theme.dp(theme.compactMenus || root.dense ? 8 : 20)
            scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
            caption: qsTr("Show Preferences"); text: caption
            background: Rectangle { color: parent.hovered ? root.theme.hover : root.theme.field; radius: root.theme.dp(4); border.width: parent.visualFocus ? 1 : 0; border.color: root.theme.accent }
            onClicked: { root.close(); root.preferencesRequested(root.page) }
        }
    }
}
