import json
import os
from pathlib import Path
import stat
import struct
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile
from zlib import compress, crc32

from ports.portmaster.package import assemble


def fixture_png(width=640, height=480):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", crc32(kind + data))

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)) +
            chunk(b"IDAT", compress(bytes((width + 1) * height))) + chunk(b"IEND", b""))


class AssembleTest(unittest.TestCase):
    def setUp(self):
        artifacts = assemble.ROOT / "artifacts" / "portmaster"
        artifacts.mkdir(parents=True, exist_ok=True)
        directory = Path(self.enterContext(tempfile.TemporaryDirectory(dir=artifacts)))
        self.inputs = directory / "inputs"
        self.output = directory / "darkreign.zip"
        (self.inputs / "libs.aarch64").mkdir(parents=True)
        for name in (assemble.GAME, assemble.OMNI, assemble.SMACKER, assemble.ANET):
            (self.inputs / name).write_bytes(b"fixture of " + name.encode())
        (self.inputs / "screenshot.png").write_bytes(fixture_png())
        self.elf = {
            assemble.GAME: ({assemble.SDL, assemble.MIXER, "libsmacker.so.1", "libanet.so.1"}, None, (2, 34)),
            assemble.OMNI: ({assemble.SDL, "libm.so.6"}, "libomni_osk.so", (2, 35)),
            assemble.SMACKER: ({"libc.so.6"}, "libsmacker.so.1", (2, 17)),
            assemble.ANET: ({"libc.so.6"}, "libanet.so.1", (2, 17)),
        }
        self.enterContext(patch.object(assemble, "elf_info", side_effect=lambda _, name: self.elf[name]))

    def test_layouts_permissions_and_glibc(self):
        for layout, prefix in (("testing", "darkreign/"), ("pr", "")):
            with self.subTest(layout=layout):
                assemble.make_package(self.inputs, self.output, layout)
                with ZipFile(self.output) as zipped:
                    port = json.loads(zipped.read(prefix + "port.json"))
                    self.assertEqual(port["attr"]["min_glibc"], "2.35")
                    patches = prefix + "patches/"
                    self.assertEqual(
                        {name.removeprefix(patches) for name in zipped.namelist() if name.startswith(patches)},
                        {"libsmacker-bounded-records.patch", "build-omniosk.bash"},
                    )
                    for name in assemble.LICENSES:
                        self.assertTrue(zipped.read("darkreign/" + name))
                    self.assertIn("darkreign/libs.aarch64/libsmacker.so.1", zipped.namelist())
                    self.assertIn("darkreign/libs.aarch64/libanet.so.1", zipped.namelist())
                    self.assertNotIn("darkreign/" + assemble.ANET, zipped.namelist())
                    self.assertTrue(zipped.read("darkreign/licenses/LICENSE-ANet.txt"))
                    self.assertIn("darkreign/libs.aarch64/libomni_osk.so", zipped.namelist())
                    for name in (assemble.LAUNCHER, "darkreign/" + assemble.GAME):
                        self.assertEqual(stat.S_IMODE(zipped.getinfo(name).external_attr >> 16), 0o755)
                    for member in zipped.infolist():
                        self.assertFalse(stat.S_ISLNK(member.external_attr >> 16))
                    if layout == "testing":
                        self.assertEqual({name.split("/")[0] for name in zipped.namelist()},
                                         {"darkreign", assemble.LAUNCHER})
                        self.assertIn(b"| Select + Start |", zipped.read(prefix + "testing_thread.txt"))

    def test_forbidden_library_rejected(self):
        self.elf[assemble.OMNI][0].add("libGLESv2.so.2")
        with self.assertRaisesRegex(ValueError, "forbidden DT_NEEDED: libGLESv2.so.2"):
            assemble.make_package(self.inputs, self.output, "testing")
        self.assertFalse(self.output.exists())

    def test_metadata_uses_reconstruction_version(self):
        project_file = assemble.ROOT / "CMakeLists.txt"
        read_file = assemble.read_file

        def read_with_test_version(path, *args):
            if path == project_file:
                return b"project(DarkReign VERSION 9.8.7 LANGUAGES C CXX)\n"
            return read_file(path, *args)

        with patch.object(assemble, "read_file", side_effect=read_with_test_version):
            for layout, prefix in (("testing", "darkreign/"), ("pr", "")):
                with self.subTest(layout=layout):
                    assemble.make_package(self.inputs, self.output, layout)
                    with ZipFile(self.output) as zipped:
                        port = json.loads(zipped.read(prefix + "port.json"))
                        self.assertTrue(port["attr"]["desc"].startswith("Compatible with Dark Reign Reconstruction v9.8.7."))
                        readme = zipped.read(prefix + "README.md").decode()
                        self.assertIn("Compatible with [Dark Reign Reconstruction](https://github.com/DragDay7/DarkReign) v9.8.7.",
                                      readme.split("## Install", 1)[0])

    def test_anet_linkage_required(self):
        self.elf[assemble.GAME][0].remove("libanet.so.1")
        with self.assertRaisesRegex(ValueError, r"missing DT_NEEDED: libanet\.so\.1"):
            assemble.make_package(self.inputs, self.output, "testing")

    def test_anet_soname_and_dependencies_checked(self):
        self.elf[assemble.ANET] = ({"libc.so.6"}, None, (2, 17))
        with self.assertRaisesRegex(ValueError, "unexpected SONAME"):
            assemble.make_package(self.inputs, self.output, "testing")
        self.elf[assemble.ANET] = ({assemble.SDL}, "libanet.so.1", (2, 17))
        with self.assertRaisesRegex(ValueError, "forbidden DT_NEEDED"):
            assemble.make_package(self.inputs, self.output, "testing")

    def test_linked_inputs_rejected(self):
        link = self.inputs / "libs.aarch64"
        target = self.inputs.parent / "real-libs"
        link.rename(target)
        if os.name == "nt":
            # Junctions exercise the same rejection on Windows without elevated privileges.
            subprocess.run(["cmd.exe", "/c", "mklink", "/J", str(link), str(target)],
                           check=True, capture_output=True, timeout=5)
        else:
            link.symlink_to(target, target_is_directory=True)
        with self.assertRaisesRegex(ValueError, "Not a plain"):
            assemble.make_package(self.inputs, self.output, "testing")

    def test_nonempty_data_directory_rejected(self):
        (self.inputs / "save").mkdir()
        (self.inputs / "save" / "save-file").touch()
        with self.assertRaisesRegex(ValueError, "must be empty"):
            assemble.make_package(self.inputs, self.output, "testing")

    def test_gog_assets_rejected(self):
        retail = self.inputs / "gamedata"
        retail.mkdir()
        (retail / "dkreign.exe").write_bytes(b"fixture only")
        with self.assertRaisesRegex(ValueError, "Unexpected package input"):
            assemble.make_package(self.inputs, self.output, "testing")
        self.assertFalse(self.output.exists())

    def test_wrong_png_dimensions_rejected(self):
        (self.inputs / "screenshot.png").write_bytes(fixture_png(width=720, height=720))
        with self.assertRaisesRegex(ValueError, "640x480"):
            assemble.make_package(self.inputs, self.output, "testing")
