# Validate one verbose BD-J menu -> UHD feature -> quit session.
# Check process exit separately. A stopped logger alone cannot prove exit.
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Log,
    [switch] $RequireNoDrops,
    [switch] $RequireSmoothPlayback
)

$ErrorActionPreference = 'Stop'
$cadence = $waitable = $false
$menu = $feature = $trueHD = $channels = $wasapi = $output = $false
$pacing = $surface = $display = $pq = $metadata = $pending = $closed = $false
$intro = [ordered]@{ Phase = 'Intro and menu'; DisplayedLate = 0; LateDrops = 0; DecoderDropMessages = 0 }
$title = [ordered]@{ Phase = 'Feature'; DisplayedLate = 0; LateDrops = 0; DecoderDropMessages = 0 }
$counts = $intro
$reader = [IO.File]::OpenText((Get-Item -LiteralPath $Log).FullName)
try {
    while ($null -ne ($line = $reader.ReadLine())) {
        switch -Regex ($line) {
            '^libbluray debug: BD-J graphics plane \d+ drawn' { $menu = $true }
            "^main debug: ES track added: 'audio/.*' \(fourcc: 'mlpa'\)" {
                if (!$menu) { throw 'No BD-J menu before the TrueHD title.' }
                $feature = $true
                $counts = $title
            }
            '^main warning: picture is too late to be displayed' { $counts.LateDrops++ }
            '^main debug: picture displayed late' { $counts.DisplayedLate++ }
            '^avcodec .*dropping frame' { $counts.DecoderDropMessages++ }
            '^d3d11va warning: (disabling decode pacing|No D3D11 decode surface)|^direct3d11 (warning: DXGI rejected HDR10 metadata|error:)' { throw $line }
            '^d3d11va warning: Intel P010 decode fence delayed' { $pending = $true }
            '^d3d11va debug: resuming Intel P010 decode pacing' { $pending = $false }
        }
        if (!$feature) { continue }
        switch -Regex ($line) {
            '^direct3d11 debug: using DXGI frame latency waitable object' { $waitable = $true }
            '^direct3d11 debug: video cadence [1-9]\d*/[1-9]\d* fps, DXGI duration [1-9]\d* .* (media|clock) timing$' { $cadence = $true }
            '^direct3d11 warning: (DXGI frame latency wait failed|DXGI rejected video cadence|SwapChain Present failed)' {
                if ($RequireSmoothPlayback) { throw $line }
            }
            '^avcodec debug: codec \(truehd\) started' { $trueHD = $true }
            '^mlp: MLP channels: 8 samplerate: 48000' { $channels = $true }
            '^main debug: using aout stream module "wasapi"' { $wasapi = $true }
            "^main debug: output '.*' 48000 Hz 3F2M2R/LFE " { $output = $true }
            '^d3d11va debug: limiting Intel P010 decode queue' { $pacing = $true }
            '^direct3d11 debug: Using pixel format (\S+)' { $surface = $Matches[1] -eq 'VA_P010' }
            '^direct3d11 debug: Output max luminance:' {
                $display = $line -match 'Rec.2020 gamma:2084 .*bits per color (10|12|16)$'
            }
            '^direct3d11 debug: using colorspace ' { $pq = $line -match 'Rec.2020 gamma:2084' }
            '^direct3d11 debug: Submitted HDR10 metadata to DXGI' { $metadata = $pq }
            '^-- logger module stopped --' { $closed = $true }
        }
    }
} finally {
    $reader.Dispose()
}
if (!$closed) { throw 'Missing TrueHD feature or incomplete shutdown.' }
if (!$trueHD -or !$channels -or !$wasapi -or !$output) { throw 'Expected TrueHD 7.1 and eight-channel WASAPI output.' }
if (!$pacing -or !$surface -or $pending) { throw 'Expected active Intel P010 hardware video.' }
if (!$display -or !$pq -or !$metadata) { throw 'Expected a 10-bit or higher PQ display and HDR10 metadata.' }
if ($RequireSmoothPlayback -and (!$cadence -or !$waitable)) { throw 'Missing DXGI frame pacing evidence.' }
foreach ($phase in $intro, $title) {
    [pscustomobject]$phase
    if ($RequireSmoothPlayback -and $phase.DisplayedLate) { throw "Late displays in $($phase.Phase)." }
    if (($RequireNoDrops -or $RequireSmoothPlayback) -and ($phase.LateDrops -or $phase.DecoderDropMessages)) {
        throw "Drops detected in $($phase.Phase)."
    }
}
