"""Release packaging tests without a compiler or installed game."""

import contextlib
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import project


class NativePackageTests(unittest.TestCase):
    def test_manifest_rebuild_and_refusal(self):
        project.ARTIFACTS.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=project.ARTIFACTS) as directory:
            root = Path(directory)
            output = root / "dist/darkreign"
            binary = root / "dkreign-re.exe"
            binary.write_bytes(b"native package fixture")
            with patch.multiple(project, ARTIFACTS=root, DIST=output), contextlib.redirect_stdout(io.StringIO()):
                project.package_release(binary)
                manifest = (output / "SHA256SUMS.txt").read_text(encoding="ascii")
                project.package_release(binary)
                self.assertEqual((output / "SHA256SUMS.txt").read_text(encoding="ascii"), manifest)
                self.assertEqual({file.name for file in output.iterdir()},
                                 {"README-RUN.txt", "SHA256SUMS.txt", "dkreign-re.exe"})
                readme = (output / "README-RUN.txt").read_text(encoding="utf-8")
                self.assertIn("Dark Reign Reconstruction", readme)
                self.assertIn("GOG v1.4", readme)
                self.assertEqual(project.sha256(binary), project.sha256(output / binary.name))
                for line in manifest.splitlines():
                    digest, name = line.split("  ")
                    self.assertEqual(project.sha256(output / name), digest)
                foreign = output / "keep.txt"
                foreign.write_text("keep", encoding="ascii")
                with self.assertRaisesRegex(RuntimeError, "Unexpected package entry"):
                    project.package_release(binary)
                self.assertEqual(foreign.read_text(encoding="ascii"), "keep")
                self.assertEqual((output / "SHA256SUMS.txt").read_text(encoding="ascii"), manifest)

    def test_replaces_only_manifested_previous_executable(self):
        project.ARTIFACTS.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=project.ARTIFACTS) as directory:
            root = Path(directory)
            output = root / "dist/darkreign"
            output.mkdir(parents=True)
            binary = root / "dkreign-re.exe"
            binary.write_bytes(b"SDL package fixture")
            previous = output / "darkreign.exe"
            previous.write_bytes(b"old package fixture")
            with patch.multiple(project, ARTIFACTS=root, DIST=output), contextlib.redirect_stdout(io.StringIO()):
                with self.assertRaisesRegex(RuntimeError, "Unexpected package entry"):
                    project.package_release(binary)
                self.assertEqual(previous.read_bytes(), b"old package fixture")
                (output / "SHA256SUMS.txt").write_text(
                    f"{project.sha256(previous)}  {previous.name}\n", encoding="ascii")
                project.package_release(binary)
                self.assertFalse(previous.exists())
                self.assertEqual((output / binary.name).read_bytes(), binary.read_bytes())


if __name__ == "__main__":
    unittest.main()
