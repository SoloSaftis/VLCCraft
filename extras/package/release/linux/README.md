# Linux playback

[AppRun](AppRun) starts the bundled Qt player. The packaging script copies it to the root of the AppDir. It resolves libraries relative to the extracted application and passes through file arguments. The native Arch build continues to use its own system installation.

Keep Linux display selection in the existing Qt compositor code. The player shares [music shaders](../../../../modules/gui/qt/shaders/MusicScene.frag) and [audio analysis](../../../../modules/gui/qt/player/music_analysis.hpp) with Windows. Do not force a Windows compositor or software Qt backend on Linux. For HDR and disc playback, follow the [Blu-ray playback notes](../../../../doc/bluray-playback.md).

From the repository root, run `python3 -m unittest discover -s extras/package/release/tests -p test_linux_runtime.py` to check launcher relocation and runtime packaging. The [container test](../verify-linux-container.sh) runs on a disposable CI image. Check Wayland and X11 playback on a real GPU separately.
