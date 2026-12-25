import unittest

from tools import generate_mp_tables as mp


class TableInventoryTests(unittest.TestCase):
    @staticmethod
    def header(rows, strings):
        return ("namespace dk::original_data {\n" + "\n".join(rows) + "\n// Named strings extracted\n"
                + "\n".join(strings) + "\n} // namespace dk::original_data\n")

    def test_actual_inventory_is_complete_and_stable(self):
        declared = {f"str_{va:08X}" for va in mp.spec.declared_strings()}
        tables, strings = mp.inventory(mp.spec.HEADER.read_text(encoding="utf-8"), mp.expected_names(), declared)
        self.assertEqual(tables, sorted(mp.expected_names()))
        self.assertEqual(strings, sorted(declared))
        emitted = mp.emit(tables, strings)
        self.assertEqual(emitted.count("MP_TABLE("), len(tables))
        self.assertEqual(emitted.count("MP_STRING("), len(strings))
        self.assertEqual(emitted.count("MP_BEGIN_STRINGS("), (len(strings) + 127) // 128)
        self.assertEqual(emitted.count("MP_BEGIN_STRINGS("), emitted.count("MP_END_STRINGS("))
        self.assertNotIn(str(mp.ROOT), emitted)

    def test_c_and_nested_standard_arrays_sorted_by_identifier(self):
        header = self.header(
            ["extern const PATH_POINT z[9][4];", "extern const std::array<std::array<char, 0x30>, 2> a;"],
            ["extern const char str_00000008[];", "extern const char str_00000001[];"])
        self.assertEqual(mp.inventory(header, ["z", "a"], {"str_00000008", "str_00000001"}),
                         (["a", "z"], ["str_00000001", "str_00000008"]))

    def test_omissions_extras_duplicates_and_unsupported_types_fail_closed(self):
        a = "extern const float a;"
        s = "extern const char str_00000008[];"
        strings = {"str_00000008"}
        cases = (
            ([a], [s], ["a", "b"], strings),
            ([a], [s], [], strings),
            ([a, a], [s], ["a"], strings),
            ([a], [s, s], ["a"], strings),
            ([a], [s], ["a", "a"], strings),
            ([a], [], ["a"], strings),
            ([a], [s], ["a"], set()),
            (["extern const void* a;"], [s], ["a"], strings),
            (["extern const std::array<int, 0x0> a;"], [s], ["a"], strings),
            (["extern const PATH_POINT a[wrong];"], [s], ["a"], strings),
            ([a], ["extern const char str_00000008[8];"], ["a"], strings),
        )
        for rows, names, expected, named in cases:
            with self.subTest(rows=rows, names=names, expected=expected), self.assertRaises(ValueError):
                mp.inventory(self.header(rows, names), expected, named)


if __name__ == "__main__":
    unittest.main()
