// Run with node --test modules/gui/qt/tests/test_linux_disc.mjs.
// Exercise the same QML handlers as the Disc menu, without a physical drive.
import { readFileSync } from "node:fs"
import { runInNewContext } from "node:vm"
import { test } from "node:test"
import assert from "node:assert/strict"

const source = readFileSync(new URL("../player/qml/redesign/RedesignPlayer.qml", import.meta.url), "utf8")
const token = "sr10-abcdef"
function fixture() {
    const calls = []
    const app = {
        Qt: {platform: {os: "linux"}},
        qsTr: text => ({arg: value => text.replace("%1", value)}),
        dvdFilmRate: true, dvdUpscale: false, upscaleEnabled: true,
        pendingEject: 0, linuxPendingToken: "", linuxTrayBusy: false,
        Player: {url: "bluray:///dev/sr10?play=main", playingState: 1, PLAYING_STATE_STOPPED: 0},
        MainCtx: {
            linuxDiscDrives: () => [token],
            linuxDiscPath: id => id === token ? "/dev/sr10" : "",
            linuxDiscTray: (id, eject) => calls.push([id, eject]),
        },
        MainPlaylistController: {
            append: (items, play) => calls.push([items[0], play]),
            stop: () => calls.push("stop")
        },
        ejectTimeout: {restart() {}, stop() {}},
        discError: () => calls.push("error"),
    }
    app.rootPlayer = app
    for (const name of ["discActions", "linuxDiscAction", "onPlayingStateChanged",
                        "onDiscActionsCancelled", "onLinuxDiscTrayFinished"]) {
        const start = source.indexOf("function " + name + "(")
        assert.ok(start > 0, name)
        const indent = source.slice(source.lastIndexOf("\n", start) + 1, start)
        const end = source.indexOf("\n" + indent + "}", start)
        runInNewContext(source.slice(start, end) + "\n}", app)
    }
    return {app, calls}
}

test("Linux offers menus and main title independently, even after a main title open", () => {
    const {app, calls} = fixture()
    const ids = Array.from(app.discActions(), a => a.id).filter(Boolean)
    assert.ok(ids.includes("bluray-help"))
    for (const action of ["movie", "bluray", "dvd"]) {
        const id = "linux-" + action + ":" + token
        assert.ok(ids.includes(id))
        app.linuxDiscAction(id)
    }
    assert.deepEqual(calls, [
        ["bluray:///dev/sr10?play=main", true],
        ["bluray:///dev/sr10", true],
        ["dvd:///dev/sr10", true]
    ])
    app.MainCtx.linuxDiscDrives = () => []
    assert.deepEqual(Array.from(app.discActions(), a => a.id), ["open-disc", "disc-keys", "bluray-help", "dvd-upscale", "dvd-film"])
})

test("active eject stops first and only dispatches once", () => {
    const {app, calls} = fixture()
    app.linuxDiscAction("linux-eject:" + token)
    app.linuxDiscAction("linux-eject:" + token)
    app.onPlayingStateChanged()
    assert.deepEqual(calls, ["stop"])
    app.Player.playingState = 0
    app.onPlayingStateChanged()
    app.onPlayingStateChanged()
    app.linuxDiscAction("linux-close:" + token)
    assert.deepEqual(calls, ["stop", [token, true]])
    app.onLinuxDiscTrayFinished("")
    app.linuxDiscAction("linux-close:" + token)
    assert.deepEqual(calls.at(-1), [token, false])
})

test("quit cancels a pending eject", () => {
    const {app, calls} = fixture()
    app.linuxDiscAction("linux-eject:" + token)
    app.onDiscActionsCancelled()
    app.Player.playingState = 0
    app.onPlayingStateChanged()
    assert.deepEqual(calls, ["stop"])
})

test("rejects stale and malformed actions, leaves other drives playing", () => {
    const {app, calls} = fixture()
    app.linuxDiscAction("linux-eject:/dev/sr10")
    app.linuxDiscAction("linux-eject:sr10-ff00")
    app.linuxDiscAction("linux-close:" + token)
    assert.deepEqual(calls, ["error", "error"])
    app.Player.url = "dvd:///dev/sr1"
    app.linuxDiscAction("linux-eject:" + token)
    assert.deepEqual(calls.at(-1), [token, true])
})

test("disc keys follow focus inside the pad without claiming unrelated controls", () => {
    const pad = readFileSync(new URL("../player/qml/NavigationBox.qml", import.meta.url), "utf8")
    const navigationBox = {parent: null}
    const button = {parent: {parent: navigationBox}}
    const body = pad.match(/readonly property bool padFocus: \{([\s\S]*?)\n    \}/)[1]
    const owns = focusItem => runInNewContext('(() => {' + body + '})()', {focusItem, navigationBox})
    assert.equal(owns(navigationBox), true)
    assert.equal(owns(button), true)
    assert.equal(owns({parent: null}), false)
    assert.equal(owns(null), false)
})

test("AI master switch preserves the source selection and mode, including first use", () => {
    const settings = {}
    let probes = 0
    const state = {
        Qt: {platform: {os: "linux"}},
        dvdUpscale: false, videoUpscale: false, upscaleEnabled: true, upscaleMethod: "quality",
        MainCtx: {probeVideoSR: () => ++probes, setSettingValue: (key, value) => { settings[key] = value }},
        Player: {isStarted: true, isMenu: false, isInteractive: false,
                 url: "file:///clip.mp4", hasVideoOutput: true,
                 length: {valid: () => true, toSeconds: () => 60}},
    }
    const start = source.indexOf("function setUpscaleEnabled(")
    const end = source.indexOf("\n    }", start)
    runInNewContext(source.slice(start, end) + "\n}", state)
    const predicate = source.split("readonly property bool requestUpscale: {")[1].split("\n    }")[0]
    const requested = () => {
        state.upscaleOn = runInNewContext(source.split("readonly property bool upscaleOn: ")[1].split("\n")[0], state)
        return runInNewContext("(function() {" + predicate + "})()", state)
    }
    assert.equal(requested(), false)
    state.setUpscaleEnabled(true)
    assert.equal(requested(), true)
    assert.equal(settings["video/dvdNeural2x"], true)
    state.videoUpscale = false
    state.Player.url = "dvd:///dev/sr0"
    assert.equal(requested(), true)
    state.setUpscaleEnabled(false)
    assert.equal(settings["video/upscaleEnabled"], false)
    assert.equal(requested(), false)
    state.setUpscaleEnabled(true)
    assert.equal(requested(), true)
    assert.equal(probes, 2)
    assert.equal(state.videoUpscale, false)
    assert.equal(state.upscaleMethod, "quality")
    state.Player.isMenu = true
    assert.equal(requested(), false)
    state.Player.isMenu = false
    state.Player.url = "file:///clip.mp4"
    assert.equal(requested(), false)
})

test("Vendor scaling requires a verified helper and never overrides disabled or explicit modes", () => {
    const code = source.split("readonly property int scaleCommand: ")[1].split("onScaleCommandChanged:")[0]
    function command(upscaleMethod, amdAvailable = true, requestUpscale = true, nvidiaAvailable = false) {
        return runInNewContext(code, {upscaleMethod, amdAvailable, requestUpscale, nvidiaAvailable})
    }
    assert.equal(command("nvidia"), command("auto"))
    assert.equal(command("nvidia", false), command("auto", false))
    assert.equal(command("nvidia", false, true, true), 0x00720007)
    assert.equal(command("nvidia", false, false, true), 0x00720000)
    assert.equal(command("amd"), 0x00720006)
    assert.equal(command("amd", true, false), 0x00720000)
    assert.equal(command("amd", false), command("auto", false))
    assert.equal(command("auto", false), 0x00720004)
    assert.equal(command("auto"), 0x00720008)
    assert.equal(command("intel"), 0x00720008)
    assert.equal(command("auto", true, false), 0x00720000)
    assert.equal(command("quality"), 0x00720005)
    assert.equal(command("balanced"), 0x00720001)
})


test("disc menu stays in the toolbar and off the directional pad", () => {
    const pad = readFileSync(new URL("../player/qml/NavigationBox.qml", import.meta.url), "utf8")
    const player = readFileSync(new URL("../player/qml/redesign/RedesignPlayer.qml", import.meta.url), "utf8")
    assert.doesNotMatch(pad, /navBackButton|VLCIcons[.](home|dvd_menu|back)|onClicked: Player[.]sectionMenu/)
    assert.doesNotMatch(pad, /Backspace|discBack|Player[.]sectionMenu/)
    const keys = readFileSync(new URL("../util/keyhelper.hpp", import.meta.url), "utf8")
    assert.match(keys, /bool matchCancel[^}]*Qt::Key_Backspace/)
    assert.match(player, /action === "discMenu".*Player[.]sectionMenu/)
})

test("AACS setup handles only the specific configuration notice and respects disabled notifications", () => {
    const dialogs = readFileSync(new URL("../dialogs/dialogs/qml/Dialogs.qml", import.meta.url), "utf8")
    const start = dialogs.indexOf("function showNotice()")
    const end = dialogs.indexOf("\n    }", start)
    assert.ok(start > 0 && end > start)
    const calls = []
    const app = {
        DialogErrorModel: {notificationAllowed: false, notificationTitle: "Blu-ray AACS (KEYDB.cfg)",
                           notificationDetails: "AACS setup required"},
        DialogsProvider: {discKeysDialog: reason => calls.push(reason)},
        root: {Window: {window: null}, hideNotice: () => calls.push("hide")},
        errorPopup: {state: "hidden"},
        hideErrorPopupTimer: {restart: () => calls.push("ordinary")}
    }
    runInNewContext(dialogs.slice(start, end) + "\n}", app)
    app.showNotice()
    assert.deepEqual(calls, [])
    app.DialogErrorModel.notificationAllowed = true
    app.showNotice()
    assert.deepEqual(calls, ["hide", "AACS setup required"])
    app.DialogErrorModel.notificationTitle = "Blu-ray error"
    app.showNotice()
    assert.equal(app.errorPopup.state, "visible")
    assert.deepEqual(calls, ["hide", "AACS setup required", "ordinary"])
})
