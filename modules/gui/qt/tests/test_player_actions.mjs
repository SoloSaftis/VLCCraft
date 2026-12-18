// SPDX-License-Identifier: GPL-2.0-or-later
// Run with node --test modules/gui/qt/tests/test_player_actions.mjs.
// Feed the real QML action dispatcher controlled endpoints. A wiring error
// must fail even if the button still emits its expected visual signal.
import {readFileSync} from "node:fs"
import {runInNewContext} from "node:vm"
import {test} from "node:test"
import assert from "node:assert/strict"

const source = readFileSync(new URL("../player/qml/redesign/RedesignPlayer.qml", import.meta.url), "utf8")
const start = source.indexOf("function runCustomAction(")
const end = source.indexOf("\n    }", start)
assert.ok(start > 0 && end > start)

function fixture() {
    const calls = [], pending = []
    const record = name => (...args) => calls.push([name, ...args])
    const endpoint = name => new Proxy({}, {get: (_, key) => record(name + "." + key)})
    const view = {seekable: true, queueOpen: false, settingsPage: "audio",
                  layoutModel: {episodesPanel: "panel:episodes"}, togglePanel: record("panel")}
    const rootPlayer = {queueTab: 0}
    const anchor = {mapToGlobal: (x, y) => [x + 12, y + 36]}
    const context = {view, rootPlayer, Player: endpoint("player"),
                     MainPlaylistController: endpoint("queue"), DialogsProvider: endpoint("dialogs"),
                     favoriteLoader: {item: endpoint("favorite")}, castMenu: endpoint("cast"),
                     openLibraryCategory: record("library"), showCustomChoice: record("choice"),
                     Qt: {callLater: callback => pending.push(callback)}}
    runInNewContext(source.slice(start, end) + "\n}", context)
    return {calls, view, rootPlayer, anchor, context, flush: () => pending.splice(0).forEach(fn => fn()),
            press: action => context.runCustomAction(action, anchor)}
}

for (const [action, method] of Object.entries({
    stop: "queue.stop", abLoop: "player.toggleABloopState", repeat: "queue.toggleRepeatMode",
    shuffle: "queue.toggleRandom", record: "player.toggleRecord", snapshot: "player.snapshot",
    quit: "dialogs.quit", preferences: "dialogs.prefsDialog", properties: "dialogs.mediaInfoDialog",
    replay: "player.replay", chapterPrevious: "player.chapterPrev", chapterNext: "player.chapterNext",
    discMenu: "player.sectionMenu", bookmark: "dialogs.addBookmark", favorite: "favorite.toggle"
})) {
    test(action + " dispatches once to " + method, () => {
        const {press, calls} = fixture()
        press(action)
        assert.deepEqual(calls, [[method]])
    })
}

for (const seconds of [-15, -10, 10, 15]) {
    test("seek " + seconds + " respects seekability", () => {
        const {press, calls, view} = fixture()
        const action = (seconds < 0 ? "backward" : "forward") + Math.abs(seconds)
        view.seekable = false
        press(action)
        assert.deepEqual(calls, [])
        view.seekable = true
        press(action)
        assert.deepEqual(calls, [["player.jumpSeconds", seconds]])
    })
}

test("Cast uses global coordinates and settings use the actual button", () => {
    const {press, calls, anchor} = fixture()
    press("cast")
    assert.deepEqual(calls.shift(), ["cast.popup", [12, 36], true])
    for (const action of ["hdr", "zoom", "speed"]) {
        press(action)
        assert.deepEqual(calls.shift(), ["choice", action, anchor])
    }
})

test("switching tabs while loading uses the latest choice, pressing again closes it", () => {
    const {view, press, flush, rootPlayer} = fixture()
    press("chapters")
    assert.equal(rootPlayer.queueTab, 2)
    assert.equal(view.queueOpen, true)
    assert.equal(view.settingsPage, "")
    press("bookmarks")
    view.queueItem = {}
    flush()
    assert.equal(view.queueItem.tab, 1)
    assert.equal(view.queueOpen, true)
    press("bookmarks")
    assert.equal(view.queueOpen, false)
    press("rightSidebar")
    assert.equal(view.queueOpen, true)
    press("rightSidebar")
    assert.equal(view.queueOpen, false)
})

test("episode, library and mini-player buttons use distinct destinations", () => {
    const {press, calls, view} = fixture()
    press("episodes")
    press("playlists")
    press("pip")
    assert.deepEqual(calls, [["panel", "episodes"], ["library", 4]])
    assert.ok(view.libraryOpen && view.libraryExpanded && view.miniPlayerVisible)
})

test("unloaded favorite and obsolete custom button have no side effects", () => {
    const {press, context, calls} = fixture()
    context.favoriteLoader.item = null
    press("favorite")
    press("obsolete")
    assert.deepEqual(calls, [])
})
