// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls.Basic as C
import VLC.MainInterface
import VLC.Player
import VLC.Playlist

Item {
    id: root
    Component.onCompleted: {
        refreshEpisodes()
        console.debug("Play queue panel ready", episodes.length, "disc playlists")
    }
    property real scaleFactor: 1
    property color accentColor: "#d37918"
    property bool lightTheme: false
    property Component videoBackdropContent
    property int tab: 0
    property bool floating: false
    property var episodes: []
    readonly property var tabs: episodes.length > 0
        ? [qsTr("Queue"), qsTr("Bookmarks"), qsTr("Chapters"), qsTr("Episodes")]
        : [qsTr("Queue"), qsTr("Bookmarks"), qsTr("Chapters")]

    function refreshEpisodes() {
        const titles = Player.titles
        const rows = []
        const bonuses = new Map()
        // Direct play can include many short titles, with the main feature
        // in the middle. Menu mode can interleave non-playlist entries.
        const labels = [qsTr("Main feature"), qsTr("Alternate edition"),
                        qsTr("With extras"), qsTr("Bonus feature")]
        for (let i = 0; i < titles.count; ++i) {
            const idx = titles.index(i, 0)
            const name = titles.data(idx, Qt.DisplayRole)
            const match = /^(?:(.+?) · )?([0-9]{5}\.mpls\b.*)$/i.exec(name)
            if (!match) continue

            // Keep the original model index and display text for selection.
            // Disc metadata can append " | Episode name" before the duration.
            const prefix = match[1] || ""
            const playlist = match[2]
            const separator = playlist.indexOf(" | ")
            const duration = playlist.search(/ \[\d+:\d{2}(?::\d{2})?\]$/)
            const episode = separator < 0 ? "" : playlist.slice(separator + 3,
                duration > separator ? duration : undefined)
            const details = separator < 0 ? playlist : playlist.slice(0, separator)
                + (duration > separator ? playlist.slice(duration) : "")
            const rank = labels.indexOf(prefix)
            const row = { index: i, title: name, current: !!titles.data(idx, Qt.CheckStateRole),
                          label: prefix && episode ? prefix + " · " + episode : prefix || episode,
                          details: details, rank: rank >= 0 ? rank : prefix ? labels.length : labels.length + 1 }
            // Localized extras can share a name and runtime but use different
            // subtitle playlists. Keep every playable candidate and its index.
            const key = prefix === labels[3] && episode.trim() && duration > separator
                ? JSON.stringify([prefix, episode, playlist.slice(duration)]) : ""
            const group = key && bonuses.get(key)
            if (group) {
                group.variants.push(row)
                if (row.current) Object.assign(group, row)
            } else {
                const entry = Object.assign({ order: i, variants: [row] }, row)
                if (key) bonuses.set(key, entry)
                rows.push(entry)
            }
        }
        rows.sort((a, b) => a.rank - b.rank || a.order - b.order)
        episodes = rows
        if (tab === 3 && !rows.length) tab = 0
    }

    function selectEpisode(row) {
        const titles = Player.titles
        if (!row || row.index >= titles.count) return
        const idx = titles.index(row.index, 0)
        if (titles.data(idx, Qt.DisplayRole) === row.title)
            titles.setData(idx, true, Qt.CheckStateRole)
    }

    Connections {
        target: Player.titles
        function onModelReset() { root.refreshEpisodes() }
        function onDataChanged() { root.refreshEpisodes() }
    }
    property Component queueContent
    signal closeRequested()
    readonly property RedesignTheme theme: RedesignTheme { scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        Rectangle {
            Layout.fillWidth: true; height: theme.dp(root.floating ? 60 : 50); color: root.floating ? theme.panel : theme.field
            radius: theme.dp(root.floating ? 14 : 10)
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: theme.dp(14); color: parent.color }
            Text {
                anchors.centerIn: parent; visible: root.floating
                text: root.tabs[root.tab] || ""
                color: theme.foreground; font.pixelSize: theme.dp(16)
            }
            RedesignButton {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                visible: root.floating
                scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
                iconName: "more"; text: qsTr("Queue views")
                enabled: root.floating || root.tab === 0
                onClicked: viewsMenu.toggleFrom(this)
                RedesignActionMenu {
                    id: viewsMenu
                    videoBackdropContent: root.videoBackdropContent
                    scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
                    checkedAction: String(root.tab)
                    onAboutToShow: entries = [
                        { action: "0", label: qsTr("Queue"), icon: "queue" },
                        { action: "1", label: qsTr("Bookmarks"), icon: "bookmarks", enabled: MainCtx.mediaLibraryAvailable },
                        { action: "2", label: qsTr("Chapters"), icon: "chapters" },
                        ...(root.episodes.length > 0 ? [{ action: "3", label: qsTr("Episodes"), icon: "episodes" }] : []),
                        { action: "save", label: qsTr("Save queue to file"), enabled: !!queueBody.item && queueBody.item.itemCount > 0 },
                        { action: "clear", label: qsTr("Clear queue"), enabled: !!queueBody.item && queueBody.item.itemCount > 0 },
                        { action: "close", label: qsTr("Close queue") }
                    ]
                    onActionRequested: action => {
                        if (action === "0" || action === "1" || action === "2" || action === "3") root.tab = Number(action)
                        else if (action === "close") root.closeRequested()
                        else if (queueBody.item) queueBody.item.runAction(action)
                    }
                }
            }
            RowLayout {
                visible: !root.floating
                anchors.fill: parent; anchors.leftMargin: theme.dp(14); anchors.rightMargin: theme.dp(14)
                spacing: theme.dp(root.tabs.length === 4 ? 4 : 18)
                Repeater {
                    model: root.tabs
                    RedesignButton {
                        required property int index
                        required property string modelData
                        objectName: "queueTab_" + index
                        Layout.fillWidth: true; Layout.fillHeight: true; Layout.preferredWidth: 1
                        scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
                        readonly property bool labelsOnly: root.tabs.length === 4 && root.width >= theme.dp(330)
                        caption: labelsOnly || root.width > theme.dp(root.tabs.length * 120) ? modelData : ""
                        captionMaximumWidth: labelsOnly ? width - theme.dp(4) : Infinity
                        text: modelData; selected: root.tab === index
                        iconName: labelsOnly ? "" : ["queue", "bookmarks", "chapters", "episodes"][index]
                        selectedIconName: labelsOnly ? "" : ["queue", "bookmarks-two-tone", "chapters-two-tone", "episodes"][index]
                        iconSize: theme.dp(20)
                        captionFontSize: 12
                        captionSpacing: labelsOnly ? 0 : 8
                        captionVerticalOffset: 0.875
                        topPadding: 0; bottomPadding: theme.dp(2)
                        selectedForeground: theme.foreground
                        selectedIconForeground: theme.playerLabel
                        iconForeground: root.lightTheme ? Qt.lighter(theme.foreground, 1.5) : "#404040"
                        iconDetailColor: selected ? theme.menuAccent : iconForeground
                        foreground: root.lightTheme ? Qt.lighter(theme.foreground, 1.5) : theme.playerLabel
                        background: Rectangle { color: parent.hovered ? theme.hover : "transparent"; radius: theme.dp(6) }
                        enabled: index !== 1 || MainCtx.mediaLibraryAvailable
                        onClicked: root.tab = index
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: theme.dp(2); color: theme.accent; visible: root.tab === index }
                    }
                }
            }
        }
        Loader { id: queueBody; Layout.fillWidth: true; Layout.fillHeight: true; visible: root.tab === 0; active: visible; sourceComponent: root.queueContent }
        Loader {
            Layout.fillWidth: true; Layout.fillHeight: true
            visible: root.tab === 1; active: visible && MainCtx.mediaLibraryAvailable
            source: active ? "qrc:///qt/qml/VLC/Player/RedesignBookmarks.qml" : ""
            onLoaded: {
                item.scaleFactor = Qt.binding(() => root.scaleFactor)
                item.lightTheme = Qt.binding(() => root.lightTheme)
                item.accentColor = Qt.binding(() => root.accentColor)
                item.videoBackdropContent = Qt.binding(() => root.videoBackdropContent)
            }
        }
        RedesignActionMenu {
            id: versions
            objectName: "discEpisodeVersions"
            scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
            videoBackdropContent: root.videoBackdropContent
            function showFrom(anchor, group) {
                entries = group.variants.map(row => ({ action: String(row.index), label: row.details, row: row }))
                checkedAction = group.current ? String(group.index) : ""
                toggleFrom(anchor)
            }
            onActionRequested: action => {
                const entry = entries.find(item => item.action === action)
                if (entry) root.selectEpisode(entry.row)
            }
        }
        ListView {
            id: episodeList
            objectName: "discEpisodeList"
            Layout.fillWidth: true; Layout.fillHeight: true
            Layout.leftMargin: theme.dp(12); Layout.rightMargin: theme.dp(12)
            visible: root.tab === 3
            clip: true
            model: root.episodes
            C.ScrollBar.vertical: C.ScrollBar {}
            delegate: RedesignButton {
                id: episodeRow
                required property var modelData
                required property int index
                objectName: "discEpisode_" + index
                width: episodeList.width
                readonly property string label: modelData.label || qsTr("On disc %1").arg(index + 1)
                readonly property string details: modelData.details
                height: Math.max(theme.dp(64), episodeText.implicitHeight + theme.dp(18))
                scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
                selected: modelData.current
                text: label + " " + details
                tooltipTextFormat: Text.PlainText
                rightPadding: versionButton.visible ? versionButton.width + theme.dp(12) : 0
                onClicked: root.selectEpisode(modelData)
                RedesignButton {
                    id: versionButton
                    objectName: "discVersions_" + episodeRow.index
                    visible: episodeRow.modelData.variants.length > 1
                    anchors.right: parent.right; anchors.rightMargin: theme.dp(6)
                    anchors.verticalCenter: parent.verticalCenter
                    scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
                    caption: qsTr("%1 versions").arg(episodeRow.modelData.variants.length)
                    text: qsTr("Choose a version of %1").arg(episodeRow.label)
                    tooltipTextFormat: Text.PlainText
                    filled: true
                    onClicked: versions.showFrom(this, episodeRow.modelData)
                }
                contentItem: Column {
                    id: episodeText
                    spacing: theme.dp(3)
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: episodeRow.selected ? qsTr("Playing · %1").arg(episodeRow.label) : episodeRow.label
                        font.pixelSize: theme.dp(15); font.weight: Font.DemiBold
                        color: episodeRow.selected ? theme.accent : theme.foreground
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: episodeRow.details
                        font.pixelSize: theme.dp(13); color: theme.playerLabel
                    }
                }
                background: Rectangle {
                    radius: theme.dp(6)
                    color: episodeRow.selected ? theme.selected : episodeRow.hovered ? theme.hover : "transparent"
                    border.color: episodeRow.visualFocus ? theme.accent : "transparent"
                }
            }
        }
        RedesignChaptersView {
            Layout.fillWidth: true; Layout.fillHeight: true
            visible: root.tab === 2
            scaleFactor: root.scaleFactor; lightTheme: root.lightTheme; accentColor: root.accentColor
            chaptersModel: Player.chapters
            onChapterRequested: index => Player.chapters.selectChapter(index)
        }
    }
}
