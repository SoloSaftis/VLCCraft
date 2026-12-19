# SPDX-License-Identifier: GPL-2.0-or-later
import importlib.util
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

spec = importlib.util.spec_from_file_location("keydb", Path(__file__).resolve().parents[1] / "scripts/keydb_update.py")
db = importlib.util.module_from_spec(spec)
spec.loader.exec_module(db)


def archive(day=1, count=1000, name="keydb.cfg", extra=False):
    raw = io.BytesIO()
    header = f"; # AACS keydb.cfg file created on Sunday, {day:02}-Dec-26 20:00:00 UTC\n"
    with zipfile.ZipFile(raw, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr(name, header + "".join(f"0x{i:040x} = synthetic\n" for i in range(count)))
        if extra:
            z.writestr("extra", "")
    raw.seek(0)
    return raw


class UpdateTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.target = self.root / "KEYDB.cfg"

    def test_initial_newer_equal_older(self):
        for day, expected in [(1, "installed"), (2, "installed"), (2, "current"), (1, "current")]:
            self.assertEqual(db.install(archive(day), self.target), expected)
        self.assertIn(b"02-Dec", self.target.read_bytes())

    def test_invalid_keeps_previous(self):
        db.install(archive(count=1001), self.target)
        first = self.target.read_bytes()
        for bad in [archive(day=2), archive(3, 2), archive(name="../keydb.cfg"),
                    archive(extra=True), archive(45), io.BytesIO(b"broken")]:
            with self.assertRaises((ValueError, zipfile.BadZipFile)):
                db.install(bad, self.target)
            self.assertEqual(self.target.read_bytes(), first)
            self.assertEqual(list(self.root.iterdir()), [self.target])

    def test_symlink(self):
        self.target.symlink_to(self.root / "elsewhere")
        with self.assertRaises(ValueError):
            db.install(archive(), self.target)

    def test_failed_commit(self):
        db.install(archive(), self.target)
        with patch.object(db.os, "replace", side_effect=PermissionError):
            with self.assertRaises(PermissionError):
                db.install(archive(2), self.target)
        self.assertIn(b"01-Dec", self.target.read_bytes())

    def test_network(self):
        with patch.object(db.http.client, "HTTPSConnection") as mock:
            response = mock.return_value.getresponse.return_value
            response.status = 200
            payload = archive().getvalue()
            response.getheader.return_value = str(len(payload))
            response.read.side_effect = [payload, b""]
            self.assertEqual(db.update(self.root, "nor"), "installed")
            mock.return_value.request.assert_called_once_with("GET", "/export/keydb_nor.zip")
            response.status = 302
            with self.assertRaises(ConnectionError):
                db.update(self.root, "nor")
            response.status = 200
            response.read.side_effect = [payload[:-2], b""]
            with self.assertRaises(ValueError):
                db.update(self.root, "nor")
            with self.assertRaises(ValueError):
                db.update(self.root, "../")


if __name__ == "__main__":
    unittest.main()
