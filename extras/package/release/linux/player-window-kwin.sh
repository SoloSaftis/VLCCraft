#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# player-window-kwin.sh <pid> <size|maximize|minimize|restore> [w h]
# Changes the player's window through KWin scripting (Plasma, Wayland).
pid=$1 action=$2 w=${3:-0} h=${4:-0}
js=$(mktemp --suffix=.js)
cat > "$js" <<JS
for (const c of workspace.windowList()) {
    if (c.pid !== $pid || !c.normalWindow) continue;
    switch ("$action") {
    case "size": c.minimized = false; c.setMaximize(false, false); c.fullScreen = false;
        c.frameGeometry = {x: 40, y: 40, width: $w, height: $h}; break;
    case "maximize": c.minimized = false; c.setMaximize(true, true); break;
    case "minimize": c.minimized = true; break;
    case "restore": c.minimized = false; c.setMaximize(false, false); workspace.activeWindow = c; break;
    }
}
JS
name=player-window-$$
id=$(qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.loadScript "$js" "$name") || { rm -f "$js"; exit 3; }
qdbus6 org.kde.KWin "/Scripting/Script$id" org.kde.kwin.Script.run >/dev/null
sleep 0.2
qdbus6 org.kde.KWin /Scripting org.kde.kwin.Scripting.unloadScript "$name" >/dev/null
rm -f "$js"
