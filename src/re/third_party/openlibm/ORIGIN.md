# OpenLibm binary64 subset

Adapted from [JuliaMath/openlibm v0.8.5](https://github.com/JuliaMath/openlibm/tree/db24332879c320606c37f77fea165e6ecb49153c),
commit `db24332879c320606c37f77fea165e6ecb49153c`. SHA-256 values refer to the
original Git blob contents, without checkout newline conversion.

| Upstream path | SHA-256 |
|---|---|
| `LICENSE.md` | `b1843fbf5b03f519a5f0a44fce751bdd1022ae7148614923f9d6293e17a18b17` |
| `src/e_atan2.c` | `56780ad4087137c9e745b12fe9fd1b87bc36b8c85ea8d40b0c7fec316491ed52` |
| `src/s_atan.c` | `2e987a843fa83c0a3d96dbca9a041a917b4c50449bdb3605142bca1697ff9075` |
| `src/s_sin.c` | `c6a867fea444a062615ea521c6f307531baf35d03b039615cb7fcdaf3775e6ee` |
| `src/s_cos.c` | `e3e86b502f3629cd6cb14f83585266b43e2595646ad62fbbbebd0a349c34458c` |
| `src/k_sin.c` | `1c9ab096c98e3f589aeb7a14619fb82e4b63e82f6ee9be8349af8c96de2a3e7a` |
| `src/k_cos.c` | `3d7fce5fa51a8469bf69ff3757109986872f889b73efecd2a9787f0584797cb3` |
| `src/e_rem_pio2.c` | `70218a9f96dde3f3045521600330d9c46040212c617a1bfd539cc1e766e6660b` |
| `src/k_rem_pio2.c` | `ade789bf2edce95bcbe7582caf9978c4b0759891c1f5e4fca9278bd4715de2a8` |
| `src/e_pow.c` | `13c580f60a6e2f48ef36ff1e9c46cdd394c9cd9c0fceb18f2526404fcb949ec7` |

`sim_math.cpp` combines only these kernels, with isolated C++20 functions
and named constant groups. It replaces word macros with binary64 `bit_cast`
and unsigned masks, keeps the portable medium reduction and precision-1
large reduction, retains the binary64 prefix of the 2/π table, uses explicit
binary64 stores for upstream strict assignments, and canonicalizes returned
NaNs. It exposes no libc symbols or long-double stand-ins. The only host math
primitives are `sqrt`, `fabs`, `floor`, and `scalbn`.

The selected source files contain Sun's permissive FDLIBM notices
reproduced in `sim_math.cpp`. The full upstream [license](LICENSE.md) is
included for attribution; no OpenLibm tests, assembly code or other library
sources are included.
