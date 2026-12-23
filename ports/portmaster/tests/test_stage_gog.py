from hashlib import sha256
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from ports.portmaster import stage_gog


class StageGogTest(unittest.TestCase):
    def setUp(self):
        artifacts = Path(__file__).resolve().parents[3] / "artifacts" / "portmaster"
        artifacts.mkdir(parents=True, exist_ok=True)
        root = Path(self.enterContext(tempfile.TemporaryDirectory(dir=artifacts)))
        self.source = root / "install"
        self.target = root / "private" / "gamedata"
        self.source.mkdir()
        data = b"fixture only, not a real PE"
        self.put("DKREIGN.EXE", data)
        self.put("tactics.cfg", b"profile")
        self.put("Dark/PACKMAN.CFG", b"original")
        self.put("Music/Track02.ogg", b"fixture")
        self.put("unrelated.exe", b"not allowed")
        self.enterContext(patch.object(stage_gog, "GOG_HASH", sha256(data).hexdigest()))
        self.enterContext(patch.object(stage_gog, "REQUIRED",
                                       (*stage_gog.ROOT_FILES, "dark/packman.cfg", "music/track02.ogg")))

    def put(self, name, data):
        path = self.source / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)

    def test_stages_allowlist_with_canonical_launcher_names(self):
        self.assertEqual(stage_gog.stage(self.source, self.target), 4)
        self.assertEqual({p.name for p in self.target.iterdir()}, {"dark", "music", "dkreign.exe", "TACTICS.CFG"})
        self.assertTrue((self.source / "unrelated.exe").exists())

    def test_restages_legacy_output_without_copying_legacy_files(self):
        stage_gog.stage(self.source, self.target)
        for name in ("LAYOUT.CFG", "default.ldl", "language.ldl", "string.ldl", "string_e.ldl"):
            self.put(name, b"legacy")
            (self.target / name).write_bytes(b"legacy")
        self.assertEqual(stage_gog.stage(self.source, self.target), 4)
        self.assertEqual({p.name for p in self.target.iterdir()}, {"dark", "music", "dkreign.exe", "TACTICS.CFG"})

    def test_rejects_bad_pe_without_replacing_stage(self):
        stage_gog.stage(self.source, self.target)
        original = (self.target / "dkreign.exe").read_bytes()
        self.put("DKREIGN.EXE", b"wrong version")
        with self.assertRaisesRegex(RuntimeError, "Unsupported dkreign.exe"):
            stage_gog.stage(self.source, self.target)
        self.assertEqual((self.target / "dkreign.exe").read_bytes(), original)

    def test_accepts_signed_installer_hotfix_payload(self):
        data = b"hotfix fixture"
        self.put("DKREIGN.EXE", data)
        with patch.object(stage_gog, "GOG_HOTFIX_HASH", sha256(data).hexdigest()):
            self.assertEqual(stage_gog.stage(self.source, self.target), 4)
        self.assertEqual((self.target / "dkreign.exe").read_bytes(), data)

    def test_packed_executable_overrides_unpacked_private_stage(self):
        packed = self.source.parent / "packed.exe"
        packed.write_bytes((self.source / "DKREIGN.EXE").read_bytes())
        self.put("DKREIGN.EXE", b"unpacked")
        self.assertEqual(stage_gog.stage(self.source, self.target, packed_exe=packed), 4)
        self.assertEqual((self.target / "dkreign.exe").read_bytes(), packed.read_bytes())
        self.assertEqual((self.source / "DKREIGN.EXE").read_bytes(), b"unpacked")

    def test_rejects_nested_destination(self):
        with self.assertRaisesRegex(RuntimeError, "separate trees"):
            stage_gog.stage(self.source, self.source / "private")

    def test_copy_failure_preserves_existing_stage(self):
        stage_gog.stage(self.source, self.target)
        self.put("Dark/PACKMAN.CFG", b"updated")
        with patch.object(stage_gog.shutil, "copyfile", side_effect=OSError("test failure")):
            with self.assertRaisesRegex(OSError, "test failure"):
                stage_gog.stage(self.source, self.target)
        self.assertEqual((self.target / "dark" / "PACKMAN.CFG").read_bytes(), b"original")
