# Windows playback

The Windows player chooses its Qt compositor before the first window opens. Video decoding and the Direct3D 11 HDR swap chain are separate from the renderer used for controls.

* **VLCCraft** uses the native video window and software controls for automatic selection on Windows 8 and later. Use this profile for movies and Blu-ray. It avoids a second GPU render loop for the controls. The music scenes have simpler software versions in this mode.
* **VLCCraft Music** starts a separate instance with the Qt GPU renderer. It uses the same ten shaders as Linux, including the stereo meters and waveform. The compositor is named `win7` even on Windows 11. Leave `QT_QUICK_BACKEND` unset and disable reduced motion to animate the scenes.

For a native installation, run the following from this directory to add the music shortcut to the current user's Start menu. For a portable build, you can also run the second command directly.

```powershell
./install-music-shortcut.ps1 -Player 'C:\path\to\VLCCraft\vlccraft.exe'
& 'C:\path\to\VLCCraft\vlccraft.exe' --no-one-instance --qt-compositor=win7 --qt-titlebar --hw-dec --audio --vout=direct3d11 --d3d11-hdr-mode=auto
```

Explicit compositor and Qt backend settings take precedence. See [Windows initialization](../../../../src/win32/specific.c), the [shared shaders](../../../../modules/gui/qt/shaders/MusicScene.frag), [HDR checks](../../../../README.md#hdr-on-windows-11) and [Blu-ray notes](../../../../doc/bluray-playback.md). Use a fresh log per run and compare steady playback separately from resizing and fullscreen transitions. The optional `-RequireGpuInterface` check verifies Qt adapter selection independently of D3D11VA.
