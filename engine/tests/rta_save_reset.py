"""Regression coverage for deleting numbered Progress folders."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import rta_saves


class ProgressReset(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.pointer = self.root / "current"
        self.pointer.write_text("1797269993555145300")

    def test_reset_and_save_again(self):
        raw = rta_saves.load(self.root)
        self.assertEqual(len(raw), 8650752)
        self.assertEqual(list(self.root.iterdir()), [self.pointer])
        rta_saves.store(self.root, raw)
        self.assertTrue((self.root / self.pointer.read_text() / "index.json").is_file())
        self.assertEqual(len(rta_saves.load(self.root)), len(raw))

    def test_erased_slot_is_not_published(self):
        name = "/BASLUS-20973/BASLUS-20973_slot0"
        damaged = bytes([255]) * 310392
        with self.assertRaises(ValueError):
            rta_saves.check_slots(self.root, [("file", name, damaged)])
        self.assertEqual(self.pointer.read_text(), "1797269993555145300")

    def test_partial_deletion_stays_protected(self):
        backup = self.root / "1797269993555145299"
        backup.mkdir()
        with self.assertRaises(FileNotFoundError):
            rta_saves.load(self.root)
        self.assertTrue(backup.is_dir())

    def test_missing_manifest_stays_protected(self):
        (self.root / self.pointer.read_text()).mkdir()
        with self.assertRaises(FileNotFoundError):
            rta_saves.load(self.root)


if __name__ == "__main__":
    unittest.main()
