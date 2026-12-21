"""Regression coverage for deleting numbered Progress folders."""
from pathlib import Path
import json
import time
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

    def test_recover_without_replacing_damaged_current(self):
        source = self.root / "progress"
        good = rta_saves.publish(source, [("folder", "/RTA"), ("file", "/RTA/data", b"save")])
        (source / "current").write_text("broken")
        dest = self.root / "copy"
        version = rta_saves.recover_copy(source, good, dest)
        self.assertEqual((dest / version / "001.sav").read_bytes(), b"save")
        self.assertEqual((source / "current").read_text(), "broken")
        with self.assertRaises(FileExistsError):
            rta_saves.recover_copy(source, good, dest)
        with self.assertRaises(ValueError):
            rta_saves.recover_copy(source, good, source / "copy")
        (source / good / "001.sav").write_bytes(b"")
        with self.assertRaises(ValueError):
            rta_saves.recover_copy(source, good, self.root / "bad")
        self.assertFalse((self.root / "bad").exists())

    def test_legacy_migration_and_retention(self):
        raw = rta_saves.load(self.root)
        rta_saves.store(self.root, raw)
        old = self.pointer.read_text()
        source = self.root / old
        (source / 'format').unlink()
        original = {p.name:p.read_bytes() for p in source.iterdir()}
        card = rta_saves.load(self.root)
        self.assertFalse((self.root / 'before-v1').exists())
        for _ in range(11):
            rta_saves.store(self.root, card)
        self.assertEqual((self.root / 'before-v1').read_text(), old)
        self.assertEqual((self.root / self.pointer.read_text() / 'format').read_bytes(), b'1')
        self.assertEqual(original, {p.name:p.read_bytes() for p in source.iterdir()})
        self.assertEqual(len(rta_saves.load(self.root, old)), len(card))

    def test_newer_format_blocks_read_and_write(self):
        raw = rta_saves.load(self.root)
        rta_saves.store(self.root, raw)
        current = self.pointer.read_text()
        for marker in (b'2', b'', b'10'):
            (self.root / current / 'format').write_bytes(marker)
            with self.assertRaisesRegex(ValueError, 'Unsupported save format'):
                rta_saves.load(self.root, prefix=True)
            with self.assertRaisesRegex(ValueError, 'Unsupported save format'):
                rta_saves.store(self.root, raw)
            self.assertEqual(current, self.pointer.read_text())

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

    def test_online_completion_preserves_local_settings_and_slots(self):
        folder = '/BASLUS-20973'
        config = folder + folder
        slot = bytes(range(256)) * (0x4bc78 // 256) + bytes(0x4bc78 % 256)
        original = bytes([2]) + bytes([77]) * 759
        raw = rta_saves.mc.make_card(time.localtime(), items=[
            ('folder', folder), ('file', config, original), ('file', config + '_slot2', slot)])
        # A later flush can still start with the pre-completion card image.
        for mask in (8, 24):
            rta_saves.store(self.root, raw, bytes([mask]) + bytes([255]) * 760)
            current = self.root / self.pointer.read_text()
            files = {path: (current / f'{i:03}.sav').read_bytes()
                     for i, (kind, path, _) in enumerate(json.loads((current / 'index.json').read_text()))
                     if kind == 'file'}
            self.assertEqual(files, {config: bytes([2 | mask]) + original[1:], config + '_slot2': slot})
            self.assertEqual(len(rta_saves.load(self.root)), len(raw))

    def test_first_online_completion_and_invalid_masks(self):
        raw = rta_saves.load(self.root)
        for invalid in (b'', bytes(761), bytes([64]) + bytes(760), bytes([8]) + bytes(759)):
            with self.assertRaises(ValueError):
                rta_saves.store(self.root, raw, invalid)
        self.assertEqual(self.pointer.read_text(), '1797269993555145300')
        rta_saves.store(self.root, raw, bytes([8]) + bytes([255]) * 760)
        generation = self.root / self.pointer.read_text()
        self.assertEqual((generation / '001.sav').read_bytes()[:4], bytes([8, 0, 0, 0]))
        self.assertEqual(len(rta_saves.load(self.root)), len(raw))

    def test_short_write_does_not_publish(self):
        from unittest.mock import patch
        raw = rta_saves.load(self.root)
        rta_saves.store(self.root, raw)
        before = self.pointer.read_bytes()
        entries = set(self.root.iterdir())
        with patch.object(rta_saves.os, "fsync", side_effect=OSError("disk full")):
            with self.assertRaises(OSError):
                rta_saves.store(self.root, raw)
        self.assertEqual(self.pointer.read_bytes(), before)
        self.assertEqual(set(self.root.iterdir()), entries)
        self.assertEqual(len(rta_saves.load(self.root)), len(raw))

    def test_partial_deletion_stays_protected(self):
        backup = self.root / "1797269993555145299"
        backup.mkdir()
        with self.assertRaises(FileNotFoundError):
            rta_saves.load(self.root)
        self.assertTrue(backup.is_dir())

    def test_erased_suffix(self):
        from unittest.mock import patch
        fixed = time.localtime(1700000000)
        with patch.object(rta_saves.time, 'localtime', return_value=fixed):
            for data in (b'', bytes(131072) + b'tail'):
                if data:
                    rta_saves.publish(self.root, [('folder', '/RTA'), ('file', '/RTA/data', data)])
                full = rta_saves.load(self.root)
                prefix = rta_saves.load(self.root, prefix=True)
                self.assertEqual(len(prefix) % 528, 0)
                self.assertLess(len(prefix), len(full))
                self.assertEqual(prefix.ljust(8650752, b'\xff'), full)

    def test_missing_manifest_stays_protected(self):
        (self.root / self.pointer.read_text()).mkdir()
        with self.assertRaises(FileNotFoundError):
            rta_saves.load(self.root)


if __name__ == "__main__":
    unittest.main()
