// SPDX-License-Identifier: GPL-2.0-or-later
import QtQuick

Image {
    property string svg
    readonly property bool usesImageProvider: typeof redesignSvgImages !== "undefined" && !!redesignSvgImages
    // Qt scales provider requests. For standalone previews, request physical
    // pixels and let QImageReader detect the SVG from the bytes. Declaring
    // image/svg+xml would make Qt 6.12 scale the request again, unlike 6.8.
    readonly property real rasterScale: usesImageProvider ? 1 : Screen.devicePixelRatio
    sourceSize: Qt.size(width * rasterScale, height * rasterScale)
    fillMode: Image.PreserveAspectFit
    // Standalone QML previews do not have VLC's image providers.
    source: svg.length ? ((usesImageProvider ? "image://svgcolor/?_res_SVG=" : "data:application/octet-stream,") + encodeURIComponent(svg)) : ""
}
