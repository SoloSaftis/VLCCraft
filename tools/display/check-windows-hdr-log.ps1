# Check a verbose log from a single playback of the HDR10 reference clip.
# Require the display query as well as the swap chain. DirectComposition can
# accept PQ metadata while Windows is duplicating displays in SDR.
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Log,
    [ValidateSet('HDR10', 'SDR')] [string] $Expected = 'HDR10',
    [switch] $RequireAudio,
    [switch] $RequireIntelP010,
    [switch] $RequireGpuInterface,
    [switch] $RequireNoDrops,
    [switch] $RequireOnTime
)

$ErrorActionPreference = 'Stop'
$audio = $paced = $hardwareSurface = $pacingFailed = $false
$lateDrops = $decoderDrops = $displayedLate = 0
$display = $surface = $null
$adapterFlags = $null
$gpuInterface = $false
$metadata = $mapped = $ended = $false
foreach ($line in [IO.File]::ReadLines((Get-Item -LiteralPath $Log).FullName)) {
    switch -Regex ($line) {
        '^qt debug: \(qt\.rhi\.general\) Adapter \d+: .* flags 0x([0-9a-f]+)\)' {
            $adapterFlags = [Convert]::ToUInt32($Matches[1], 16)
        }
        '^qt debug: \(qt\.rhi\.general\) +using this adapter' {
            # DXGI_ADAPTER_FLAG_SOFTWARE is 0x2. Require an explicit selection.
            $gpuInterface = $null -ne $adapterFlags -and ($adapterFlags -band 2) -eq 0
            $adapterFlags = $null
        }
        '^d3d11va debug: limiting Intel P010 decode queue' { $paced = $true }
        '^d3d11va warning: disabling decode pacing' { $pacingFailed = $true }
        '^direct3d11 debug: Using pixel format (\S+)' { $hardwareSurface = $Matches[1] -eq 'VA_P010' }
        '^main debug: using aout stream module "wasapi"' { $audio = $true }
        '^main warning: picture is too late to be displayed' { $lateDrops++ }
        '^avcodec .*dropping frame' { $decoderDrops++ }
        '^main debug: picture displayed late' { $displayedLate++ }
        '^direct3d11 debug: Output max luminance: .*colorspace (.+), bits per color (\d+)' {
            $display = $Matches[1]
            $bits = [int]$Matches[2]
            $surface = $null
        }
        '^direct3d11 debug: using colorspace (.+)' {
            $surface = $Matches[1]
            $metadata = $mapped = $ended = $false
        }
        '^direct3d11 debug: Submitted HDR10 metadata to DXGI' { $metadata = $true }
        '^direct3d11 debug: SRC_TO_LINEAR = SRC_TRANSFER_PQ' { $mapped = $true }
        '^direct3d11 (warning: DXGI rejected HDR10 metadata|error:)' { throw $line }
        '^main debug: EOF reached' { $ended = $true }
    }
}
if ($RequireGpuInterface -and !$gpuInterface) {
    throw 'No hardware Qt graphics adapter selected. Check the compositor and QT_QUICK_BACKEND.'
}
if (!$display) { throw 'No DXGI display reading. Retry with --qt-compositor=win7.' }
if (!$surface -or !$ended) { throw 'No completed Direct3D 11 playback.' }
if ($Expected -eq 'HDR10') {
    if ($display -notlike '*Rec.2020 gamma:2084*' -or $bits -lt 10 -or
        $surface -notlike '*Rec.2020 gamma:2084*' -or !$metadata) {
        throw 'Expected a 10-bit or higher PQ display, PQ surface and accepted HDR10 metadata.'
    }
} elseif ($display -notlike '*Rec.709 gamma:22 *' -or
          $surface -notlike '*Rec.709 gamma:22 *' -or !$mapped) {
    throw 'Expected PQ conversion on a Rec.709 SDR display and surface.'
}
if ($RequireIntelP010 -and (!$paced -or !$hardwareSurface -or $pacingFailed)) {
    throw 'Expected active Intel D3D11VA pacing and a P010 hardware surface.'
}
if ($RequireAudio -and !$audio) { throw 'No WASAPI audio stream started.' }
if (($RequireNoDrops -or $RequireOnTime) -and ($lateDrops -or $decoderDrops)) {
    throw "Late picture drops: $lateDrops. Decoder drop messages: $decoderDrops."
}
if ($RequireOnTime -and $displayedLate) {
    throw "Pictures displayed late: $displayedLate."
}
[pscustomobject]@{
    Display = $display
    Bits = $bits
    Surface = $surface
    MetadataSubmitted = $metadata
    Wasapi = $audio
    QtHardwareAdapter = $gpuInterface
    IntelP010Pacing = $paced -and $hardwareSurface -and !$pacingFailed
    LateDrops = $lateDrops
    DecoderDropMessages = $decoderDrops
    DisplayedLate = $displayedLate
}
