# SPDX-License-Identifier: GPL-2.0-or-later
# Check a private verbose log from a multi-playlist BD-J disc.
param(
    [Parameter(Mandatory)][string]$Log,
    [ValidateRange(1,32)][int]$Title = 2,
    [switch]$AuthoredMenu,
    [switch]$RequireMenuReturn
)
$ErrorActionPreference = 'Stop'
$rows = @{}
$selected = $false
$played = $false
$audio = $false
$returned = $false
$resumed = $false
foreach ($line in [IO.File]::ReadLines((Resolve-Path -LiteralPath $Log).Path)) {
    if ($line -match 'Direct title (\d+): (\d{5}\.mpls) \((\d+) chapters\)') {
        $id = [int]$Matches[1]
        if ($id -ne $rows.Count + 1 -or $rows.ContainsValue($Matches[2])) {
            throw 'Duplicate or non-contiguous playlist mapping'
        }
        $rows[$id] = $Matches[2]
    } elseif ($line -match 'Selecting playlist (\d{5}\.mpls)') {
        if ($AuthoredMenu) { throw 'Unexpected direct selection' }
        $selected = $rows[$Title] -eq $Matches[1]
    } elseif ($line -match 'Active title (\d+): (\d{5}\.mpls) \((\d+) chapters\)') {
        if ($played) {
            if ([int]$Matches[1] -eq 0) { $returned = $true }
            elseif ($returned -and $rows[[int]$Matches[1]] -eq $Matches[2]) {
                $resumed = $true
                break
            }
            continue
        }
        if ([int]$Matches[1] -eq $Title -and ($AuthoredMenu -or $selected)) {
            if ($Matches[2] -ne $rows[$Title] -or [int]$Matches[3] -lt 1) {
                throw 'Wrong playlist or no chapters'
            }
            $played = $true
        }
    } elseif ($played -and !$returned -and $line -match 'MLP channels: 8\b') {
        $audio = $true
    }
}
if ($rows.Count -lt 2 -or !$played -or !$audio) {
    throw 'Expected multiple disc entries, selected playlist and eight-channel lossless audio'
}
if ($RequireMenuReturn -and !$resumed) {
    throw 'No return to top menu followed by episode playback'
}
"Verified title $Title ($($rows[$Title])) among $($rows.Count) playlists"
