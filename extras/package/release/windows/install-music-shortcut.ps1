# SPDX-License-Identifier: GPL-2.0-or-later
[CmdletBinding(SupportsShouldProcess)]
param([Parameter(Mandatory)] [string] $Player)

$ErrorActionPreference = 'Stop'
$exe = Get-Item -LiteralPath $Player
if ($exe.PSIsContainer -or $exe.Name -ne 'vlccraft.exe') {
    throw 'Specify the installed vlccraft.exe file.'
}
$path = Join-Path ([Environment]::GetFolderPath('Programs')) 'VLCCraft Music.lnk'
$shell = New-Object -ComObject WScript.Shell
$link = $shell.CreateShortcut($path)
if ((Test-Path -LiteralPath $path) -and $link.TargetPath -ne $exe.FullName) {
    throw "A shortcut for a different installation exists at $path."
}
if ($PSCmdlet.ShouldProcess($path, 'Install the GPU music shortcut')) {
    $link.TargetPath = $exe.FullName
    $link.WorkingDirectory = $exe.DirectoryName
    $link.Arguments = '--no-one-instance --qt-compositor=win7 --qt-titlebar --no-qt-video-autoresize --hw-dec --audio --vout=direct3d11 --d3d11-hdr-mode=auto'
    $link.Save()
}
