# SPDX-License-Identifier: GPL-2.0-or-later
import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
spec = importlib.util.spec_from_file_location('build_msix', HERE.parent / 'build-msix.py')
msix = importlib.util.module_from_spec(spec)
spec.loader.exec_module(msix)


class MsixTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.package = Path(temp.name) / 'VLCCraft'
        self.stage = Path(temp.name) / 'MSIX staging'
        self.version = '2026.12.16.1'
        for name in ('vlccraft.exe', 'libvlc.dll', 'libvlccore.dll', 'plugins/codec/sample.dll'):
            path = self.package / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(name.encode())

    def test_stage(self):
        msix.stage(self.package, self.stage, self.version)
        manifest = ET.parse(self.stage / 'AppxManifest.xml')
        self.assertEqual(manifest.find('{*}Identity').attrib, dict(
            Name='SoloSaftis.VLCCraft', Publisher='CN=SoloSaftis',
            Version=self.version, ProcessorArchitecture='x64'))
        app = manifest.find('.//{*}Application')
        self.assertEqual(app.get('EntryPoint'), 'Windows.FullTrustApplication')
        self.assertEqual(app.get('Executable'), 'vlccraft.exe')
        self.assertEqual(manifest.find('.//{*}Capability').get('Name'), 'runFullTrust')
        visual = app.find('{*}VisualElements')
        for size, name in ((50, manifest.findtext('.//{*}Logo')), (44, visual.get('Square44x44Logo')),
                           (150, visual.get('Square150x150Logo'))):
            with Image.open(self.stage / name.replace('\\', '/')) as image:
                self.assertEqual(image.size, (size, size))
                self.assertEqual(image.format, 'PNG')
        for path in self.package.rglob('*'):
            if path.is_file():
                self.assertEqual(path.read_bytes(), (self.stage / path.relative_to(self.package)).read_bytes())
        with self.assertRaises(ValueError):
            msix.stage(self.package, self.stage, self.version)

    def test_reject_invalid_versions(self):
        for version in ('1.0.0-beta.1', '0.1.1.1', '1.2.3.65536', '1.2.3.00', '1.2.3.4"'):
            with self.subTest(version=version), self.assertRaises(ValueError):
                msix.stage(self.package, self.stage, version)

    def test_reject_unexpected_files_and_incomplete_payload(self):
        for name in ('portable', 'plugins/private.PFX', 'signing.key', 'key.p12', 'private.pem'):
            path = self.package / name
            path.touch()
            with self.subTest(name=name), self.assertRaises(ValueError):
                msix.stage(self.package, self.stage, self.version)
            path.unlink()
        (self.package / 'vlccraft.exe').unlink()
        with self.assertRaises(ValueError):
            msix.stage(self.package, self.stage, self.version)
