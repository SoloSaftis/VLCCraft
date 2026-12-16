# SPDX-License-Identifier: GPL-2.0-or-later
# Run only on a disposable Windows runner with the Windows SDK and Pillow.
param(
    [Parameter(Mandatory)] [string] $Package,
    [Parameter(Mandatory)] [string] $Downloads,
    [Parameter(Mandatory)] [string] $Tag,
    [Parameter(Mandatory)] [string] $Version
)
$ErrorActionPreference = 'Stop'
$encoded = $env:MSIX_PFX_BASE64
$secret = $env:MSIX_PFX_PASSWORD
$env:MSIX_PFX_BASE64 = $env:MSIX_PFX_PASSWORD = $null
$metadataPath = Join-Path $Downloads 'windows-build.json'
$metadata = Get-Content $metadataPath -Raw | ConvertFrom-Json -AsHashtable
if ($metadata.version -ne $Tag) { throw 'Windows build version mismatch' }
$base = Join-Path $Downloads "vlccraft-$Tag-win64"
$msix = "$base.msix"
$public = "$base.cer"
$sdk = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.*\x64\makeappx.exe" |
    Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
if (!$sdk) { throw 'MakeAppx not found in Windows SDK' }
$signTool = Join-Path $sdk.DirectoryName 'signtool.exe'
$work = New-Item -ItemType Directory -Path (Join-Path $env:RUNNER_TEMP ([guid]::NewGuid().ToString()))
$stage = Join-Path $work 'stage'
$check = Join-Path $work 'unpacked'
$cert = $null
$trusted = $null
try {
    python "$PSScriptRoot/build-msix.py" $Package --stage $stage --version $Version
    if ($LASTEXITCODE) { throw 'MSIX staging failed' }
    & $sdk.FullName pack /d $stage /p $msix /o
    if ($LASTEXITCODE) { throw 'MakeAppx pack failed' }

    $testSigned = !$encoded
    if ($testSigned -and !$secret) {
        Write-Warning 'Test signing with an ephemeral certificate'
        $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject 'CN=SoloSaftis' -HashAlgorithm SHA256 -KeyExportPolicy NonExportable -CertStoreLocation Cert:\CurrentUser\My
    } else {
        if (!$encoded -or !$secret) { throw 'Both MSIX signing secrets required' }
        $pfx = Join-Path $work 'signing.pfx'
        [IO.File]::WriteAllBytes($pfx, [Convert]::FromBase64String($encoded))
        $password = ConvertTo-SecureString $secret -AsPlainText -Force
        $cert = Import-PfxCertificate -FilePath $pfx -Password $password -CertStoreLocation Cert:\CurrentUser\My
        Remove-Item $pfx
    }
    if ($cert.Count -ne 1 -or $cert.Subject -ne 'CN=SoloSaftis') { throw 'Wrong MSIX signing certificate' }
    Export-Certificate -Cert $cert -FilePath $public -Type CERT | Out-Null
    & $signTool sign /fd SHA256 /sha1 $cert.Thumbprint $msix
    if ($LASTEXITCODE) { throw 'MSIX signing failed' }
    if ($testSigned) {
        $trusted = Import-Certificate -FilePath $public -CertStoreLocation Cert:\LocalMachine\TrustedPeople
    }
    & $signTool verify /pa /v $msix
    if ($LASTEXITCODE) { throw 'MSIX signature verification failed' }
    & $sdk.FullName unpack /p $msix /d $check /o
    if ($LASTEXITCODE) { throw 'MakeAppx unpack failed' }
    Get-ChildItem $stage -File -Recurse | ForEach-Object {
        $relative = [IO.Path]::GetRelativePath($stage, $_.FullName)
        $copy = Join-Path $check $relative
        if ((Get-FileHash -LiteralPath $_.FullName).Hash -ne (Get-FileHash -LiteralPath $copy).Hash) {
            throw "MSIX payload mismatch for $relative"
        }
    }
    foreach ($extension in 'msix', 'cer') {
        $file = Get-Item "$base.$extension"
        $hash = (Get-FileHash $file.FullName).Hash.ToLowerInvariant()
        [IO.File]::WriteAllText("$($file.FullName).sha256", "$hash  $($file.Name)`n")
        $metadata[$extension] = @{asset_name=$file.Name; size=$file.Length; sha256=$hash}
    }
    $metadata.msix.version = $Version
    $metadata.msix.test_signed = $testSigned
    $metadata | ConvertTo-Json -Depth 30 | Set-Content $metadataPath -Encoding utf8NoBOM
} finally {
    if ($trusted) { Remove-Item "Cert:\LocalMachine\TrustedPeople\$($trusted.Thumbprint)" }
    if ($cert) { $cert | ForEach-Object { Remove-Item "Cert:\CurrentUser\My\$($_.Thumbprint)" -DeleteKey } }
    Remove-Item $work -Recurse -Force
}
