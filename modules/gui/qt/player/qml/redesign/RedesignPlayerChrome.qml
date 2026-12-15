// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Layouts

Item {
    id: root
    required property RedesignTheme theme
    required property RedesignPlayerLayout model
    property real titleRowHeight: 0
    required property Item headerHost
    required property Item footerHost
    required property var controls
    property Component extraControlComponent
    property var extras: ({})
    readonly property var allControls: Object.assign({}, controls, extras)
    property var renderedLayout: model.defaults()
    // "custom" means that the layout zones hold the controls, which is so
    // for every layout but the one the bars are written in.
    readonly property real headerRightEdge: headerRight.x
    readonly property real headerOccupiedUntil: Math.max(headerLeft.x + headerLeft.width,
        headerCenter.implicitWidth > 0 ? headerCenter.x + headerCenter.width : 0)
    readonly property bool custom: JSON.stringify(renderedLayout) !== JSON.stringify(model.inlineLayout())
    property bool reserveEditingRow: true
    // The row above the buttons is as tall as the button row while the layout
    // is edited, so that controls can be dropped into it, and slim otherwise.
    readonly property bool aboveRowShown: (model.editing && reserveEditingRow) || (custom && renderedLayout.zones.above.length > 0)
    readonly property real aboveRowHeight: theme.dp(model.editing || !renderedLayout.zones.above.every(id => id === "timeline") ? 54 : 36)
    readonly property real controlsHeight: theme.dp(54) + (aboveRowShown ? aboveRowHeight : 0)
    property var originalParents: ({})
    // The controls in the order their bars declare them. The keys of
    // `controls` cannot give it: Qt 6.12 hands them over sorted by name.
    property var originalOrder: []
    property bool ready: false
    property bool applying: false
    property bool placed: false
    readonly property string controlIds: JSON.stringify(Object.keys(allControls))
    readonly property bool compactDividerGap: renderedLayout.zones.footerLeft.some(id => id.startsWith("divider:"))
    readonly property bool audioRight: JSON.stringify(renderedLayout.zones.footerRight.filter(id => id !== "fullscreen"))
        === JSON.stringify(["mute", "volume", "audio", "queue"])
    readonly property bool standardRight: {
        const ids = renderedLayout.zones.footerRight
        const standard = model.inlineLayout().zones.footerRight
        return audioRight || JSON.stringify(ids) === JSON.stringify(standard)
            || JSON.stringify(ids) === JSON.stringify(standard.concat(["fullscreen"]))
    }
    function gap(zone) {
        const ids = renderedLayout.zones[zone]
        if (zone === "footerLeft" && (compactDividerGap || (ids.length === 5
            && ids[0] === "previous" && ids[2] === "play" && ids[4] === "next"
            && ["backward10", "backward15"].includes(ids[1])
            && ["forward10", "forward15"].includes(ids[3])))) return 5
        if (zone === "footerRight" && standardRight) return 6
        return JSON.stringify(renderedLayout.zones[zone]) === JSON.stringify(["previous", "play", "next"]) ? 8 : 10
    }
    Instantiator {
        model: JSON.parse(root.controlIds)
        delegate: QtObject {
            required property string modelData
            readonly property Item control: root.allControls[modelData]
            readonly property Binding leftGap: Binding {
                target: control ? control.Layout : null
                property: "rightMargin"
                // Match the gaps around navigation and padded metadata.
                value: root.theme.dp(root.renderedLayout.zones.footerLeft.slice(-1)[0] === modelData || modelData === "title" ? 0
                    : modelData === "menu" && root.renderedLayout.zones.footerLeft[0] === "menu" ? 3 : modelData === "folder" ? 4 : 5)
                when: root.custom && !root.applying && root.compactDividerGap && !!control && control.parent === footerLeft
                    && !modelData.startsWith("divider:")
                restoreMode: Binding.RestoreBindingOrValue
            }
            readonly property Binding rightGap: Binding {
                target: control ? control.Layout : null
                property: "rightMargin"
                value: root.theme.dp(modelData === "mute" ? 4 : modelData === "volume" ? 9
                    : modelData === "settings" || (modelData === "audio" && root.audioRight) || (modelData === "queue" && root.renderedLayout.zones.footerRight.includes("fullscreen")) ? 8 : 0)
                when: root.custom && !root.applying && root.standardRight && !!control && control.parent === footerRight
                restoreMode: Binding.RestoreBindingOrValue
            }
        }
    }
    visible: false

    function hasTimeline(zone) { return renderedLayout.zones[zone].includes("timeline") }
    function hasSpacer(zone) { return renderedLayout.zones[zone].some(id => id.startsWith("spacer:")) }
    function hasStretch(zone) { return hasTimeline(zone) || hasSpacer(zone) }
    function preferredWidth(zone) {
        let width = 0, count = 0
        for (const id of renderedLayout.zones[zone]) {
            const control = allControls[id]
            if (!control || !control.visible) continue
            width += (control.implicitWidth || control.width) + control.Layout.leftMargin + control.Layout.rightMargin
            ++count
        }
        return width + Math.max(0, count - 1) * theme.dp(gap(zone))
    }
    function schedule() { if (ready) Qt.callLater(apply) }
    function apply() {
        // Reparenting a focused time editor cancels the pending seek.
        if (placed && JSON.stringify(renderedLayout) === JSON.stringify(model.layout)) return
        const targets = {headerLeft: headerLeft, headerCenter: headerCenter, headerRight: headerRight,
            footerLeft: footerLeft, footerCenter: footerCenter, footerRight: footerRight, above: above}
        const next = model.clone(model.layout)
        const isCustom = JSON.stringify(next) !== JSON.stringify(model.inlineLayout())
        applying = true
        const extra = Object.assign({}, extras)
        for (const zone of model.zones)
            for (const id of next.zones[zone])
                if (!controls[id] && !extra[id] && extraControlComponent)
                    extra[id] = extraControlComponent.createObject(root, {controlId: id})
        extras = extra
        // Keep the real controls alive: seeking, focus, menus and volume input
        // must keep their state when a layout moves a control to another bar.
        for (const id of Object.keys(allControls)) allControls[id].parent = root
        if (!isCustom) {
            for (const id of originalOrder) controls[id].parent = originalParents[id]
        } else {
            for (const zone of model.zones)
                for (const id of next.zones[zone])
                    if (allControls[id]) allControls[id].parent = targets[zone]
        }
        renderedLayout = next
        placed = true
        applying = false
    }
    Connections { target: root.model; function onLayoutChanged() { root.schedule() } }
    Component.onCompleted: {
        const parents = {}
        for (const id of Object.keys(controls)) parents[id] = controls[id].parent
        originalParents = parents
        const position = id => {
            const siblings = parents[id] ? parents[id].children : []
            for (let index = 0; index < siblings.length; ++index) if (siblings[index] === controls[id]) return index
            return -1
        }
        const placed = {}
        for (const id of Object.keys(controls)) placed[id] = position(id)
        originalOrder = Object.keys(controls).sort((first, second) => placed[first] - placed[second])
        ready = true
        schedule()
    }

    Item {
        parent: root.headerHost
        anchors.fill: parent
        visible: root.custom && !root.applying
        RowLayout {
            id: headerLeft
            objectName: "customHeaderLeft"
            anchors.verticalCenterOffset: root.titleRowHeight / 2
            x: root.theme.dp(4)
            anchors.verticalCenter: parent.verticalCenter
            spacing: 0
        }
        RowLayout {
            id: headerCenter
            objectName: "customHeaderCenter"
            anchors.centerIn: parent
            width: Math.max(0, parent.width - Math.max(headerLeft.x + headerLeft.width,
                parent.width - headerRight.x) * 2 - root.theme.dp(32))
            spacing: root.theme.dp(10)
        }
        RowLayout {
            id: headerRight
            objectName: "customHeaderRight"
            anchors.verticalCenterOffset: root.titleRowHeight ? (root.titleRowHeight - parent.height) / 2 : 0
            anchors.right: parent.right; anchors.rightMargin: root.allControls.close && root.allControls.close.flushToCorner ? 0 : root.theme.dp(6)
            anchors.verticalCenter: parent.verticalCenter
            spacing: 0
        }
    }
    Item {
        parent: root.footerHost
        anchors.bottom: parent.bottom
        width: parent.width; height: root.controlsHeight
        visible: root.custom && !root.applying
        RowLayout {
            id: above
            objectName: "customTimelineRow"
            x: root.theme.dp(20); y: root.theme.dp(root.aboveRowHeight < root.theme.dp(54) ? 4 : 1) + (root.aboveRowHeight - height) / 2
            width: parent.width - root.theme.dp(40)
            spacing: root.theme.dp(10)
        }
        Item {
            objectName: "playbackButtonRow"
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            // Reserve equal space on each side of the centered controls. The
            // timeline above keeps its own scale and full pointer target.
            readonly property real neededWidth: root.preferredWidth("footerCenter")
                + 2 * (Math.max(footerLeft.implicitWidth, footerRight.implicitWidth) + root.theme.dp(30))
            scale: root.hasStretch("footerCenter") || !root.hasTimeline("above") || !visible
                ? 1 : Math.min(1, parent.width / Math.max(1, neededWidth))
            width: scale > 0 ? parent.width / scale : 0
            height: root.theme.dp(54)
            RowLayout {
                id: footerLeft
                objectName: "customFooterLeft"
                x: root.theme.dp(20)
                width: root.hasSpacer("footerLeft") && !root.hasStretch("footerCenter")
                    ? Math.max(implicitWidth, (parent.width - root.preferredWidth("footerCenter")) / 2 - root.theme.dp(28)) : implicitWidth
                anchors.verticalCenter: parent.verticalCenter
                spacing: root.theme.dp(root.gap("footerLeft"))
            }
            RowLayout {
                id: footerCenter
                objectName: "customFooterCenter"
                x: root.hasStretch("footerCenter") ? footerLeft.x + footerLeft.width + root.theme.dp(10) : (parent.width - width) / 2
                width: root.hasStretch("footerCenter") ? Math.max(0, parent.width - footerLeft.width - footerRight.width - root.theme.dp(root.audioRight ? 57 : 56)) : root.preferredWidth("footerCenter")
                anchors.verticalCenter: parent.verticalCenter
                spacing: root.theme.dp(root.gap("footerCenter"))
            }
            RowLayout {
                id: footerRight
                objectName: "customFooterRight"
                anchors.right: parent.right; anchors.rightMargin: root.theme.dp(root.standardRight && !root.audioRight && !root.renderedLayout.zones.footerRight.includes("fullscreen") ? 17 : 18)
                width: root.hasSpacer("footerRight") && !root.hasStretch("footerCenter")
                    ? Math.max(implicitWidth, (parent.width - root.preferredWidth("footerCenter")) / 2 - root.theme.dp(28)) : implicitWidth
                anchors.verticalCenter: parent.verticalCenter
                spacing: root.theme.dp(root.gap("footerRight"))
            }
        }
    }
}
