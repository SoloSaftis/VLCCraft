# Linux playback

[AppRun](AppRun) starts the bundled Qt player. The packaging script copies it to the root of the AppDir. It resolves libraries relative to the extracted application and passes through file arguments. The native Arch build continues to use its own system installation.

Keep Linux display selection in the existing Qt compositor code. The player shares [music shaders](../../../../modules/gui/qt/shaders/MusicScene.frag) and [audio analysis](../../../../modules/gui/qt/player/music_analysis.hpp) with Windows. Do not force a Windows compositor or software Qt backend on Linux. For HDR and disc playback, follow the [Blu-ray playback notes](../../../../doc/bluray-playback.md).
