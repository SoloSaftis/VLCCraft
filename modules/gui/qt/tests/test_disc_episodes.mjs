// SPDX-License-Identifier: GPL-2.0-or-later
// node --test modules/gui/qt/tests/test_disc_episodes.mjs
import assert from "node:assert/strict"
import { readFileSync } from "node:fs"
import { test } from "node:test"
import { runInNewContext } from "node:vm"

const source = readFileSync(new URL("../player/qml/redesign/RedesignQueuePanel.qml", import.meta.url), "utf8")
function fixture(names, current = -1) {
    const selected = []
    const titles = {
        get count() { return names.length },
        index: row => row,
        data: (row, role) => role === "display" ? names[row] : row === current,
        setData: (row, value, role) => selected.push([row, value, role])
    }
    const panel = {
        Qt: { DisplayRole: "display", CheckStateRole: "checked" },
        qsTr: text => text, Player: { titles }, episodes: [], selected, tab: 3
    }
    for (const name of ["refreshEpisodes", "selectEpisode"]) {
        const start = source.indexOf("function " + name + "(")
        const end = source.indexOf("\n    }", start)
        assert.ok(start > 0 && end > start)
        runInNewContext(source.slice(start, end + 6), panel)
    }
    panel.refreshEpisodes()
    return panel
}

test("direct play sorts features before bonuses and retains the original selection index", () => {
    const names = Array.from({ length: 40 }, (_, index) => "Bonus feature · " + String(index).padStart(5, "0") + ".mpls")
    names.push("With extras · 00100.mpls", "Alternate edition · 00101.mpls",
               "Main feature · 00103.mpls [2:28:21]")
    const panel = fixture(names, 42)
    assert.equal(panel.episodes.length, 43)
    assert.deepEqual(Array.from(panel.episodes.slice(0, 4), row => row.label),
                     ["Main feature", "Alternate edition", "With extras", "Bonus feature"])
    assert.equal(panel.episodes[0].details, "00103.mpls [2:28:21]")
    assert.equal(panel.episodes[0].current, true)
    panel.selectEpisode(panel.episodes[0])
    panel.selectEpisode(panel.episodes.at(-1))
    assert.deepEqual(panel.selected, [[42, true, "checked"], [39, true, "checked"]])
})

test("menu and missing titles do not hide later entries or change episode labels", () => {
    const panel = fixture(["Top Menu", "00100.mpls (4 chapters) | Pilot [43:20]",
                           "Title 3", "00102.mpls [42:56]", "First Play"])
    assert.deepEqual(Array.from(panel.episodes, row => row.index), [1, 3])
    assert.equal(panel.episodes[0].label, "Pilot")
    assert.equal(panel.episodes[0].details, "00100.mpls (4 chapters) [43:20]")
    assert.equal(panel.episodes[1].details, "00102.mpls [42:56]")
})

test("single localized feature remains available and stale selection is rejected", () => {
    const names = ["Film principal · 00007.mpls [1:30:00]"]
    const panel = fixture(names)
    assert.equal(panel.tab, 3)
    assert.equal(panel.episodes[0].label, "Film principal")
    names[0] = "Title 1"
    panel.selectEpisode(panel.episodes[0])
    assert.deepEqual(panel.selected, [])
    panel.refreshEpisodes()
    assert.equal(panel.tab, 0)
    assert.equal(panel.episodes.length, 0)
})
