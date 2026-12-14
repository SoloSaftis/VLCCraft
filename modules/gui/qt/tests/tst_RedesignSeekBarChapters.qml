// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtTest
import "../player/qml/redesign"

TestCase {
    name: "RedesignSeekBarChapters"
    width: 800; height: 100
    visible: true; when: windowShown
    ListModel {
        id: chapters
        ListElement { startPosition: 0; display: "Opening" }
        ListElement { startPosition: 0.25; display: "Second" }
        ListElement { startPosition: 0.5; display: "Third" }
    }
    RedesignSeekBar { id: bar; width: 800; chapterModel: chapters; timeForPosition: position => "T" }
    RedesignSeekBar { id: plain; y: 40; width: 800; timeForPosition: position => "T" }
    function marks(item) {
        const found = []
        for (let index = 0; index < item.children.length; ++index)
            if (item.children[index].objectName === "chapterMark" && item.children[index].visible) found.push(item.children[index].x)
        return found
    }
    function test_marksAtChapterStarts() {
        compare(bar.chapterCount, 3)
        // The first chapter starts where the line does and gets no mark.
        const found = marks(bar)
        compare(found.length, 2)
        verify(Math.abs(found[0] - 200) < 6 && Math.abs(found[1] - 400) < 6, JSON.stringify(found))
    }
    function test_chapterNameFollowsTheTime() {
        compare(bar.chapterNameAt(0.1), "Opening")
        compare(bar.chapterNameAt(0.25), "Second")
        compare(bar.positionText(0.6), "T  ·  Third")
    }
    function test_noChaptersNoMarks() {
        compare(plain.chapterCount, 0)
        compare(marks(plain).length, 0)
        compare(plain.positionText(0.6), "T")
    }
}
