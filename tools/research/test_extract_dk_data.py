"""Focused offline checks for the pinned packed input and bitstream bounds."""

from pathlib import Path
import struct
import tempfile
import unittest

from extract_dk_data import PinnedPeImage, decode_stream


class PackedInputTests(unittest.TestCase):
    def test_wrong_hash(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "dkreign.exe"
            path.write_bytes(b"MZ")
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
                PinnedPeImage(path)

    def test_fill_and_truncation(self):
        stream = struct.pack("<IBBxx", 4, 0, ord("x"))
        self.assertEqual(decode_stream(stream, 0, 4), (b"xxxx", 8))
        with self.assertRaisesRegex(ValueError, "Truncated packed stream"):
            decode_stream(stream[:5], 0, 4)
        with self.assertRaisesRegex(ValueError, "Truncated packed stream padding"):
            decode_stream(stream[:7], 0, 4)

    def test_invalid_tree(self):
        # A one-node root cannot point back to itself.
        stream = struct.pack("<IB", 4, 1) + (256 | (65 << 9)).to_bytes(3, "little")
        with self.assertRaisesRegex(ValueError, "Invalid packed tree"):
            decode_stream(stream, 0, 4)


if __name__ == "__main__":
    unittest.main()
