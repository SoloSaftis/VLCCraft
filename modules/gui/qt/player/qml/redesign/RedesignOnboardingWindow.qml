// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick
import QtQuick.Window
import VLC.MainInterface
import VLC.Style
import VLC.Dialogs

Window {
    id: root
    title: qsTr("Welcome — VLCCraft Media Player")
    width: Math.min(1114 * VLCStyle.scale, Screen.desktopAvailableWidth - 40)
    height: Math.min(783 * VLCStyle.scale, Screen.desktopAvailableHeight - 40)
    minimumWidth: Math.min(860 * VLCStyle.scale, Screen.desktopAvailableWidth - 40)
    minimumHeight: Math.min(600 * VLCStyle.scale, Screen.desktopAvailableHeight - 40)
    readonly property bool nativeFrame: Qt.platform.os === "linux"
    flags: nativeFrame ? (Qt.Window | Qt.WindowTitleHint | Qt.WindowSystemMenuHint |
                          Qt.WindowMinMaxButtonsHint | Qt.WindowCloseButtonHint)
                       : (Qt.Dialog | Qt.FramelessWindowHint)
    modality: Qt.ApplicationModal
    transientParent: MainCtx.intfMainWindow
    color: nativeFrame ? "#0e0e0e" : "transparent"
    visible: DialogsProvider.firstRunDialogVisible
    RedesignFirstRunSetup { id: setup; ctx: MainCtx }
    onVisibleChanged: if (visible) { raise(); requestActivate(); view.forceActiveFocus() }
    onClosing: event => { event.accepted = false; view.dismiss() }
    MouseArea { enabled: !root.nativeFrame; anchors.top: parent.top; width: parent.width; height: 40 * VLCStyle.scale; onPressed: root.startSystemMove() }
    RedesignOnboardingView {
        id: view
        anchors.fill: parent; anchors.margins: 12 * VLCStyle.scale
        anchors.topMargin: 8 * VLCStyle.scale; anchors.bottomMargin: 16 * VLCStyle.scale
        backend: setup
        nativeFrame: root.nativeFrame
        systemLight: MainCtx.colorScheme.desktopScheme === ColorSchemeModel.System
                     ? !VLCStyle.palette.isDark : MainCtx.colorScheme.desktopScheme === ColorSchemeModel.Day
        onFinished: DialogsProvider.dismissFirstRunDialog()
        onDismissRequested: DialogsProvider.dismissFirstRunDialog()
    }
}
