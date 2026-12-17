# Compatibility entry point for existing release checks.
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Log,
    [ValidateSet('HDR10', 'SDR')] [string] $Expected = 'HDR10',
    [switch] $RequireAudio,
    [switch] $RequireIntelP010,
    [switch] $RequireGpuInterface,
    [switch] $RequireNoDrops
)

& "$PSScriptRoot/windows/test-windows-hdr.ps1" @PSBoundParameters
