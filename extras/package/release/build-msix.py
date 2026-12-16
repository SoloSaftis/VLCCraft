#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Stage an extracted VLCCraft Windows package for the Windows SDK's MakeAppx."""
import argparse
from pathlib import Path
import re
import shutil

from version import ROOT

MANIFEST = r'''<?xml version="1.0" encoding="utf-8"?>
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10"
         xmlns:uap="http://schemas.microsoft.com/appx/manifest/uap/windows10"
         xmlns:rescap="http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities"
         IgnorableNamespaces="uap rescap">
  <Identity Name="SoloSaftis.VLCCraft" Publisher="CN=SoloSaftis"
            Version="{version}" ProcessorArchitecture="x64" />
  <Properties>
    <DisplayName>VLCCraft</DisplayName>
    <PublisherDisplayName>SoloSaftis</PublisherDisplayName>
    <Logo>Assets\StoreLogo.png</Logo>
  </Properties>
  <Dependencies>
    <TargetDeviceFamily Name="Windows.Desktop" MinVersion="10.0.17763.0" MaxVersionTested="10.0.26100.0" />
  </Dependencies>
  <Resources><Resource Language="en-US" /></Resources>
  <Applications>
    <Application Id="VLCCraft" Executable="vlccraft.exe" EntryPoint="Windows.FullTrustApplication">
      <uap:VisualElements DisplayName="VLCCraft" Description="VLCCraft media player"
          BackgroundColor="transparent" Square150x150Logo="Assets\Square150x150Logo.png"
          Square44x44Logo="Assets\Square44x44Logo.png" />
    </Application>
  </Applications>
  <Capabilities><rescap:Capability Name="runFullTrust" /></Capabilities>
</Package>
'''


def stage(package, destination, version):
    if (not re.fullmatch(r'[1-9][0-9]{0,4}(?:\.(?:0|[1-9][0-9]{0,4})){3}', version)
            or max(map(int, version.split('.'))) > 65535):
        raise ValueError('Expected a four-part MSIX version with components up to 65535')
    for name in ('vlccraft.exe', 'libvlc.dll', 'libvlccore.dll', 'plugins'):
        if not (package / name).exists():
            raise ValueError(f'Missing {name}')
    if destination.resolve().is_relative_to(package.resolve()) or (destination.exists() and any(destination.iterdir())):
        raise ValueError('Stage into a separate empty directory')
    for path in package.rglob('*'):
        if path.is_symlink() or path.suffix.lower() in ('.pfx', '.p12', '.key', '.pem'):
            raise ValueError(f'Unexpected package input: {path}')
    if (package / 'portable').exists():
        raise ValueError('Remove the portable profile before staging')
    from PIL import Image
    shutil.copytree(package, destination, dirs_exist_ok=True)
    assets = destination / 'Assets'
    assets.mkdir()
    with Image.open(ROOT / 'share/icons/256x256/vlccraft.png') as icon:
        for name, size in [('StoreLogo', 50), ('Square44x44Logo', 44), ('Square150x150Logo', 150)]:
            icon.resize((size, size), Image.Resampling.LANCZOS).save(assets / (name + '.png'))
    (destination / 'AppxManifest.xml').write_text(MANIFEST.format(version=version), encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('package', type=Path)
    parser.add_argument('--stage', type=Path, required=True)
    parser.add_argument('--version', required=True)
    args = parser.parse_args()
    stage(args.package, args.stage, args.version)
