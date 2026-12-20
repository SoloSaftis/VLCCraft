// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Window
import QtQuick.Controls.Basic as DiscControls
import VLC.MainInterface
import VLC.Player
import VLC.Playlist
import VLC.Style
import VLC.Util
import VLC.Dialogs
import VLC.Network
import VLC.Menus as Menus
import VLC.Widgets as Widgets

FocusScope {
    id: rootPlayer
    property var pagePrefix: []
    readonly property real positionSliderY: view.positionSliderY
    readonly property ColorContext colorContext: ColorContext { palette: VLCStyle.palette; colorSet: ColorContext.Window }
    readonly property bool resumeAvailable: Player.canRestorePlayback
    property int queueTab: 0
    property string subtitleReplacementTicket: ""
    function openTrackDialog(page) {
        if (page === "audio") { DialogsProvider.loadAudioFile(); return }
        if (subtitleReplacementTicket.length) return
        const registry = typeof AddonUiRegistry === "undefined" ? null : AddonUiRegistry
        subtitleReplacementTicket = registry ? registry.executeReplacement("actions.subtitles.open@1", {}) : ""
        if (!subtitleReplacementTicket.length) DialogsProvider.loadSubtitlesFile()
    }
    Connections {
        target: typeof AddonUiRegistry === "undefined" ? null : AddonUiRegistry
        function onReplacementFinished(ticket, success) {
            if (ticket !== rootPlayer.subtitleReplacementTicket) return
            rootPlayer.subtitleReplacementTicket = ""
            if (!success) DialogsProvider.loadSubtitlesFile()
        }
    }
    RedesignAddonWindow {
        id: addonWindow
        registry: typeof AddonUiRegistry === "undefined" ? null : AddonUiRegistry
        scaleFactor: view.scaleFactor; accentColor: view.accentColor; lightTheme: view.lightTheme
    }
    RedesignAddonDiscoveryWindow {
        id: discoveryWindow
        backend: typeof AddonDiscovery === "undefined" ? null : AddonDiscovery
        settingsBackend: typeof AddonManager === "undefined" ? null : AddonManager
        scaleFactor: view.scaleFactor; accentColor: view.accentColor; lightTheme: view.lightTheme
        onManageRequested: DialogsProvider.prefsPageDialog("extensions")
    }
    // The projection retains folder state while its lazy source is unloaded.
    PlaylistTreeModel { id: queueTreeModel; treeEnabled: MainCtx.playlistTree }
    property int requestedLibraryCategory: -1
    property var requestedNetworkPlaylist: null
    // The app owns the series model, so add-on panels can read it through
    // media.siblings. A test without the app uses a local one.
    SeriesModel { id: localSeriesModel; objectName: "seriesEpisodeModel" }
    readonly property var seriesModel: typeof redesignSeriesModel !== "undefined" && redesignSeriesModel ? redesignSeriesModel : localSeriesModel
    readonly property var addonPanelRegistry: typeof AddonUiRegistry === "undefined" ? null : AddonUiRegistry
    readonly property var mediaSiblings: typeof redesignMediaSiblings === "undefined" ? null : redesignMediaSiblings
    // The series is found only while an enabled panel can read it.
    readonly property bool seriesWanted: !!addonPanelRegistry && addonPanelRegistry.siblingsWanted
    onSeriesWantedChanged: seriesContextTimer.restart()
    property string panelMediaUrl: ""
    EpisodeMetadata {
        id: episodeMetadata
        objectName: "seriesEpisodeMetadata"
        ctx: MainCtx
        onTitleReady: (url, title, source) => seriesModel.setEpisodeTitle(url, title, source)
    }
    Connections {
        target: seriesModel
        function onWatchStatesRequested(urls, serial) { episodeMetadata.readCached(urls) }
    }
    Timer {
        id: seriesContextTimer; interval: 0
        onTriggered: {
            if (rootPlayer.seriesWanted) {
                episodeMetadata.request(Player.url, Player.seriesContext)
                seriesModel.setCurrent(Player.url, Player.seriesContext)
            }
            if (!rootPlayer.addonPanelRegistry) return
            // A new media gets one context call for each panel; a metadata
            // change only refreshes the open panels.
            const url = String(Player.url || "")
            if (url !== rootPlayer.panelMediaUrl) {
                rootPlayer.panelMediaUrl = url
                rootPlayer.addonPanelRegistry.setPanelMedia({
                    kind: !url.length ? "none" : Player.videoTracks.count > 0 ? "video" : Player.audioTracks.count > 0 ? "audio" : "none",
                    durationMs: Player.length.valid() ? Player.length.toSeconds() * 1000 : 0})
            } else rootPlayer.addonPanelRegistry.refreshPanels()
        }
    }
    Connections {
        target: rootPlayer.addonPanelRegistry
        ignoreUnknownSignals: true
        // A queue button (queue.actions@1) opens its package's player panel
        // in place of the queue.
        function onPanelRequested(panel) { if (view.panelOpen !== panel) view.togglePanel(panel) }
    }
    property string seriesFeedUrl: seriesModel.feed.toString()
    onSeriesFeedUrlChanged: seriesFeed.setSources(seriesFeedUrl ? [{mrl: seriesFeedUrl}] : [])
    NetworkPlaylistModel {
        id: seriesFeed
        ctx: MainCtx
        active: rootPlayer.seriesFeedUrl.length > 0
        onModelReset: seriesFeedUpdate.restart()
        onDataChanged: seriesFeedUpdate.restart()
        onLoadingChanged: seriesFeedUpdate.restart()
    }
    Timer {
        id: seriesFeedUpdate
        interval: 0
        onTriggered: {
            if (!rootPlayer.seriesFeedUrl) return
            const rows = []
            for (let i = 0; i < seriesFeed.count; ++i) {
                const row = seriesFeed.getDataAt(i)
                row.sourceIndex = i
                rows.push(row)
            }
            seriesModel.setFeedEpisodes(Qt.resolvedUrl(rootPlayer.seriesFeedUrl), rows)
            seriesModel.setFeedStatus(seriesFeed.loading, !seriesFeed.loading && !seriesFeed.expanded)
            seriesModel.setProgress(Player.url, Player.position)
        }
    }
    Loader {
        active: MainCtx.mediaLibraryAvailable
        source: active ? "qrc:///qt/qml/VLC/Player/RedesignSeriesMetadata.qml" : ""
        onLoaded: { item.seriesModel = seriesModel; seriesModel.loadStates() }
    }
    // Effects that a click in an add-on panel asked for. The siblings
    // projection checks them; the app runs them on its own paths.
    Connections {
        target: rootPlayer.addonPanelRegistry
        ignoreUnknownSignals: true
        function onPanelEffect(sessionId, packageId, effect, value) {
            if (rootPlayer.mediaSiblings) rootPlayer.mediaSiblings.runEffect(packageId, effect, value)
        }
    }
    Connections {
        target: rootPlayer.mediaSiblings
        ignoreUnknownSignals: true
        function onChanged() { if (rootPlayer.addonPanelRegistry) rootPlayer.addonPanelRegistry.refreshPanels() }
        function onPlayRequested(url, feedIndex, version, fromStart) {
            if (feedIndex >= 0) seriesFeed.playEpisode(feedIndex, version > 0, fromStart)
            else Player.playSeriesEpisode(url, fromStart)
        }
        function onRescanRequested(chooseFolder) {
            if (rootPlayer.seriesFeedUrl) { seriesFeed.setSources([]); seriesFeed.setSources([{mrl: rootPlayer.seriesFeedUrl}]); return }
            if (!chooseFolder) { seriesModel.refresh(); return }
            const folder = DialogsProvider.selectLibraryFolder(seriesModel.folder)
            if (folder.toString()) seriesModel.refresh(folder)
        }
        function onIdentifyRequested() { identityDialog.begin() }
        function onSourceRequested(url) { Qt.openUrlExternally(url) }
    }
    Connections {
        target: DialogsProvider
        function onShowRedesignNetworkPlaylist(urls, name) {
            rootPlayer.requestedNetworkPlaylist = {urls: Array.from(urls), name: name}
            rootPlayer.openLibraryCategory(3)
        }
    }
    function beginCustomization() {
        if (MainCtx.minimalView) MainCtx.minimalView = false
        tracksPopup.close(); customChoice.close()
        view.settingsPage = ""; view.queueOpen = false; view.panelOpen = ""
        view.libraryOpen = false; view.libraryExpanded = false
        customizationPreferences.discard()
        customizationEditor.begin()
    }
    function openLibraryCategory(category) {
        if (category !== 3) requestedNetworkPlaylist = null
        requestedLibraryCategory = category
        view.libraryOpen = true
        Qt.callLater(applyLibraryCategory)
    }
    function applyLibraryCategory() {
        const library = view.libraryItem ? view.libraryItem.contentItem : null
        if (requestedLibraryCategory < 0 || !library) return
        if (requestedLibraryCategory === 3 && requestedNetworkPlaylist && typeof library.openNetworkPlaylist === "function") {
            library.openNetworkPlaylist(requestedNetworkPlaylist.urls, requestedNetworkPlaylist.name)
            requestedNetworkPlaylist = null
        } else library.resetLocation(requestedLibraryCategory)
        requestedLibraryCategory = -1
    }
    readonly property string hdrOption: {
        playerPreferences.revision
        return Qt.platform.os === "linux" && playerPreferences.describe("pl-output-hint").kind === "integer"
            ? "pl-output-hint" : "d3d11-hdr-mode"
    }
    function showCustomChoice(action, anchor) {
        customChoice.mode = action
        if (action === "speed") {
            customChoice.entries = [.25, .5, .75, 1, 1.25, 1.5, 2].map(value => ({action: String(value), label: value + "×"}))
                .concat([{action: "custom", label: qsTr("Custom speed…")}])
        } else if (action === "zoom") {
            customChoice.entries = [{action: "0.25", label: qsTr("1:4 Quarter")}, {action: "0.5", label: qsTr("1:2 Half")},
                {action: "1", label: qsTr("1:1 Original")}, {action: "2", label: qsTr("2:1 Double")},
                {action: "-1", label: qsTr("Fit Inside Window")}, {action: "-2", label: qsTr("Fill Window")},
                {action: "-3", label: qsTr("Fit Window Width")}, {action: "-4", label: qsTr("Fit Window Height")}]
        } else if (hdrOption === "pl-output-hint") {
            customChoice.entries = playerPreferences.describe(hdrOption).choices.map(row =>
                ({action: String(row.value), label: row.label}))
        } else {
            const supported = playerPreferences.describe("d3d11-hdr-mode").choices || []
            customChoice.entries = [{action: "auto", label: qsTr("Auto")}, {action: "never", label: qsTr("Off")},
                {action: "always", label: "HDR10"}, {action: "hdr10plus", label: "HDR10+"},
                {action: "dolbyvision", label: "Dolby Vision"}, {action: "hlg", label: "HLG"}]
                .map(row => Object.assign({}, row, {enabled: supported.some(choice => choice.value === row.action)}))
        }
        customChoice.toggleFrom(anchor)
    }
    function runCustomAction(action, anchor) {
        if (["speed", "hdr", "zoom"].includes(action)) { showCustomChoice(action, anchor); return }
        if (["forward10", "backward10", "forward15", "backward15"].includes(action)) {
            if (!view.seekable) return
            const seconds = Number(action.endsWith("10") ? 10 : 15) * (action.startsWith("backward") ? -1 : 1)
            Player.jumpSeconds(seconds)
        } else if (action === "stop") MainPlaylistController.stop()
        else if (action === "abLoop") Player.toggleABloopState()
        else if (action === "repeat") MainPlaylistController.toggleRepeatMode()
        else if (action === "shuffle") MainPlaylistController.toggleRandom()
        else if (action === "record") Player.toggleRecord()
        else if (action === "snapshot") Player.snapshot()
        else if (action === "pip") { view.libraryOpen = true; view.libraryExpanded = true; view.miniPlayerVisible = true }
        else if (action === "rightSidebar") { view.settingsPage = ""; view.queueOpen = !view.queueOpen }
        else if (action === "quit") DialogsProvider.quit()
        else if (action === "preferences") DialogsProvider.prefsDialog()
        else if (action === "playlists") openLibraryCategory(4)
        else if (action === "properties") DialogsProvider.mediaInfoDialog()
        else if (action === "replay") Player.replay()
        else if (action === "chapterPrevious") Player.chapterPrev()
        else if (action === "chapterNext") Player.chapterNext()
        else if (action === "discMenu") Player.sectionMenu()
        else if (action === "cast") castMenu.popup(anchor.mapToGlobal(0, 0), true)
        else if (action === "episodes") view.togglePanel(view.layoutModel.episodesPanel.slice(6))
        else if (action === "chapters" || action === "bookmarks") {
            const tab = action === "chapters" ? 2 : 1
            if (view.queueOpen && rootPlayer.queueTab === tab) {
                view.queueOpen = false
                return
            }
            rootPlayer.queueTab = tab
            view.settingsPage = ""; view.queueOpen = true
            Qt.callLater(() => { if (view.queueItem) view.queueItem.tab = rootPlayer.queueTab })
        } else if (action === "bookmark") DialogsProvider.addBookmark()
        else if (action === "favorite" && favoriteLoader.item) favoriteLoader.item.toggle()
    }
    readonly property string mediaFolderUrl: {
        const url = String(Player.url || "")
        return url.startsWith("file:") ? url.substring(0, url.lastIndexOf("/") + 1) : ""
    }
    function mediaFolderName() {
        const name = mediaFolderUrl.replace(/\/+$/, "").split("/").pop()
        try { return decodeURIComponent(name) } catch (error) { return name }
    }
    Connections {
        target: Player
        function onInputChanged() { view.refreshSeekPreview(); view.cancelTimeEdit(); gotoTime.reject(); seriesContextTimer.restart() }
        function onCurrentMetaChanged() { seriesContextTimer.restart() }
        function onPositionChanged() { seriesModel.setProgress(Player.url, Player.position) }
    }
    Connections {
        target: DialogsProvider
        function onShowToolbarEditorDialog() { rootPlayer.beginCustomization() }
        function onShowRedesignGotoTime() {
            if (gotoTime.visible) gotoTime.reject()
            else {
                tracksPopup.close(); customChoice.close()
                gotoTime.begin(Player.time.toSeconds())
            }
        }
        function onShowRedesignBookmarks() {
            rootPlayer.queueTab = 1
            view.settingsPage = ""; view.queueOpen = true
            Qt.callLater(() => { if (view.queueItem) view.queueItem.tab = 1 })
        }
    }
    function clockText(tick) {
        if (!tick.valid()) return "00:00:00"
        const parts = tick.formatHMS(0).split(":")
        return parts.length === 2 ? "00:" + parts.join(":") : parts.join(":")
    }
    WheelToVLCConverter {
        id: volumeWheel
        function adjust(steps) {
            if (steps === 0) return
            Player.muted = false
            if (steps > 0) Player.setVolumeUp(steps)
            else Player.setVolumeDown(-steps)
        }
        onWheelUpDown: steps => adjust(steps)
        onWheelLeftRight: steps => adjust(steps)
    }
    // Each wheel step over the seek bar is a short jump (short-jump-size).
    WheelToVLCConverter {
        id: seekWheel
        function jump(steps) {
            for (let i = 0; i < Math.abs(steps); ++i) {
                if (steps > 0) Player.jumpFwd()
                else Player.jumpBwd()
            }
        }
        onWheelUpDown: steps => jump(steps)
        onWheelLeftRight: steps => jump(-steps)
    }
    RedesignSleepTimer { id: sleepTimer; onTriggered: MainPlaylistController.pause() }
    RedesignIdentityDialog {
        id: identityDialog
        objectName: "identityDialog"
        parent: view
        scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
        videoBackdropContent: rootPlayer.menuBackdropContent
        backend: typeof AddonIdentityChoice !== "undefined" ? AddonIdentityChoice : null
    }
    RedesignGotoTimeDialog {
        id: gotoTime
        objectName: "gotoTimeDialog"
        parent: view
        scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
        videoBackdropContent: rootPlayer.menuBackdropContent
        seekable: Player.isStarted && Player.seekable
        durationSeconds: Player.length.valid() ? Player.length.toSeconds() : 0
        onVisibleChanged: DialogsProvider.setRedesignGotoTimeVisible(visible)
        Component.onDestruction: DialogsProvider.setRedesignGotoTimeVisible(false)
        onSeekRequested: seconds => Player.jumpToSeconds(seconds)
    }
    component SurfaceBackdrop: RedesignSurfaceBackdrop {
        sourceItem: view.backdropSource
        scaleFactor: view.scaleFactor
    }
    // Menus and track popovers are outside view's visual tree. Include the
    // player panels below them without including the menu in its own capture.
    property Component menuBackdropContent: Component { SurfaceBackdrop { sourceItem: view } }
    RedesignPreferences { id: playerPreferences; ctx: MainCtx; autoSave: true; editPlayerPreset: true }
    Loader {
        id: favoriteLoader
        active: MainCtx.mediaLibraryAvailable && !!view.layoutModel.location("favorite")
        source: active ? "qrc:///qt/qml/VLC/Player/RedesignPlayerFavorite.qml" : ""
        onLoaded: {
            item.mediaUrl = Qt.binding(() => Player.url)
            item.errorOccurred.connect(message => DialogsProvider.messageDialog(message, qsTr("VLCCraft Media Player")))
        }
    }
    RedesignActionMenu {
        id: customChoice
        property string mode: ""
        parent: view
        videoBackdropContent: rootPlayer.menuBackdropContent
        scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
        checkedAction: {
            playerPreferences.revision
            if (mode === "speed") return String(Math.abs(Player.rate))
            if (mode === "hdr") return String(playerPreferences.value(rootPlayer.hdrOption))
            return String(playerPreferences.value("autoscale") ? -Math.max(1, Number(playerPreferences.value("fit")) || 1) : playerPreferences.value("zoom"))
        }
        onActionRequested: action => {
            if (mode === "speed") {
                if (action === "custom") { view.queueOpen = false; view.settingsPage = "playback" }
                else Player.rate = (Player.rate < 0 ? -1 : 1) * Number(action)
            } else if (mode === "hdr") playerPreferences.stage(rootPlayer.hdrOption, rootPlayer.hdrOption === "pl-output-hint" ? Number(action) : action)
            else {
                const value = Number(action)
                if (value < 0) { playerPreferences.stage("fit", -value); playerPreferences.stage("autoscale", true) }
                else { playerPreferences.stage("zoom", value); playerPreferences.stage("fit", 0); playerPreferences.stage("autoscale", false) }
            }
        }
    }
    Binding {
        target: MainCtx; property: "useGlobalShortcuts"; value: false
        when: customChoice.visible
        restoreMode: Binding.RestoreBindingOrValue
    }
    Shortcut {
        sequences: ["Menu", "Shift+F10"]
        context: Qt.WindowShortcut
        enabled: {
            const window = rootPlayer.Window.window
            const item = window ? window.activeFocusItem : null
            return MainCtx.useGlobalShortcuts && MainCtx.preferHotkeys && !(item instanceof TextInput) && !(item instanceof TextEdit)
        }
        onActivated: {
            tracksPopup.close()
            const item = rootPlayer.Window.window.activeFocusItem || view
            DialogsProvider.popupPlayerMenu(item.mapToGlobal(item.width / 2, item.height / 2))
        }
    }
    Shortcut {
        sequences: { playerPreferences.revision; return String(playerPreferences.value("key-toggle-library") || "").split("\t").filter(sequence => sequence.length > 0) }
        context: Qt.WindowShortcut
        enabled: MainCtx.useGlobalShortcuts
        onActivated: { view.libraryOpen = !view.libraryOpen; view.libraryExpanded = false }
    }
    Binding {
        target: MainCtx
        property: "preferHotkeys"
        value: MainCtx.useGlobalShortcuts && !view.controlsLocked && !tracksPopup.visible && !shortcutEditor.visible && !addonWindow.visible && !discoveryWindow.visible
        restoreMode: Binding.RestoreBindingOrValue
    }
    Binding { target: Player; property: "seekPreviewEnabled"; value: MainCtx.redesignPlayerPreferences.seekPreview }
    Connections {
        target: Player
        function onMusicSceneChanged() {
            if (Player.musicScene && playerPreferences.stage("audio-visual", "none"))
                playerPreferences.save()
        }
    }
    Connections {
        target: Player.audioVisualization
        function onDataChanged() { reconcileVisualization.restart() }
    }
    Timer {
        id: reconcileVisualization
        interval: 0
        // Native variable callbacks can run inside a preference save. Wait for
        // that transaction to finish before reconciling an external choice.
        onTriggered: {
            if (!Player.audioWaveformEnabled && !Player.musicScene) return
            const model = Player.audioVisualization
            for (let i = 0; i < model.rowCount(); ++i) {
                const value = String(model.choiceValue(i))
                if (!value || !model.data(model.index(i, 0), Qt.CheckStateRole)) continue
                const effect = ["scope", "spectrum", "spectrometer", "vuMeter", "dummy"].includes(value)
                Player.musicScene = 0
                if (!playerPreferences.stage("qt-audio-waveform", false)) return
                if (effect && !playerPreferences.stage("effect-list", value)) return
                if (playerPreferences.stage("audio-visual", effect ? "visual" : value)) playerPreferences.save()
                return
            }
        }
    }
    Binding {
        target: MainCtx.videoSurfaceProvider
        property: "subtitleArea"
        value: view.subtitleArea
        when: !!MainCtx.videoSurfaceProvider
    }
    Binding { target: Player; property: "audioWaveformEnabled"; value: !!MainCtx.redesignPlayerPreferences.audioWaveform }
    Binding { target: Player; property: "subtitleTimelineEnabled"; value: MainCtx.redesignPlayerPreferences.subtitleTimeline }

    Component.onCompleted: {
        // Migrate a saved CPU visualizer before playback starts.
        if (Player.musicScene && !["", "none", "any"].includes(playerPreferences.value("audio-visual"))
            && playerPreferences.stage("audio-visual", "none"))
            playerPreferences.save()
        seriesContextTimer.restart()
        MainCtx.playqueuePanel.docked = true
        view.queueOpen = MainCtx.playqueuePanel.visible
    }

    RedesignPlayerView {
        id: view
        objectName: "redesignPlayer"
        // The file add-on scans sibling files. Disc titles live in the
        // player model and must be selected on the existing input.
        discEpisodes: {
            const titles = Player.titles
            for (let i = 0; i < titles.count; ++i)
                if (/^(?:.+? · )?[0-9]{5}\.mpls\b/i.test(titles.data(titles.index(i, 0), Qt.DisplayRole)))
                    return true
            return false
        }
        anchors.fill: parent
        focus: true
        scaleFactor: VLCStyle.scale
        lightTheme: !VLCStyle.palette.isDark
        accentColor: MainCtx.redesignAccent
        playerLayout: MainCtx.redesignPlayerPreferences.layout
        customMenuOpen: customChoice.visible
        addonPanels: { const registry = rootPlayer.addonPanelRegistry; return registry ? registry.panels : [] }
        customControlStates: ({
            speed: {enabled: Player.ratechangable},
            forward10: {enabled: view.seekable}, backward10: {enabled: view.seekable},
            forward15: {enabled: view.seekable}, backward15: {enabled: view.seekable},
            stop: {enabled: Player.isStarted},
            abLoop: {enabled: view.seekable || Player.ABloopState !== Player.ABLOOP_STATE_NONE,
                checked: Player.ABloopState !== Player.ABLOOP_STATE_NONE,
                badge: Player.ABloopState === Player.ABLOOP_STATE_A ? "A" : "",
                description: Player.ABloopState === Player.ABLOOP_STATE_A ? qsTr("A–B loop: set end point B")
                    : Player.ABloopState === Player.ABLOOP_STATE_B ? qsTr("Clear A–B loop") : qsTr("A–B loop: set start point A")},
            repeat: {checked: MainPlaylistController.repeatMode !== PlaylistController.PLAYBACK_REPEAT_NONE,
                badge: MainPlaylistController.repeatMode === PlaylistController.PLAYBACK_REPEAT_CURRENT ? "1" : "",
                description: MainPlaylistController.repeatMode === PlaylistController.PLAYBACK_REPEAT_CURRENT ? qsTr("Repeat this item")
                    : MainPlaylistController.repeatMode === PlaylistController.PLAYBACK_REPEAT_NONE ? qsTr("Repeat off") : qsTr("Repeat all")},
            shuffle: {checked: MainPlaylistController.random}, record: {enabled: Player.isStarted, checked: Player.recording},
            snapshot: {enabled: Player.isStarted && view.hasVideo}, pip: {enabled: Player.isStarted && view.hasVideo},
            hdr: {enabled: Player.hasVideoOutput && playerPreferences.describe(rootPlayer.hdrOption).kind !== undefined},
            zoom: {enabled: Player.hasVideoOutput},
            playlists: {enabled: MainCtx.mediaLibraryAvailable},
            favorite: {enabled: Player.isStarted && !!favoriteLoader.item && !favoriteLoader.item.busy,
                checked: !!favoriteLoader.item && favoriteLoader.item.favorite,
                icon: favoriteLoader.item && favoriteLoader.item.favorite ? "favorite-active" : "favorite"},
            bookmark: {enabled: Player.isStarted && MainCtx.mediaLibraryAvailable}, bookmarks: {enabled: MainCtx.mediaLibraryAvailable},
            chapters: {enabled: Player.isStarted && Player.hasChapters},
            chapterPrevious: {hidden: !(Player.isStarted && Player.hasChapters)},
            chapterNext: {hidden: !(Player.isStarted && Player.hasChapters)},
            discMenu: {hidden: !(Player.isStarted && Player.hasMenu)}, properties: {enabled: Player.isStarted}, replay: {enabled: view.seekable},
            thumbnail: {artwork: Player.artwork}, fileName: {value: Player.name}, artist: {value: Player.artist},
            folderName: {value: rootPlayer.mediaFolderName()}, playlistName: {value: MainPlaylistController.currentItem.playlistName}
        })
        onCustomActionRequested: (action, anchor) => rootPlayer.runCustomAction(action, anchor)
        playing: Player.playingState === Player.PLAYING_STATE_PLAYING
        started: Player.isStarted
        hasVideo: MainCtx.hasEmbededVideo
        castController: Qt.platform.os === "linux" ? Player : null
        discMenu: Player.isInteractive || Player.isMenu ||
                  (Player.hasMenu && Player.url.toString().toLowerCase().startsWith("bluray:") &&
                   (!Player.length.valid() || Player.length.toSeconds() < 600))
        readonly property var rendererFields: Player.hasVideoOutput ? Player.hdrStatus.split("|") : []
        hdrStatus: rendererFields[0] || ""
        upscaleStatus: rendererFields[1] || ""
        neuralSize: rendererFields[2] || ""
        upscaleEngine: rendererFields[3] || ""
        scaleState: rendererFields[4] || ""
        fitMedia: { playerPreferences.revision; return !!playerPreferences.value("qt-video-autoresize") }
        interlaced: Player.interlaced
        videoQuality: Player.videoTracks.selectedQuality
        audioQuality: Player.audioTracks.selectedQuality
        outputProfile: Player.audioDevices.outputProfile
        audioOnly: Player.audioTracks.count > 0 && Player.videoTracks.count === 0
        seekable: started && Player.seekable
        pausable: Player.pausable
        hasPrevious: MainPlaylistController.hasPrev
        hasNext: MainPlaylistController.hasNext
        muted: Player.muted
        fullscreen: MainCtx.intfMainWindow.visibility === Window.FullScreen
        minimalView: MainCtx.minimalView
        autoHideMode: MainCtx.redesignPlayerPreferences.autoHide
        controlsHideTimeout: MainCtx.redesignPlayerPreferences.hideTimeout
        cursorHideTimeout: MainCtx.mouseHideTimeout
        showFullscreenControls: MainCtx.redesignPlayerPreferences.fullscreenControls
        fullscreenControlsOpacity: MainCtx.pinOpacity
        fullscreenControlsSensitivity: MainCtx.redesignPlayerPreferences.fullscreenSensitivity
        showSubtitleTimeline: MainCtx.redesignPlayerPreferences.subtitleTimeline
        showSeekPreview: MainCtx.redesignPlayerPreferences.seekPreview
        audioWaveformPeaks: Player.audioWaveformPeaks
        audioWaveformEnabled: Player.audioWaveformEnabled || Player.audioWaveformAutomatic
        subtitleTimelineCues: Player.subtitleTimelineCues
        subtitleTimelineState: Player.subtitleTimelineState
        onPrecisePositionUpdatesRequested: requested => {
            if (requested) Player.requestAddPrecisePositionTimer()
            else Player.requestRemovePrecisePositionTimer()
        }
        subtitleDelayMS: Player.subtitleDelayMS
        durationSeconds: started ? Player.lengthSeconds : 0
        onSubtitleDelayRequested: milliseconds => playerPreferences.stage("redesign-subtitle-delay", milliseconds)
        maximized: MainCtx.intfMainWindow.visibility === Window.Maximized
        showWindowButtons: MainCtx.clientSideDecoration && !fullscreen
        position: started ? Player.position : 0
        volume: Player.volume
        maxVolume: MainCtx.maxVolume / 100
        buffering: Player.buffering
        statistics: Player.playbackStatistics
        mediaTitle: Player.title || Player.name || qsTr("VLCCraft Media Player")
        locationTitle: view.libraryItem ? view.libraryItem.locationTitle : qsTr("Home")
        timeText: started ? rootPlayer.clockText(Player.time) : "00:00:00"
        lengthText: started ? rootPlayer.clockText(Player.length) : "00:00:00"
        artist: Player.artist
        mediaFolderTitle: rootPlayer.mediaFolderName()
        canBrowseMedia: MainCtx.mediaLibraryAvailable
        artwork: Player.artwork
        resumeAvailable: rootPlayer.resumeAvailable
        resumeTimeText: Player.playbackRestorePosition >= 0 && Player.lengthSeconds > 0
            ? rootPlayer.clockText(Player.length.scale(Player.playbackRestorePosition)) : ""
        timeForPosition: value => rootPlayer.clockText(Player.length.scale(value))
        chapterModel: Player.chapters
        seekPreviewImage: Player.seekPreview
        videoBackdropContent: Component { SurfaceBackdrop { } }
        artworkToolbarBackdropContent: Component {
            SurfaceBackdrop {
                sourceItem: view.artworkBackdropSource
                nativeVideo: false
                cornerRadius: 0
            }
        }
        seekThumbnailContent: GraphicsInfo.shaderType === GraphicsInfo.RhiShader ? shaderSeekThumbnail : softwareSeekThumbnail
        Component {
            id: shaderSeekThumbnail
            Widgets.ImageExt {
                objectName: "seekThumbnailImage"
                readonly property bool preparedFrame: false
                source: view.seekPreviewImage; cache: false
                // Keep the shader's soft edge under the clip, without a dark outline.
                anchors.fill: parent; anchors.margins: -0.5
                radius: view.scaleFactor * 4 + 0.5
                // Thumbnail export can round the fitted height down by one pixel.
                fillMode: sourceTextureProviderItem.implicitHeight > 0 && parent && parent.width > 0
                    && Math.abs(sourceTextureProviderItem.implicitHeight - sourceTextureProviderItem.implicitWidth * parent.height / parent.width) <= 1.01
                    ? Image.Stretch : Image.PreserveAspectFit
            }
        }
        Component {
            id: softwareSeekThumbnail
            RedesignSeekThumbnail {
                frameSource: view.seekPreviewImage
                scaleFactor: view.scaleFactor
            }
        }
        seekPreviewImagePosition: Player.seekPreviewPosition
        onSeekPreviewRequested: value => Player.requestSeekPreview(value)
        onSeekPreviewEnded: Player.cancelSeekPreview()
        onTogglePlayback: {
            if (MainPlaylistController.empty) openRequested()
            else MainPlaylistController.togglePlayPause()
        }
        onPrevious: MainPlaylistController.prevOrReset()
        onNext: MainPlaylistController.next()
        onSeekRequested: value => Player.jumpToPos(value)
        onSeekToSecondsRequested: seconds => Player.jumpToSeconds(seconds)
        onSeekDragStarted: Player.beginSeekDrag()
        onSeekDragFinished: (value, commit) => Player.finishSeekDrag(value, commit)
        onVolumeRequested: value => { Player.muted = false; Player.volume = value }
        onVolumeWheelRequested: event => {
            // Match the standard volume widget's continuous touchpad scrolling.
            const pixels = Math.abs(event.pixelDelta.x) > Math.abs(event.pixelDelta.y)
                         ? event.pixelDelta.x : event.pixelDelta.y
            if (Math.abs(pixels) % 120 > 0) {
                Player.muted = false
                Player.volume = Math.max(0, Math.min(2, Player.volume + (event.inverted ? -pixels : pixels) * 0.001))
            } else {
                volumeWheel.qmlWheelEvent(event)
            }
        }
        onSeekWheelRequested: event => seekWheel.qmlWheelEvent(event)
        onMuteRequested: Player.muted = !Player.muted
        onFullscreenRequested: MainCtx.toggleInterfaceFullScreen()
        onMinimizeRequested: MainCtx.requestInterfaceMinimized()
        onMaximizeRequested: maximized ? MainCtx.requestInterfaceNormal() : MainCtx.requestInterfaceMaximized()
        onCloseRequested: DialogsProvider.quit()
        onOpenRequested: DialogsProvider.simpleOpenDialog()
        onPreferencesRequested: DialogsProvider.prefsDialog()
        onFullLibraryRequested: { libraryOpen = true; libraryExpanded = !libraryExpanded }
        onMediaFolderRequested: {
            libraryOpen = true
            Qt.callLater(() => {
                const library = view.libraryItem ? view.libraryItem.item : null
                if (library && rootPlayer.mediaFolderUrl) library.openFolder(rootPlayer.mediaFolderUrl, Player.videoTracks.count > 0 ? 1 : 2)
            })
        }
        onArtistRequested: {
            const library = view.libraryItem ? view.libraryItem.item : null
            if (library && Player.artist) library.openArtistByName(Player.artist)
        }
        trackPopup: tracksPopup
        musicContent: Component {
            RedesignMusicScene {
                visible: Player.audioTracks.count > 0 && Player.videoTracks.count === 0
                player: Player
                showDetails: !view.resumeAvailable && !view.settingsPage.length && !view.minimalView
                bottomInset: view.fullscreen && view.bottomVisible ? view.controlsHeight : 0
                title: view.mediaTitle
                artist: view.artist
                accent: view.theme.accent
                scaleFactor: view.scaleFactor
                playing: view.playing
                reducedMotion: view.theme.reducedMotion
            }
        }
        addonVisualizerContent: Component {
            AddonVisualizerSurface {
                controller: typeof AddonVisualizers === "undefined" ? null : AddonVisualizers
                backgroundColor: view.theme.background
                foregroundColor: view.theme.bright
                accentColor: view.theme.accent
                reducedMotion: view.theme.reducedMotion
            }
        }
        addonVisualizerActive: typeof AddonVisualizers !== "undefined" && AddonVisualizers.active
        menuBarEntries: [
            {key: "media", text: qsTr("Media")},
            ...(["windows", "linux"].includes(Qt.platform.os) ? [{key: "disc", text: qsTr("Disc")}] : []),
            {key: "playback", text: qsTr("Playback")},
            {key: "audio", text: qsTr("Audio")}, {key: "video", text: qsTr("Video")},
            {key: "subtitle", text: qsTr("Subtitle")}, {key: "tools", text: qsTr("Tools")},
            {key: "view", text: qsTr("View")}, {key: "ai", text: qsTr("AI & MCP")}, {key: "help", text: qsTr("Help")},
            {key: "interface", text: qsTr("Interface")}]
        onMenuBarRequested: (key, anchor) => rootPlayer.openMenuBar(key, anchor)
        // With one menu open, moving to another entry opens that one.
        onMenuBarHovered: (key, anchor) => { if (classicMenus.openMenuOnHover) rootPlayer.openMenuBar(key, anchor) }
        onMenuBarLeft: classicMenus.openMenuOnHover = false
        onOpenMenuRequested: anchor => { rootPlayer.openMenuKey = ""; classicMenus.popupOpenMenu(anchor) }
        onContextMenuRequested: globalPosition => audioContextMenu.popup(globalPosition)
        onResumeRequested: resume => {
            if (resume) Player.restorePlaybackPos()
            else Player.acknowledgeRestoreCallback()
        }
        onKeyPressed: event => {
            if (!event.accepted && event.key !== Qt.Key_Tab && event.key !== Qt.Key_Backtab)
                MainCtx.sendHotkey(event.key, event.modifiers)
        }
        titleBarDragContent: Component {
            Loader {
                active: MainCtx.clientSideDecoration && !view.fullscreen
                source: "qrc:///qt/qml/VLC/Widgets/CSDTitlebarTapNDrapHandler.qml"
            }
        }
        videoContent: Component {
            VideoSurface {
                id: video
                videoSurfaceProvider: MainCtx.videoSurfaceProvider
                // The Windows video host can still have its placeholder size
                // when embedding starts. Keep the viewport opaque until Qt
                // has synchronized the native window geometry.
                readonly property bool windowsHost: Qt.platform.os === "windows"
                property bool layoutReady: false
                onVisibleChanged: if (!visible) layoutReady = false
                onSurfacePropertiesChanged: if (windowsHost && visible) layoutReady = true
                Timer {
                    // Returning to an unchanged surface can omit the size signal.
                    running: video.windowsHost && video.visible && !video.layoutReady
                    interval: 250
                    onTriggered: video.layoutReady = true
                }
                // Fully transparent pixels pass through layered Windows controls.
                color: windowsHost && !layoutReady ? "black"
                       : windowsHost && GraphicsInfo.api === GraphicsInfo.Software ? "#01000000" : "transparent"
                renderingEnabled: true
                visible: MainCtx.hasEmbededVideo
                focus: visible
                cursorShape: view.videoCursorVisible ? Qt.ArrowCursor : Qt.BlankCursor
                onMouseMoved: view.revealCursor()
                onMousePressed: { view.cancelTimeEdit(); view.revealCursor() }
                onMouseReleased: view.revealCursor()
            }
        }
        Connections {
            target: MainCtx.playqueuePanel
            function onVisibleChanged() { view.queueOpen = MainCtx.playqueuePanel.visible && MainCtx.playqueuePanel.docked }
        }
        onQueueOpenChanged: if (MainCtx.playqueuePanel.docked) MainCtx.playqueuePanel.visible = queueOpen
        libraryContent: Component {
            Loader {
                asynchronous: true
                source: MainCtx.mediaLibraryAvailable ? "qrc:///qt/qml/VLC/Player/RedesignLibrary.qml" : ""
                onLoaded: {
                    item.scaleFactor = Qt.binding(() => view.scaleFactor)
                    item.lightTheme = Qt.binding(() => view.lightTheme)
                    item.accentColor = Qt.binding(() => view.accentColor)
                    item.videoBackdropContent = rootPlayer.menuBackdropContent
                    item.expanded = Qt.binding(() => view.libraryExpanded)
                    item.fullLibraryRequested.connect(() => { view.libraryExpanded = !view.libraryExpanded })
                    item.discoveryRequested.connect(source => discoveryWindow.openSource(source))
                    rootPlayer.applyLibraryCategory()
                }
                Loader {
                    id: unavailableLibrary
                    anchors.fill: parent
                    active: !MainCtx.mediaLibraryAvailable
                    asynchronous: true
                    sourceComponent: RedesignLibraryUnavailable {
                        videoBackdropContent: rootPlayer.menuBackdropContent
                        anchors.fill: parent
                        expanded: view.libraryExpanded
                        scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
                        onAddRequested: category === 3 ? DialogsProvider.openNetDialog() : DialogsProvider.simpleOpenDialog()
                        onFilesRequested: DialogsProvider.simpleOpenDialog()
                        onFolderRequested: DialogsProvider.PLOpenDir()
                        onFullLibraryRequested: view.libraryExpanded = !view.libraryExpanded
                        onPreferencesRequested: DialogsProvider.prefsPageDialog("library")
                        onDiscoveryRequested: source => discoveryWindow.openSource(source)
                    }
                    onLoaded: rootPlayer.applyLibraryCategory()
                }
                readonly property var contentItem: item || unavailableLibrary.item
                property string heading: contentItem ? contentItem.heading : qsTr("Home")
                property string locationTitle: contentItem && contentItem.breadcrumbs.length ? contentItem.breadcrumbs[contentItem.breadcrumbs.length - 1].label : qsTr("Home")
            }
        }
        queueContent: Component {
            RedesignQueuePanel {
                videoBackdropContent: rootPlayer.menuBackdropContent
                tab: rootPlayer.queueTab
                onTabChanged: rootPlayer.queueTab = tab
                scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
                onCloseRequested: view.queueOpen = false
                queueContent: Component { RedesignQueue {
                    singleClickActivate: !!MainCtx.redesignPlayerPreferences.singleClickActivate
                videoBackdropContent: rootPlayer.menuBackdropContent
                scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
                queueModel: PlaylistListModel { id: queueModel; playlist: MainPlaylistController.playlist }
                hierarchyModel: queueTreeModel
                Component.onCompleted: queueTreeModel.sourceModel = queueModel
                itemCount: queueModel.count
                currentIndex: queueModel.currentIndex
                totalDurationText: summaryDuration(queueModel.duration)
                sortChoices: MainPlaylistController.sortKeyTitleList
                sortKey: MainPlaylistController.sortKey
                sortDescending: MainPlaylistController.sortOrder === PlaylistController.SORT_ORDER_DESC
                random: MainPlaylistController.random
                repeating: MainPlaylistController.repeatMode !== PlaylistController.PLAYBACK_REPEAT_NONE
                onCloseRequested: view.queueOpen = false
                onAddRequested: DialogsProvider.simpleOpenDialog(false)
                onSaveRequested: DialogsProvider.savePlayingToPlaylist()
                onClearRequested: MainPlaylistController.clear()
                onShuffleRequested: MainPlaylistController.toggleRandom()
                onRepeatRequested: MainPlaylistController.toggleRepeatMode()
                onSortRequested: (key, descending) => MainPlaylistController.sort(key, descending ? PlaylistController.SORT_ORDER_DESC : PlaylistController.SORT_ORDER_ASC)
                onPlayRequested: index => MainPlaylistController.goTo(index, true)
                onRemoveRequested: index => queueModel.removeItems([index])
                onMoveRequested: (from, to) => queueModel.moveItemsPre([from], to)
                onLibraryDropRequested: source => source.libraryView.enqueueRequested(source.mediaIndex)
                onFilesDropped: urls => MainPlaylistController.append(Array.from(urls), false)
                } }
            }
        }
        settingsContent: Component {
            RedesignSettings {
                videoBackdropContent: rootPlayer.menuBackdropContent
                preferenceStore: playerPreferences
                Component.onCompleted: playerPreferences.refresh()
                scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
                page: view.settingsPage
                showStatistics: view.showStatistics
                showSubtitleTimeline: view.showSubtitleTimeline
                subtitleTimelineState: view.subtitleTimelineState
                sleepTimerMinutes: sleepTimer.minutes
                onStatisticsRequested: enabled => view.showStatistics = enabled
                onPageRequested: page => view.settingsPage = page
                onCloseRequested: view.settingsPage = ""
                onSleepTimerRequested: minutes => sleepTimer.start(minutes)
            }
        }
        panelContent: Component {
            RedesignAddonPanel {
                registry: rootPlayer.addonPanelRegistry
                panelId: view.panelOpen
                entry: view.panel(view.panelOpen)
                hostArtwork: {
                    const siblings = rootPlayer.mediaSiblings
                    if (!siblings || !entry) return ({})
                    siblings.artworkRevision
                    return siblings.artwork(entry.packageId)
                }
                scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
                onCloseRequested: view.panelOpen = ""
                onManageRequested: DialogsProvider.prefsPageDialog("extensions")
            }
        }
    }

    RedesignTrackPopup {
        id: tracksPopup
        videoBackdropContent: rootPlayer.menuBackdropContent
        parent: view
        placementArea: view
        bottomLimit: view.height - view.controlsHeight
        scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
        videoTracks: Player.videoTracks
        qualityAvailable: view.qualityAvailable
        qualityVisible: view.qualityVisible
        hdrStatus: view.hdrStatus
        onQualityRequested: view.toggleQuality()
        audioTracks: Player.audioTracks
        subtitleTracks: Player.subtitleTracks
        audioDevices: Player.audioDevices
        onSelectionRequested: (model, index, selected) => model.setData(model.index(index, 0), selected, Qt.CheckStateRole)
        onDisableRequested: model => model.disableAll()
        canAddTracks: Player.isStarted
        onAddTracksRequested: page => rootPlayer.openTrackDialog(page)
        onEditTracksRequested: page => rootPlayer.openTrackDialog(page)
        onPreferencesRequested: page => view.settingsPage = page
    }

    RedesignPreferences { id: customizationPreferences; ctx: MainCtx; editPlayerPreset: true }
    RedesignCustomizationEditor {
        id: customizationEditor
        presetId: { playerPreferences.revision; return playerPreferences.selectedPlayerPreset }
        z: 50
        player: view
        videoBackdropContent: rootPlayer.menuBackdropContent
        onSaveRequested: layout => {
            const staged = customizationPreferences.stage("qt-player-layout", layout)
            const saved = staged && customizationPreferences.save()
            completeSave(saved, customizationPreferences.errorMessage)
        }
        onFinished: customizationPreferences.discard()
    }
    Binding {
        target: MainCtx; property: "useGlobalShortcuts"; value: false
        when: customizationEditor.opened
        restoreMode: Binding.RestoreBindingOrValue
    }
    RedesignShortcuts {
        id: shortcutEditor
        videoBackdropContent: rootPlayer.menuBackdropContent
        parent: view
        scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
        onSaved: playerPreferences.discard()
    }
    RedesignPreferences { id: applicationProfiles; ctx: MainCtx; applicationProfile: true }
    RedesignPlayerPreset {
        id: profileEditor
        objectName: "menuPlayerProfileEditor"
        backend: applicationProfiles
        applicationProfile: true
        selectorVisible: false
        videoBackdropContent: rootPlayer.menuBackdropContent
        scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
    }
    function menuAction(action) {
        switch (action) {
        case "file": DialogsProvider.simpleOpenDialog(); break
        case "directory": DialogsProvider.PLOpenDir(); break
        case "disc": rootPlayer.showDiscDialog(); break
        case "network": DialogsProvider.openNetDialog(); break
        case "capture": DialogsProvider.openCaptureDialog(); break
        case "convert": DialogsProvider.openAndTranscodingDialogs(); break
        case "customize": rootPlayer.beginCustomization(); break
        case "new-profile": profileEditor.namePreset("create", "", ""); break
        case "shortcuts": shortcutEditor.open(); break
        case "settings": DialogsProvider.prefsDialog(); break
        case "about": DialogsProvider.aboutDialog(); break
        }
    }
    // drive: a Windows drive letter, or on Linux a token from MainCtx.linuxDiscDrives().
    function playDisc(drive, kind, skipMenus) {
        if (discBusy || !["dvd", "bluray", "cdda", "vcd", "dvda"].includes(kind)) return
        let location
        if (Qt.platform.os === "linux") {
            location = MainCtx.linuxDiscPath(drive)
            if (!location) return discError(qsTr("Drive changed. Reopen the Disc menu."))
        } else {
            if (!/^[A-Z]$/.test(drive)) return
            location = "/" + drive + ":/"
        }
        const scheme = kind === "dvd" && skipMenus ? "dvdsimple" : kind
        const suffix = kind === "bluray" && skipMenus ? "?play=main" : ""
        MainCtx.setSettingValue("disc/lastFormat", kind)
        MainPlaylistController.append([scheme + "://" + location + suffix], true)
    }
    readonly property bool discBusy: pendingEject !== 0 || linuxTrayBusy || linuxPendingToken !== ""
    // [{name, drive}] for the Open Disc panel: "E:"/"E" on Windows, "/dev/sr0"/token on Linux.
    function discPickerDrives() {
        if (Qt.platform.os === "linux")
            return MainCtx.linuxDiscDrives().map(token => ({name: "/dev/" + token.split("-")[0], drive: token}))
        return discDrives().map(letter => ({name: letter + ":", drive: letter}))
    }
    function refreshDiscPicker() {
        const drives = discPickerDrives()
        driveBox.drives = drives
        driveBox.model = drives.map(row => row.name)
        driveBox.currentIndex = driveBox.count ? 0 : -1
    }

    function showDiscDialog() {
        if (!["windows", "linux"].includes(Qt.platform.os)) { DialogsProvider.openAdvancedDiscDialog(); return }
        if (discPicker.visible) return
        refreshDiscPicker()
        formatBox.currentIndex = Math.max(0, formatBox.schemes.indexOf(MainCtx.settingValue("disc/lastFormat", "dvd")))
        discPicker.open()
    }

    Connections {
        target: DialogsProvider
        ignoreUnknownSignals: true
        function onShowRedesignDisc() { rootPlayer.showDiscDialog() }
    }

    DiscControls.Dialog {
        id: discPicker
        objectName: "redesignDiscPicker"
        parent: view
        popupType: DiscControls.Popup.Item
        modal: true; dim: true; focus: true
        title: qsTr("Open Disc")
        readonly property RedesignTheme paletteTheme: RedesignTheme {
            scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
        }
        width: Math.max(0, Math.min(paletteTheme.dp(480), view.width - paletteTheme.dp(24)))
        height: Math.max(0, Math.min(paletteTheme.dp(330), view.height - paletteTheme.dp(24)))
        x: Math.round((view.width - width) / 2)
        y: Math.round((view.height - height) / 2)
        padding: paletteTheme.dp(20)
        header: null; footer: null
        background: RedesignDialogSurface { theme: discPicker.paletteTheme; videoBackdropContent: rootPlayer.menuBackdropContent }
        DiscControls.Overlay.modal: Rectangle { color: "#80000000" }
        onOpened: formatBox.forceActiveFocus()
        function play(skip) {
            if (!visible || driveBox.currentIndex < 0 || rootPlayer.discBusy) return
            const drive = driveBox.drives[driveBox.currentIndex].drive
            const kind = formatBox.schemes[formatBox.currentIndex]
            accept()
            rootPlayer.playDisc(drive, kind, skip)
        }
        component DiscButton: RedesignButton {
            scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
            text: caption
        }
        component DiscChoice: RedesignComboBox {
            scaleFactor: view.scaleFactor; lightTheme: view.lightTheme; accentColor: view.accentColor
            videoBackdropContent: rootPlayer.menuBackdropContent
            width: parent.width
        }
        contentItem: DiscControls.ScrollView {
            id: discScroll
            clip: true
            contentWidth: availableWidth
            DiscControls.ScrollBar.horizontal.policy: DiscControls.ScrollBar.AlwaysOff
            Column {
                width: discScroll.availableWidth
                spacing: discPicker.paletteTheme.dp(12)
                Text {
                    text: discPicker.title
                    color: discPicker.paletteTheme.bright
                    font.pixelSize: discPicker.paletteTheme.dp(20)
                }
                DiscChoice {
                    id: formatBox
                    readonly property var schemes: ["dvd", "bluray", "cdda", "vcd", "dvda"]
                    model: ["DVD", "Blu-ray", qsTr("Audio CD"), "VCD", "DVD-Audio"]
                    Accessible.name: qsTr("Disc format")
                }
                DiscChoice {
                    id: driveBox
                    property var drives: []
                    Accessible.name: qsTr("Disc drive")
                    enabled: count > 0
                    displayText: count ? currentText : qsTr("No drive found. Insert a disc and refresh.")
                }
                Flow {
                    width: parent.width
                    spacing: discPicker.paletteTheme.dp(8)
                    DiscButton {
                        caption: qsTr("Refresh")
                        onClicked: rootPlayer.refreshDiscPicker()
                    }
                    DiscButton {
                        caption: qsTr("Advanced…")
                        onClicked: {
                            discPicker.close()
                            if (typeof DialogsProvider.openAdvancedDiscDialog === "function") DialogsProvider.openAdvancedDiscDialog()
                            else DialogsProvider.openDiscDialog()
                        }
                    }
                }
                Flow {
                    width: parent.width
                    spacing: discPicker.paletteTheme.dp(8)
                    DiscButton { caption: qsTr("Cancel"); onClicked: discPicker.reject() }
                    DiscButton {
                        visible: formatBox.currentIndex < 2
                        caption: qsTr("Skip menus")
                        enabled: driveBox.count > 0 && !rootPlayer.discBusy
                        onClicked: discPicker.play(true)
                    }
                    DiscButton {
                        caption: formatBox.currentIndex < 2 ? qsTr("Play with menus") : qsTr("Play")
                        enabled: driveBox.count > 0 && !rootPlayer.discBusy
                        primaryAction: true
                        onClicked: discPicker.play(false)
                    }
                }
            }
        }
    }
    Binding {
        target: MainCtx; property: "useGlobalShortcuts"; value: false
        when: discPicker.visible
        restoreMode: Binding.RestoreBindingOrValue
    }

    // All top-row popups share native positioning and keyboard navigation.
    function discDrives() {
        const drives = []
        for (const row of applicationProfiles.describe("dvd").choices || []) {
            const path = String(row.value).toUpperCase()
            if (!/^[A-Z]:[\\/]?$/.test(path) || drives.includes(path[0])) continue
            const letter = path[0]
            drives.push(letter)
        }
        return drives
    }

    property bool dvdFilmRate: String(MainCtx.settingValue("video/dvdFilmRate", false)) === "true"
    readonly property bool requestFilmRate: ["windows", "linux"].includes(Qt.platform.os) && dvdFilmRate &&
        /^dvd(simple|nav)?:/i.test(Player.url.toString())
    onRequestFilmRateChanged: MainCtx.sendVLCHotkey(requestFilmRate ? 0x00720003 : 0x00720002)
    property bool dvdUpscale: String(MainCtx.settingValue("video/dvdNeural2x", false)) === "true"
    property bool videoUpscale: String(MainCtx.settingValue("video/lowResNeural2x", MainCtx.settingValue("video/streamNeural2x", false))) === "true"
    readonly property bool amdAvailable: Qt.platform.os === "linux" && (MainCtx.videoSRMask & 1) !== 0
    readonly property bool nvidiaAvailable: Qt.platform.os === "linux" && (MainCtx.videoSRMask & 2) !== 0
    // The driver upscaler of the graphics adapter the player runs on. The
    // saved method name stays "intel" for every vendor.
    readonly property bool intelAvailable: Qt.platform.os === "windows" && (MainCtx.videoSRMask & 28) !== 0
    readonly property string driverScaleName: (MainCtx.videoSRMask & 8) ? qsTr("RTX VSR") : (MainCtx.videoSRMask & 16) ? qsTr("AMD VideoSR") : qsTr("Intel VSR")
    Connections {
        target: MainCtx
        // A remote control (the MCP server) asked for a mode. Apply it
        // through the same settings as the menu, so it shows and lasts.
        function onScaleRequested(mode) {
            if (mode === "off") {
                rootPlayer.setUpscaleEnabled(false)
                return
            }
            if (!["auto", "balanced", "quality", "amd", "nvidia"].includes(mode)) return
            if (!rootPlayer.upscaleEnabled) rootPlayer.setUpscaleEnabled(true)
            // DVDs and other video have their own switch in the menu.
            if (/^dvd(simple|nav)?:/i.test(Player.url.toString())) {
                if (!rootPlayer.dvdUpscale) {
                    rootPlayer.dvdUpscale = true
                    MainCtx.setSettingValue("video/dvdNeural2x", true)
                }
            } else if (!rootPlayer.videoUpscale) {
                rootPlayer.videoUpscale = true
                MainCtx.setSettingValue("video/lowResNeural2x", true)
            }
            // "auto" and the driver entry of the menu select the same mode.
            if (mode === "auto" && rootPlayer.upscaleMethod === "intel") return
            rootPlayer.upscaleMethod = mode
            MainCtx.setSettingValue("video/upscaleMethod", mode)
        }
    }
    property string upscaleMethod: String(MainCtx.settingValue("video/upscaleMethod", "auto"))
    property bool upscaleEnabled: String(MainCtx.settingValue("video/upscaleEnabled", true)) === "true"
    readonly property bool upscaleOn: upscaleEnabled && (dvdUpscale || videoUpscale)
    function setUpscaleEnabled(enabled) {
        // First use has no selected sources. A later off/on cycle preserves
        // the user's DVD and video choices and the preferred model.
        if (enabled && !dvdUpscale && !videoUpscale) {
            dvdUpscale = true
            videoUpscale = true
            MainCtx.setSettingValue("video/dvdNeural2x", true)
            MainCtx.setSettingValue("video/lowResNeural2x", true)
        }
        if (enabled && Qt.platform.os === "linux") MainCtx.probeVideoSR()
        upscaleEnabled = enabled
        MainCtx.setSettingValue("video/upscaleEnabled", enabled)
    }
    readonly property bool requestUpscale: {
        if (!upscaleOn) return false
        if (!Player.isStarted || Player.isMenu || Player.isInteractive)
            return false
        const url = Player.url.toString()
        if (/^dvd(simple|nav)?:/i.test(url)) return dvdUpscale && Player.length.valid() && Player.length.toSeconds() > 0
        return videoUpscale && Player.hasVideoOutput
    }
    readonly property int scaleCommand: !requestUpscale ? 0x00720000 :
        upscaleMethod === "nvidia" && nvidiaAvailable ? 0x00720007 :
        upscaleMethod === "amd" && amdAvailable ? 0x00720006 :
        // Automatic uses a verified AMD VideoSR first, as Windows does with
        // the driver upscaler, and LiveActionSR for what it cannot take.
        amdAvailable && !["balanced", "quality"].includes(upscaleMethod) ? 0x00720008 :
        upscaleMethod === "quality" ? 0x00720005 :
        upscaleMethod === "balanced" ? 0x00720001 : 0x00720004
    onScaleCommandChanged: MainCtx.sendVLCHotkey(scaleCommand)
    function discActions() {
        const actions = [{id: "open-disc", text: qsTr("Open Disc…")},
                         {id: "disc-keys", text: qsTr("Disc keys…")},
                         {id: "bluray-help", text: qsTr("Blu-ray playback help…")},
                         {id: "dvd-upscale", text: qsTr("DVD video upscaling"), checked: upscaleEnabled && dvdUpscale},
                         {id: "dvd-film", text: qsTr("DVD film mode (source fps on next open)"), checked: dvdFilmRate}]
        if (Qt.platform.os === "linux") {
            for (const token of MainCtx.linuxDiscDrives()) {
                const path = "/dev/" + token.split("-")[0]
                actions.push({text: ""})
                actions.push({id: "linux-dvd:" + token, text: qsTr("Play DVD %1 with menus").arg(path)})
                actions.push({id: "linux-bluray:" + token, text: qsTr("Play Blu-ray %1 with menus").arg(path)})
                actions.push({id: "linux-movie:" + token, text: qsTr("Play Blu-ray Movie %1 (skip menus)").arg(path)})
                actions.push({id: "linux-eject:" + token, text: qsTr("Eject %1").arg(path)})
                actions.push({id: "linux-close:" + token, text: qsTr("Close tray %1").arg(path)})
            }
            return actions
        }
        const drives = discDrives()
        for (const letter of drives) {
            actions.push({text: ""})
            actions.push({id: "dvd:" + letter, text: qsTr("Play DVD %1: with menus").arg(letter)})
            actions.push({id: "movie:" + letter, text: qsTr("Play Blu-ray Movie %1: (skip menus)").arg(letter)})
            actions.push({id: "eject:" + letter, text: qsTr("Eject %1:").arg(letter)})
            actions.push({id: "close-tray:" + letter, text: qsTr("Close tray %1:").arg(letter)})
        }
        // Windows can omit an open tray from the list of mounted volumes.
        // Offer only Close for a remembered letter. The native handler
        // rechecks the current device type before issuing any command.
        const last = String(MainCtx.settingValue("disc/lastEjectedDrive", ""))
        if (/^[A-Z]$/.test(last) && !drives.includes(last)) {
            actions.push({text: ""})
            actions.push({id: "close-tray:" + last, text: qsTr("Close tray %1:").arg(last)})
        }
        return actions
    }

    property string linuxPendingToken: ""
    property bool linuxTrayBusy: false
    function discError(message) {
        discErrorText.text = message
        discErrorPopup.open()
        discErrorTimeout.restart()
    }
    DiscControls.Popup {
        id: discErrorPopup
        parent: view
        anchors.centerIn: parent
        width: Math.max(0, Math.min(view.width - 20, discPicker.paletteTheme.dp(420)))
        contentItem: Text {
            id: discErrorText
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: "white"
        }
        background: Rectangle { color: "#ee151518"; radius: 8 }
        Timer { id: discErrorTimeout; interval: 6000; onTriggered: discErrorPopup.close() }
    }
    function linuxDiscAction(id) {
        if (Qt.platform.os !== "linux" || linuxTrayBusy || linuxPendingToken) return
        const match = /^linux-(dvd|bluray|movie|eject|close):(sr[0-9]+-[a-f0-9]+)$/.exec(id)
        if (!match) return
        const token = match[2]
        const path = MainCtx.linuxDiscPath(token)
        if (!path) return discError(qsTr("Drive changed. Reopen the Disc menu."))
        const action = match[1]
        if (action !== "eject" && action !== "close") {
            const scheme = action === "dvd" ? "dvd" : "bluray"
            MainPlaylistController.append([scheme + "://" + path + (action === "movie" ? "?play=main" : "")], true)
            return
        }
        const url = Player.url.toString()
        const drive = /^(?:[a-z]+:)\/*(dev\/sr[0-9]+)(?:[/?#@]|$)/i.exec(url)
        const active = drive ? "/" + drive[1] === path : /^(bluray|dvd(simple|nav|a)?|cdda|vcd):/i.test(url)
        if (active && Player.playingState !== Player.PLAYING_STATE_STOPPED) {
            if (action === "close") return discError(qsTr("Stop disc playback before closing the tray."))
            linuxPendingToken = token
            ejectTimeout.restart()
            MainPlaylistController.stop()
            return
        }
        linuxTrayBusy = true
        MainCtx.linuxDiscTray(token, action === "eject")
    }
    Connections {
        target: MainCtx
        function onLinuxDiscTrayFinished(error) {
            rootPlayer.linuxTrayBusy = false
            if (error) rootPlayer.discError(error)
        }
        function onDiscActionsCancelled() {
            rootPlayer.linuxPendingToken = ""
            rootPlayer.pendingEject = 0
            ejectTimeout.stop()
        }
    }

    // KEY_MEDIA_EJECT / KEY_MEDIA_CLOSE_TRAY plus a drive index, never a path.
    property int pendingEject: 0
    function trayAction(id) {
        const match = /^(eject|close-tray):([A-Z])$/.exec(id)
        if (!match || pendingEject) return
        const eject = match[1] === "eject"
        if (eject) MainCtx.setSettingValue("disc/lastEjectedDrive", match[2])
        const key = (eject ? 0x00700000 : 0x00710000) + match[2].charCodeAt(0) - 65
        const url = Player.url.toString().toUpperCase()
        const disc = /^(BLURAY|DVD|DVDSIMPLE|CDDA|VCD):/.test(url)
        const drive = url.match(/^[A-Z]+:\/*([A-Z]):/)
        const active = drive ? drive[1] === match[2] : disc
        if (eject && active && Player.playingState !== Player.PLAYING_STATE_STOPPED) {
            pendingEject = key
            ejectTimeout.restart()
            MainPlaylistController.stop()
        } else {
            MainCtx.sendVLCHotkey(key)
        }
    }
    Timer {
        id: ejectTimeout
        interval: 15000
        onTriggered: {
            rootPlayer.pendingEject = 0
            if (rootPlayer.linuxPendingToken) {
                rootPlayer.linuxPendingToken = ""
                rootPlayer.discError(qsTr("Playback did not stop in time. Eject cancelled."))
            }
        }
    }
    Connections {
        target: Player
        function onPlayingStateChanged() {
            if (Player.playingState !== Player.PLAYING_STATE_STOPPED) return
            if (rootPlayer.linuxPendingToken) {
                ejectTimeout.stop()
                const token = rootPlayer.linuxPendingToken
                rootPlayer.linuxPendingToken = ""
                rootPlayer.linuxTrayBusy = true
                MainCtx.linuxDiscTray(token, true)
                return
            }
            if (!rootPlayer.pendingEject) return
            ejectTimeout.stop()
            const key = rootPlayer.pendingEject
            rootPlayer.pendingEject = 0
            MainCtx.sendVLCHotkey(key)
        }
    }

    property string openMenuKey: ""
    function openMenuBar(key, anchor) {
        if (!anchor) return
        if (key === "disc") classicMenus.discRows = discActions()
        if (key === "ai") classicMenus.frameSnapshot = Player.playbackStatistics || {}
        openMenuKey = key
        classicMenus.anchorPoint = anchor.mapToItem(view, 0, anchor.height)
        switch (key) {
        case "media": classicMenus.popupMediaMenu(anchor); break
        case "playback": classicMenus.popupPlaybackMenu(anchor); break
        case "audio": classicMenus.popupAudioMenu(anchor); break
        case "video": classicMenus.popupVideoMenu(anchor); break
        case "subtitle": classicMenus.popupSubtitleMenu(anchor); break
        case "tools": classicMenus.popupToolsMenu(anchor); break
        case "view": classicMenus.popupViewMenu(anchor); break
        case "help": classicMenus.popupHelpMenu(anchor); break
        default: classicMenus.popupCustomMenu(anchor)
        }
    }
    // The devices on the network that can play the stream (Chromecast, UPnP).
    QmlRendererMenu { id: castMenu; ctx: MainCtx }
    Menus.QmlMenuBar {
        id: classicMenus
        ctx: MainCtx
        menubar: view.menuBarItem
        // Left and right arrows move to the neighbouring menu.
        onNavigateMenu: direction => {
            const keys = view.menuBarEntries.map(entry => entry.key)
            const index = keys.indexOf(rootPlayer.openMenuKey)
            if (index < 0) return
            const next = keys[(index + keys.length + direction) % keys.length]
            rootPlayer.openMenuBar(next, view.menuBarAnchor(next))
        }
        readonly property var profiles: { applicationProfiles.revision; return applicationProfiles.playerPresets }
        readonly property string selectedProfile: { applicationProfiles.revision; return applicationProfiles.selectedPlayerPreset }
        readonly property var addonCommands: {
            const registry = typeof redesignAddonUi === "undefined" ? null : redesignAddonUi
            if (!registry) return []
            registry.revision
            return registry.commands.filter(entry => entry.document.hook === "player.actions@1").slice(0, 16)
        }
        readonly property bool discoveryAvailable: {
            const backend = typeof redesignDiscoveryService === "undefined" ? null : redesignDiscoveryService
            if (!backend) return false
            backend.revision
            return backend.sources.length > 0
        }
        property point anchorPoint
        property var discRows: []
        property var frameSnapshot: ({})
        customActions: {
            if (rootPlayer.openMenuKey === "disc") return discRows
            if (rootPlayer.openMenuKey === "ai") {
                const stats = frameSnapshot
                const label = Player.isStarted
                    ? qsTr("Playback statistics (%1 displayed, %2 late, %3 lost)")
                        .arg(stats.displayedPictures || 0).arg(stats.latePictures || 0).arg(stats.lostPictures || 0)
                    : qsTr("Playback statistics")
                return [
                    ...(["windows", "linux"].includes(Qt.platform.os) ? [
                        {id: "ai-upscale", text: rootPlayer.upscaleOn ? qsTr("Turn AI upscaling off") : qsTr("Turn AI upscaling on")},
                        {text: qsTr("AI sources"), children: [
                            {id: "dvd-upscale", text: qsTr("DVD video"), checked: rootPlayer.dvdUpscale},
                            {id: "video-upscale", text: qsTr("Other video"), checked: rootPlayer.videoUpscale}
                        ]},
                        {text: qsTr("Preferred AI mode"), children: [
                            {id: "scale-auto", text: qsTr("Automatic"), checked: !["balanced", "quality"].includes(rootPlayer.upscaleMethod) && !(rootPlayer.amdAvailable && rootPlayer.upscaleMethod === "amd") && !(rootPlayer.nvidiaAvailable && rootPlayer.upscaleMethod === "nvidia") && !(rootPlayer.intelAvailable && rootPlayer.upscaleMethod === "intel")},
                            ...(rootPlayer.intelAvailable ? [
                                {id: "scale-intel", text: rootPlayer.driverScaleName, checked: rootPlayer.upscaleMethod === "intel"}
                            ] : []),
                            ...(rootPlayer.amdAvailable ? [
                                {id: "scale-amd", text: qsTr("AMD VideoSR 1.0"), checked: rootPlayer.upscaleMethod === "amd"}
                            ] : []),
                            ...(rootPlayer.nvidiaAvailable ? [
                                {id: "scale-nvidia", text: qsTr("NVIDIA Video Super Resolution (experimental)"), checked: rootPlayer.upscaleMethod === "nvidia"}
                            ] : []),
                            {id: "scale-balanced", text: qsTr("LiveActionSR Balanced"), checked: rootPlayer.upscaleMethod === "balanced"},
                            {id: "scale-quality", text: qsTr("LiveActionSR Quality"), checked: rootPlayer.upscaleMethod === "quality"}
                        ]},
                        {text: qsTr("Video size"), children: [
                            {id: "size-original", text: qsTr("Original size (1:1)")},
                            {id: "size-fit", text: qsTr("Fit inside window")}
                        ]},
                        {text: ""}
                    ] : []),
                    {id: "ai-setup", text: qsTr("Set up an AI client…")},
                    {id: "ai-stats", text: label, checked: view.showStatistics},
                    {text: ""},
                    {id: "ai-quit", text: qsTr("End session and close this player")}
                ]
            }
            const rows = profiles.length ? profiles : [{id: "", name: qsTr("Default Profile")}]
            const current = rows.find(profile => profile.id === selectedProfile)
            const profileRows = rows.map(profile => ({id: "profile:" + profile.id, text: profile.name, checked: profile.id === selectedProfile}))
            profileRows.push({text: ""})
            if (current && current.id) profileRows.push({id: "profile-actions", text: qsTr("Rename or Delete “%1”…").arg(current.name)})
            profileRows.push({id: "new-profile", text: qsTr("New Profile…")})
            const result = [{id: "profiles", text: qsTr("Profile (%1)").arg(current ? current.name : qsTr("Default Profile")), children: profileRows},
                {id: "customize", text: qsTr("Customize Player")},
                {id: "shortcuts", text: qsTr("Keyboard Shortcuts")}]
            if (discoveryAvailable) result.push({id: "discovery", text: qsTr("Find media")})
            for (const command of addonCommands)
                result.push({id: "addon:" + command.id, text: qsTr("Add-on: %1").arg(command.name || command.id)})
            return result
        }
        // The same panel as the Episodes button of the control bar.
        episodesAvailable: view.discEpisodes || view.panelShown(view.layoutModel.episodesPanel.slice(6))
        onCustomActionTriggered: id => {
            if (id === "episodes") view.togglePanel(view.layoutModel.episodesPanel.slice(6))
            else if (id === "open-disc") rootPlayer.showDiscDialog()
            else if (id === "disc-keys") DialogsProvider.discKeysDialog()
            else if (id === "bluray-help") DialogsProvider.blurayPlaybackHelp()
            else if (id.startsWith("linux-")) rootPlayer.linuxDiscAction(id)
            else if (/^dvd:[A-Z]$/.test(id)) rootPlayer.playDisc(id.slice(-1), "dvd", false)
            else if (/^movie:[A-Z]$/.test(id) && !rootPlayer.pendingEject)
                rootPlayer.playDisc(id.slice(-1), "bluray", true)
            else if (id.startsWith("eject:") || id.startsWith("close-tray:")) rootPlayer.trayAction(id)
            else if (id === "ai-upscale") rootPlayer.setUpscaleEnabled(!rootPlayer.upscaleOn)
            else if (id === "size-original" || id === "size-fit") {
                const fit = id === "size-fit"
                if (!fit) playerPreferences.stage("zoom", 1)
                playerPreferences.stage("fit", fit ? 1 : 0)
                playerPreferences.stage("autoscale", fit)
            } else if (["scale-auto", "scale-balanced", "scale-quality", "scale-amd", "scale-nvidia", "scale-intel"].includes(id)) {
                if (id === "scale-auto" && rootPlayer.upscaleOn && Qt.platform.os === "linux") MainCtx.probeVideoSR()
                rootPlayer.upscaleMethod = id.slice(6)
                MainCtx.setSettingValue("video/upscaleMethod", rootPlayer.upscaleMethod)
            } else if (id === "dvd-film") {
                rootPlayer.dvdFilmRate = !rootPlayer.dvdFilmRate
                MainCtx.setSettingValue("video/dvdFilmRate", rootPlayer.dvdFilmRate)
            } else if (id === "dvd-upscale") {
                rootPlayer.dvdUpscale = rootPlayer.openMenuKey === "disc"
                    ? !(rootPlayer.upscaleEnabled && rootPlayer.dvdUpscale) : !rootPlayer.dvdUpscale
                if (rootPlayer.dvdUpscale) rootPlayer.setUpscaleEnabled(true)
                MainCtx.setSettingValue("video/dvdNeural2x", rootPlayer.dvdUpscale)
            } else if (id === "video-upscale") {
                rootPlayer.videoUpscale = !rootPlayer.videoUpscale
                if (rootPlayer.videoUpscale) rootPlayer.setUpscaleEnabled(true)
                MainCtx.setSettingValue("video/lowResNeural2x", rootPlayer.videoUpscale)
            } else if (id === "ai-setup")
                Qt.openUrlExternally("https://github.com/SoloSaftis/VLCCraft/blob/master/extras/mcp/README.md")
            else if (id === "ai-stats") view.showStatistics = !view.showStatistics
            else if (id === "ai-quit") DialogsProvider.quit()
            else if (id.startsWith("profile:")) {
                const profileId = id.slice(8)
                if (!applicationProfiles.selectPlayerPreset(profileId)) profileEditor.retrySelection(profileId)
            } else if (id === "profile-actions") {
                const current = profiles.find(profile => profile.id === selectedProfile)
                if (current) profileEditor.openProfileActions(current.id, current.name, anchorPoint.x, anchorPoint.y)
            } else if (id === "discovery") discoveryWindow.openSource("")
            else if (id.startsWith("addon:")) redesignAddonUi.triggerCommand(id.slice(6), {})
            else rootPlayer.menuAction(id)
        }
    }
    // VideoSurface continues to provide VLC's native context menu and hotkeys.
    QmlAudioContextMenu { id: audioContextMenu; ctx: MainCtx }
    Connections {
        target: MainCtx
        function onAskShow() { view.revealControls() }
        function onMainInterfaceModesChanged() {
            if (!MainCtx.minimalView && !MainCtx.playerView && Player.isStarted) { view.libraryOpen = true; view.libraryExpanded = true }
        }
    }
    Dialogs {
        z: 10
        bgContent: rootPlayer
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right; bottomMargin: view.controlsHeight }
    }
    Widgets.FloatingNotification {
        anchors { bottom: parent.bottom; left: parent.left; right: parent.right; margins: view.theme.dp(20); bottomMargin: view.controlsHeight + view.theme.dp(20) }
    }
}
