std::fill_n(flags, 0x118, std::uint8_t{});
for (int i = 0; i < 0x118; i += 0xE) flags[i] = 1;
for (const int i : {0x1D, 0x39, 0xE1, 0xEF, 0x49, 0x4A, 0x57, 0x58, 0x65, 0x66,
                    7, 0x15, 0x14, 0x23, 0x31, 0x30, 0x3F}) flags[i] = 1;
for (int i = 2; i <= 5; ++i) {
    flags[0x38 + i] = 1;
    flags[0xE0 + i] = 1;
}
for (int i = 0x4C; i <= 0x84; i += 0xE) {
    flags[i] = 1;
    flags[i + 1] = 1;
}
for (int i = 0xE6; i <= 0x110; i += 0xE) {
    flags[i] = 1;
    flags[i + 1] = 1;
}
for (int i = 0x1C; i <= 0x54; i += 0xE) std::fill_n(flags + i + 8, 4, std::uint8_t{1});
for (int i = 8; i <= 11; ++i) {
    flags[0xE0 + i] = 1;
    flags[0xEE + i] = 1;
}
