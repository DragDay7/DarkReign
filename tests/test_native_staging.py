from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import project
import sandbox


class NativeStagingTests(unittest.TestCase):
    def setUp(self):
        project.ARTIFACTS.mkdir(exist_ok=True)
        temporary = self.enterContext(tempfile.TemporaryDirectory(dir=project.ARTIFACTS))
        self.root = Path(temporary)
        self.install = self.root / "owned"
        self.stage = self.root / "runtime/future-of-war"
        self.enterContext(mock.patch.object(project, "NATIVE_RUNTIME", self.stage))
        self.packed = self.put("dkreign.exe", b"test packed input")
        self.enterContext(mock.patch.object(project, "PACKED_SHA256", project.sha256(self.packed)))
        for relative in (*project.NATIVE_ROOT_FILES, *project.NATIVE_REQUIRED_DATA):
            self.put(relative, relative.encode("ascii"))

    def put(self, relative, value):
        path = self.install / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(value)
        return path

    def test_rejects_wrong_or_truncated_packed_input_before_using_cache(self):
        generated = self.root / "src/re/core/dk_data.cpp"
        generated.parent.mkdir(parents=True)
        generated.write_bytes(b"stale GOG data")
        for data in (b"changed packed data", b"test packed"):
            with self.subTest(data=data), mock.patch.object(project, "ROOT", self.root), \
                 mock.patch.object(project, "run") as extract:
                self.packed.write_bytes(data)
                with self.assertRaisesRegex(RuntimeError, "SHA-256 mismatch.*dkreign.exe"):
                    project.ensure_dk_data(self.install)
                with self.assertRaisesRegex(RuntimeError, "SHA-256 mismatch.*dkreign.exe"):
                    project.deploy_native(self.install)
                extract.assert_not_called()
                self.assertFalse(self.stage.exists())
        self.assertEqual(generated.read_bytes(), b"stale GOG data")

    def test_stale_generated_data_is_replaced_only_with_verified_input(self):
        generated = self.root / "src/re/core/dk_data.cpp"
        generated.parent.mkdir(parents=True)
        generated.write_bytes(b"stale GOG data")

        def extract(command, **kwargs):
            self.assertEqual(command[command.index("--input") + 1], self.packed)
            command[command.index("--output") + 1].write_bytes(b"target provenance")

        with mock.patch.object(project, "ROOT", self.root), mock.patch.object(project, "run", side_effect=extract):
            project.ensure_dk_data(self.install)
            self.assertEqual(generated.read_bytes(), b"target provenance")
            generated_time = generated.stat().st_mtime_ns
            project.ensure_dk_data(self.install)
            self.assertEqual(generated.stat().st_mtime_ns, generated_time)

    def test_missing_base_asset_leaves_previous_stage_untouched(self):
        self.stage.mkdir(parents=True)
        previous = self.stage / "existing.cfg"
        previous.write_bytes(b"existing")
        for relative in ("dark/scenario/FIXED/M01F/M01F.map", "dark/graphics/INTFACE/MOUSE.CRS",
                         "dark/shell/shellCFG.h"):
            path = self.install / relative
            with self.subTest(path=relative):
                original = path.read_bytes()
                path.unlink()
                with self.assertRaisesRegex(RuntimeError, f"Missing.*{path.name}"):
                    project.deploy_native(self.install)
                path.write_bytes(original)
        self.assertEqual(list(self.stage.iterdir()), [previous])
        self.assertEqual(previous.read_bytes(), b"existing")

    def test_allowlist_replaces_stale_stage_and_does_not_require_expansion_or_music(self):
        unsafe = (
            "dkreign.exe", "ddraw.dll", "dinput.dll", "darkreign-hybrid.dll", "dkupddll.dll",
            "dkreign-re.exe", "launcher/bootstrap.exe", "mods/mod.cfg", "unknown.dll",
            "darkhook.log", "save/old.sav", "dark/addon/mod/Packman.cfg",
            "dark/scenario/MULTI/2bah/DRCDCRK.exe", "dark/scenario/MULTI/2bah/notes.log",
            "dark/scenario/FIXED/Custom/custom.map", "libogg-0.dll", "libvorbis-0.dll", "libvorbisfile-3.dll",
            "MSS32.DLL", "SMACKW32.DLL", "anet2.dll", "wheat2.dll", "winet2.dll", "winets2.dll",
            "wipx2.dll", "wmodem2.dll", "WMPATH2.DLL", "wserial2.dll", "wudplan.dll",
        )
        for name in unsafe[1:]:
            self.put(name, b"must not stage")
        old_shim = self.put("winmm.dll", b"original audio shim")
        self.stage.mkdir(parents=True)
        (self.stage / "stale.dll").touch()
        project.deploy_native(self.install)
        project.validate_native_stage()
        self.assertEqual(old_shim.read_bytes(), b"original audio shim")
        self.assertFalse((self.stage / "winmm.dll").exists())
        for name in (*unsafe, "stale.dll", "dark/deftxtEx", "music"):
            with self.subTest(name=name):
                self.assertFalse((self.stage / name).exists())

        assets = ("music/Track01.ogg", "dark/deftxtEx/Units.txt", "dark/movies/rsintro.smk",
                  "dark/scenario/FIXED/FGX1/FGX1.map")
        for name in assets:
            self.put(name, b"optional target asset")
        self.put("music/other.ogg", b"not a game track")
        legacy_layout = self.put("LAYOUT.CFG", b"installer tool config")
        project.deploy_native(self.install)
        for name in assets:
            self.assertEqual((self.stage / name).read_bytes(), b"optional target asset")
        self.assertFalse((self.stage / "music/other.ogg").exists())
        self.assertFalse((self.stage / legacy_layout.name).exists())
        self.assertEqual(legacy_layout.read_bytes(), b"installer tool config")
        stale = self.stage / "dark/scenario/MULTI/2bah/ddraw.dll"
        stale.touch()
        with self.assertRaisesRegex(RuntimeError, "Unexpected.*ddraw.dll"):
            project.validate_native_stage()

    def test_stages_base_default_scenario_without_launcher_overrides(self):
        relative = Path("scenario/MULTI/Default")
        scenario = Path("dark") / relative
        names = ("Default.map", "Default.scn", "tactics.mm")
        for name in names:
            self.put(scenario / name, b"base data")
            self.put(Path("mods/patch_1_8_2") / relative / name, b"launcher override")
        self.put(scenario / "tactics.PCX", b"base preview")

        project.deploy_native(self.install)
        project.validate_native_stage()
        self.assertEqual({path.name for path in (self.stage / scenario).iterdir()},
                         {*names, "tactics.PCX"})
        for name in names:
            with self.subTest(name=name):
                self.assertEqual((self.stage / scenario / name).read_bytes(), b"base data")
        self.assertEqual((self.stage / scenario / "tactics.PCX").read_bytes(), b"base preview")
        self.assertEqual((self.stage / "TACTICS.CFG").read_bytes(), b"TACTICS.CFG")
        self.assertFalse((self.stage / "mods").exists())

    def test_native_configuration_maps_no_research_assets_or_build_directory(self):
        config = ET.fromstring(sandbox.configuration(self.root, "native"))
        mappings = {folder.findtext("SandboxFolder"): folder
                    for folder in config.findall("MappedFolders/MappedFolder")}
        self.assertNotIn(r"C:\DarkReignRE\Source\Game", mappings)
        for guest, local in (("FutureOfWar", "runtime/future-of-war"),
                             ("Bin", "artifacts/sandbox/current/native-bin")):
            mapping = mappings[rf"C:\DarkReignRE\Source\{guest}"]
            self.assertEqual(Path(mapping.findtext("HostFolder")), (self.root / local).resolve())
            self.assertEqual(mapping.findtext("ReadOnly"), "true")

    def test_prepare_native_stages_only_native_binary_without_research_runtime(self):
        project.deploy_native(self.install)
        release = self.root / "artifacts/build/Release"
        release.mkdir(parents=True)
        (release / project.NATIVE_EXE).write_bytes(b"native")
        (release / "darkreign-launcher.exe").write_bytes(b"legacy launcher")
        current = self.root / "artifacts/sandbox/current"
        with mock.patch.multiple(
            sandbox, ROOT=self.root, CURRENT=current, EXCHANGE=current / "exchange",
            CONFIG=current / "DarkReignRE.wsb", NATIVE_BIN=current / "native-bin"
        ), mock.patch.object(sandbox, "sandbox_environments", return_value=[]), \
             mock.patch.object(sandbox, "wsb_command") as wsb:
            sandbox.prepare("native")
            self.assertEqual(sandbox.read_json(sandbox.EXCHANGE / "session.json")["mode"], "native")
            self.assertEqual(sandbox.CONFIG.read_text(encoding="utf-8"), sandbox.configuration(self.root, "native"))
            self.assertEqual([path.name for path in sandbox.NATIVE_BIN.iterdir()], [project.NATIVE_EXE])
            self.assertEqual((sandbox.NATIVE_BIN / project.NATIVE_EXE).read_bytes(), b"native")
            wsb.assert_not_called()

    def test_guest_root_allowlist_matches_host(self):
        helper = (project.ROOT / "tools/guest-native-stage.ps1").read_text(encoding="utf-8")
        allowlist = helper.split("foreach ($file in @(", 1)[1].split(")) {", 1)[0]
        self.assertSetEqual(set(allowlist.split("'")[1::2]), set(project.NATIVE_ROOT_FILES))


if __name__ == "__main__":
    unittest.main()
