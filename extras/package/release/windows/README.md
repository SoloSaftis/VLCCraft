# Windows playback

The Windows player chooses its Qt compositor before the first window opens. Video decoding and the Direct3D 11 HDR swap chain are separate from the renderer used for controls.

Open **VLCCraft** for music, movies and Blu-ray. The Windows default uses the `win7` compositor on Windows 8 and later, including Windows 11. It keeps native Direct3D video and all ten GPU music effects available in the same window. Leave `QT_QUICK_BACKEND` unset and disable reduced motion to animate the scenes.

In the 2026.12.17.5 build, add `--qt-compositor=win7` to the existing shortcut to select this configuration. For troubleshooting, `--qt-compositor=platform` switches to software controls and simpler visualizers. Restart the player after a compositor change.

Explicit compositor and Qt backend settings take precedence. See [Windows initialization](../../../../src/win32/specific.c), the [shared shaders](../../../../modules/gui/qt/shaders/MusicScene.frag), [HDR checks](../../../../README.md#hdr-on-windows-11) and [Blu-ray notes](../../../../doc/bluray-playback.md). Use a fresh log per run and compare steady playback separately from resizing and fullscreen transitions. The optional `-RequireGpuInterface` check verifies Qt adapter selection independently of D3D11VA.
