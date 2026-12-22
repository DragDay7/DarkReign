#include "core/sim_math.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

namespace dk::sim_math {
namespace {

static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

constexpr double Bits(std::uint64_t value) noexcept { return std::bit_cast<double>(value); }
constexpr std::uint64_t Word(double value) noexcept { return std::bit_cast<std::uint64_t>(value); }
constexpr std::uint32_t High(double x) noexcept { return static_cast<std::uint32_t>(Word(x) >> 32); }
constexpr std::uint32_t Low(double x) noexcept { return static_cast<std::uint32_t>(Word(x)); }
constexpr double Join(std::uint32_t high, std::uint32_t low) noexcept {
    return Bits((std::uint64_t{high} << 32) | low);
}
constexpr bool Negative(double x) noexcept { return (High(x) >> 31) != 0; }
constexpr std::uint32_t Magnitude(double x) noexcept { return High(x) & 0x7fffffffu; }
constexpr bool NaN(double x) noexcept { return (Word(x) & 0x7fffffffffffffffull) > 0x7ff0000000000000ull; }
constexpr double Quiet(double x) noexcept { return NaN(x) ? Bits(0x7ff8000000000000ull) : x; }

double Store(double x) noexcept {
    const volatile double rounded = x;
    return rounded;
}

/*
 * s_atan.c, s_sin.c, s_cos.c
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 */
namespace atan_kernel {

constexpr double hi[] = {Bits(0x3fddac670561bb4full), Bits(0x3fe921fb54442d18ull),
                         Bits(0x3fef730bd281f69bull), Bits(0x3ff921fb54442d18ull)};
constexpr double lo[] = {Bits(0x3c7a2b7f222f65e2ull), Bits(0x3c81a62633145c07ull),
                         Bits(0x3c7007887af0cbbdull), Bits(0x3c91a62633145c07ull)};
constexpr double a[] = {
    Bits(0x3fd555555555550dull), Bits(0xbfc999999998ebc4ull), Bits(0x3fc24924920083ffull),
    Bits(0xbfbc71c6fe231671ull), Bits(0x3fb745cdc54c206eull), Bits(0xbfb3b0f2af749a6dull),
    Bits(0x3fb10d66a0d03d51ull), Bits(0xbfadde2d52defd9aull), Bits(0x3fa97b4b24760debull),
    Bits(0xbfa2b4442c6a6c2full), Bits(0x3f90ad3ae322da11ull),
};

double Eval(double x) noexcept {
    const auto ix = Magnitude(x);
    const bool negative = Negative(x);
    if (ix >= 0x44100000u) {
        if (NaN(x)) return x + x;
        const volatile double tail = lo[3];
        return negative ? -hi[3] - tail : hi[3] + tail;
    }
    int interval = -1;
    if (ix < 0x3fdc0000u) {
        if (ix < 0x3e400000u && 1.0e300 + x > 1.0) return x;
    } else {
        x = std::fabs(x);
        if (ix < 0x3ff30000u) {
            if (ix < 0x3fe60000u) {
                interval = 0;
                x = (2.0 * x - 1.0) / (2.0 + x);
            } else {
                interval = 1;
                x = (x - 1.0) / (x + 1.0);
            }
        } else if (ix < 0x40038000u) {
            interval = 2;
            x = (x - 1.5) / (1.0 + 1.5 * x);
        } else {
            interval = 3;
            x = -1.0 / x;
        }
    }
    const double z = x * x;
    const double w = z * z;
    const double s1 = z * (a[0] + w * (a[2] + w * (a[4] + w * (a[6] + w * (a[8] + w * a[10])))));
    const double s2 = w * (a[1] + w * (a[3] + w * (a[5] + w * (a[7] + w * a[9]))));
    if (interval < 0) return x - x * (s1 + s2);
    const double result = hi[interval] - ((x * (s1 + s2) - lo[interval]) - x);
    return negative ? -result : result;
}

} // namespace atan_kernel

/*
 * e_atan2.c, k_sin.c, k_cos.c, e_rem_pio2.c, k_rem_pio2.c
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunSoft, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 *
 * e_rem_pio2.c optimized by Bruce D. Evans.
 */
namespace atan2_kernel {

constexpr double quarter = Bits(0x3fe921fb54442d18ull);
constexpr double half = Bits(0x3ff921fb54442d18ull);
constexpr double pi = Bits(0x400921fb54442d18ull);
const volatile double tiny = 1.0e-300;
const volatile double pi_lo = Bits(0x3ca1a62633145c07ull);

double Eval(double y, double x) noexcept {
    const auto ix = Magnitude(x), iy = Magnitude(y), lx = Low(x), ly = Low(y);
    if (NaN(x) || NaN(y)) return x + y;
    if (High(x) == 0x3ff00000u && !lx) return Atan(y);
    const bool negative_y = Negative(y), negative_x = Negative(x);
    unsigned quadrant = (negative_x ? 2u : 0u) | (negative_y ? 1u : 0u);
    if (!(iy | ly)) return !negative_x ? y : negative_y ? -pi - tiny : pi + tiny;
    if (!(ix | lx)) return negative_y ? -half - tiny : half + tiny;
    if (ix == 0x7ff00000u) {
        if (iy == 0x7ff00000u) {
            switch (quadrant) {
            case 0: return quarter + tiny;
            case 1: return -quarter - tiny;
            case 2: return 3.0 * quarter + tiny;
            default: return -3.0 * quarter - tiny;
            }
        }
        if (!negative_x) return negative_y ? -0.0 : 0.0;
        return negative_y ? -pi - tiny : pi + tiny;
    }
    if (iy == 0x7ff00000u) return negative_y ? -half - tiny : half + tiny;

    const int k = (static_cast<int>(iy) - static_cast<int>(ix)) >> 20;
    double z;
    if (k > 60) {
        z = half + 0.5 * pi_lo;
        quadrant &= 1u;
    } else if (negative_x && k < -60) {
        z = 0.0;
    } else {
        z = Atan(std::fabs(y / x));
    }
    switch (quadrant) {
    case 0: return z;
    case 1: return -z;
    case 2: return pi - (z - pi_lo);
    default: return (z - pi_lo) - pi;
    }
}

} // namespace atan2_kernel

namespace sin_kernel {

constexpr double s1 = Bits(0xbfc5555555555549ull), s2 = Bits(0x3f8111111110f8a6ull);
constexpr double s3 = Bits(0xbf2a01a019c161d5ull), s4 = Bits(0x3ec71de357b1fe7dull);
constexpr double s5 = Bits(0xbe5ae5e68a2b9cebull), s6 = Bits(0x3de5d93a5acfd57cull);

double Eval(double x, double y, bool tail) noexcept {
    const double z = x * x;
    const double w = z * z;
    const double r = s2 + z * (s3 + z * s4) + z * w * (s5 + z * s6);
    const double v = z * x;
    if (!tail) return x + v * (s1 + z * r);
    return x - ((z * (0.5 * y - v * r) - y) - v * s1);
}

} // namespace sin_kernel

namespace cos_kernel {

constexpr double c1 = Bits(0x3fa555555555554cull), c2 = Bits(0xbf56c16c16c15177ull);
constexpr double c3 = Bits(0x3efa01a019cb1590ull), c4 = Bits(0xbe927e4f809c52adull);
constexpr double c5 = Bits(0x3e21ee9ebdb4b1c4ull), c6 = Bits(0xbda8fae9be8838d4ull);

double Eval(double x, double y) noexcept {
    const double z = x * x;
    const double w = z * z;
    const double r = z * (c1 + z * (c2 + z * c3)) + w * w * (c4 + z * (c5 + z * c6));
    const double hz = 0.5 * z;
    const double rounded = 1.0 - hz;
    return rounded + (((1.0 - rounded) - hz) + (z * r - x * y));
}

} // namespace cos_kernel

namespace large_reduction {

// Binary64 prefix of the 24-bit chunks of 2/pi from k_rem_pio2.c.
constexpr std::int32_t inverse[] = {
    0xA2F983, 0x6E4E44, 0x1529FC, 0x2757D1, 0xF534DD, 0xC0DB62,
    0x95993C, 0x439041, 0xFE5163, 0xABDEBB, 0xC561B7, 0x246E3A,
    0x424DD2, 0xE00649, 0x2EEA09, 0xD1921C, 0xFE1DEB, 0x1CB129,
    0xA73EE8, 0x8235F5, 0x2EBB44, 0x84E99C, 0x7026B4, 0x5F7E41,
    0x3991D6, 0x398353, 0x39F49C, 0x845F8B, 0xBDF928, 0x3B1FF8,
    0x97FFDE, 0x05980F, 0xEF2F11, 0x8B5A0A, 0x6D1F6D, 0x367ECF,
    0x27CB09, 0xB74F46, 0x3F669E, 0x5FEA2D, 0x7527BA, 0xC7EBE5,
    0xF17B3D, 0x0739F7, 0x8A5292, 0xEA6BFB, 0x5FB11F, 0x8D5D08,
    0x560330, 0x46FC7B, 0x6BABF0, 0xCFBC20, 0x9AF436, 0x1DA9E3,
    0x91615E, 0xE61B08, 0x659985, 0x5F14A0, 0x68408D, 0xFFD880,
    0x4D7327, 0x310606, 0x1556CA, 0x73A8C9, 0x60E27B, 0xC08C6B,
};
constexpr double split[] = {
    Bits(0x3ff921fb40000000ull), Bits(0x3e74442d00000000ull), Bits(0x3cf8469880000000ull),
    Bits(0x3b78cc5160000000ull), Bits(0x39f01b8380000000ull),
};

int Reduce(const double* x, double* y, int e0, int nx) noexcept {
    constexpr int jk = 4; // init_jk[1]: binary64, returning two remainder terms.
    constexpr double two24 = 0x1p24, twon24 = 0x1p-24;
    const int jx = nx - 1;
    const int jv = (e0 - 3) / 24 < 0 ? 0 : (e0 - 3) / 24;
    int q0 = e0 - 24 * (jv + 1);
    std::uint32_t iq[20]{};
    double f[20]{}, q[20]{}, fq[20]{};
    for (int i = 0, j = jv - jx; i <= jx + jk; ++i, ++j)
        f[i] = j < 0 ? 0.0 : static_cast<double>(inverse[j]);
    for (int i = 0; i <= jk; ++i)
        for (int j = 0; j <= jx; ++j) q[i] += x[j] * f[jx + i - j];

    int jz = jk, n, ih;
    double z;
    for (;;) {
        z = q[jz];
        for (int i = 0, j = jz; j > 0; ++i, --j) {
            const auto carry = static_cast<std::int32_t>(twon24 * z);
            iq[i] = static_cast<std::uint32_t>(z - two24 * carry);
            z = q[j - 1] + carry;
        }
        z = std::scalbn(z, q0);
        z -= 8.0 * std::floor(z * 0.125);
        n = static_cast<int>(z);
        z -= n;
        ih = 0;
        if (q0 > 0) {
            const auto over = iq[jz - 1] >> (24 - q0);
            n += static_cast<int>(over);
            iq[jz - 1] -= over << (24 - q0);
            ih = static_cast<int>(iq[jz - 1] >> (23 - q0));
        } else if (q0 == 0) {
            ih = static_cast<int>(iq[jz - 1] >> 23);
        } else if (z >= 0.5) {
            ih = 2;
        }
        if (ih > 0) {
            ++n;
            bool carry = false;
            for (int i = 0; i < jz; ++i) {
                if (carry) iq[i] = 0xffffffu - iq[i];
                else if (iq[i]) {
                    carry = true;
                    iq[i] = 0x1000000u - iq[i];
                }
            }
            if (q0 == 1) iq[jz - 1] &= 0x7fffffu;
            if (q0 == 2) iq[jz - 1] &= 0x3fffffu;
            if (ih == 2) {
                z = 1.0 - z;
                if (carry) z -= std::scalbn(1.0, q0);
            }
        }
        if (z != 0.0) break;
        std::uint32_t nonzero = 0;
        for (int i = jz - 1; i >= jk; --i) nonzero |= iq[i];
        if (nonzero) break;
        int extra = 1;
        while (iq[jk - extra] == 0) ++extra;
        for (int i = jz + 1; i <= jz + extra; ++i) {
            f[jx + i] = inverse[jv + i];
            double sum = 0.0;
            for (int j = 0; j <= jx; ++j) sum += x[j] * f[jx + i - j];
            q[i] = sum;
        }
        jz += extra;
    }
    if (z == 0.0) {
        do { --jz; q0 -= 24; } while (!iq[jz]);
    } else {
        z = std::scalbn(z, -q0);
        if (z >= two24) {
            const auto carry = static_cast<std::uint32_t>(twon24 * z);
            iq[jz] = static_cast<std::uint32_t>(z - two24 * carry);
            q0 += 24;
            iq[++jz] = carry;
        } else {
            iq[jz] = static_cast<std::uint32_t>(z);
        }
    }
    double scale = std::scalbn(1.0, q0);
    for (int i = jz; i >= 0; --i) {
        q[i] = scale * static_cast<double>(iq[i]);
        scale *= twon24;
    }
    for (int i = jz; i >= 0; --i) {
        double sum = 0.0;
        for (int k = 0; k <= jk && k <= jz - i; ++k) sum += split[k] * q[i + k];
        fq[jz - i] = sum;
    }
    double sum = 0.0;
    for (int i = jz; i >= 0; --i) sum += fq[i];
    sum = Store(sum);
    y[0] = ih == 0 ? sum : -sum;
    sum = fq[0] - sum;
    for (int i = 1; i <= jz; ++i) sum += fq[i];
    y[1] = ih == 0 ? sum : -sum;
    return n & 7;
}

} // namespace large_reduction

namespace reduction {

constexpr double inv = Bits(0x3fe45f306dc9c883ull);
constexpr double pio2_1 = Bits(0x3ff921fb54400000ull), pio2_1t = Bits(0x3dd0b4611a626331ull);
constexpr double pio2_2 = Bits(0x3dd0b4611a600000ull), pio2_2t = Bits(0x3ba3198a2e037073ull);
constexpr double pio2_3 = Bits(0x3ba3198a2e000000ull), pio2_3t = Bits(0x397b839a252049c1ull);

int Medium(double x, double* y, std::uint32_t ix) noexcept {
    const double fn = Store(x * inv + 0x1.8p52) - 0x1.8p52;
    const int n = static_cast<int>(fn);
    double r = x - fn * pio2_1;
    double w = fn * pio2_1t;
    const auto exponent = static_cast<int>(ix >> 20);
    const auto loss = [exponent](double value) { return exponent - static_cast<int>(Magnitude(value) >> 20); };
    y[0] = r - w;
    if (loss(y[0]) > 16) {
        double t = r;
        w = fn * pio2_2;
        r = t - w;
        w = fn * pio2_2t - ((t - r) - w);
        y[0] = r - w;
        if (loss(y[0]) > 49) {
            t = r;
            w = fn * pio2_3;
            r = t - w;
            w = fn * pio2_3t - ((t - r) - w);
            y[0] = r - w;
        }
    }
    y[1] = (r - y[0]) - w;
    return n;
}

int Reduce(double x, double* y) noexcept {
    const auto ix = Magnitude(x);
    const bool negative = Negative(x);
    if (ix <= 0x401c463bu) {
        int n;
        if (ix <= 0x400f6a7au) {
            if ((ix & 0xfffffu) == 0x921fbu) return Medium(x, y, ix);
            n = ix <= 0x4002d97cu ? 1 : 2;
        } else if (ix <= 0x4015fdbcu) {
            if (ix == 0x4012d97cu) return Medium(x, y, ix);
            n = 3;
        } else {
            if (ix == 0x401921fbu) return Medium(x, y, ix);
            n = 4;
        }
        const double head = n * pio2_1, tail = n * pio2_1t;
        const double z = negative ? x + head : x - head;
        y[0] = negative ? z + tail : z - tail;
        y[1] = negative ? (z - y[0]) + tail : (z - y[0]) - tail;
        return negative ? -n : n;
    }
    if (ix < 0x413921fbu) return Medium(x, y, ix);

    const int e0 = static_cast<int>(ix >> 20) - 1046;
    double z = Join(ix - (static_cast<std::uint32_t>(e0) << 20), Low(x));
    double tx[3];
    for (int i = 0; i < 2; ++i) {
        tx[i] = static_cast<std::int32_t>(z);
        z = (z - tx[i]) * 0x1p24;
    }
    tx[2] = z;
    int nx = 3;
    while (tx[nx - 1] == 0.0) --nx;
    const int n = large_reduction::Reduce(tx, y, e0, nx);
    if (negative) {
        y[0] = -y[0];
        y[1] = -y[1];
        return -n;
    }
    return n;
}

} // namespace reduction

/*
 * e_pow.c
 * Copyright (C) 2004 by Sun Microsystems, Inc. All rights reserved.
 *
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 */
namespace pow_kernel {

constexpr double bp[]{1.0, 1.5};
constexpr double dp_h[]{0.0, Bits(0x3fe2b80340000000ull)};
constexpr double dp_l[]{0.0, Bits(0x3e4cfdeb43cfd006ull)};
constexpr double huge = 1.0e300, tiny = 1.0e-300;
constexpr double l1 = Bits(0x3fe3333333333303ull), l2 = Bits(0x3fdb6db6db6fabffull);
constexpr double l3 = Bits(0x3fd55555518f264dull), l4 = Bits(0x3fd17460a91d4101ull);
constexpr double l5 = Bits(0x3fcd864a93c9db65ull), l6 = Bits(0x3fca7e284a454eefull);
constexpr double p1 = Bits(0x3fc555555555553eull), p2 = Bits(0xbf66c16c16bebd93ull);
constexpr double p3 = Bits(0x3f11566aaf25de2cull), p4 = Bits(0xbebbbd41c5d26bf1ull);
constexpr double p5 = Bits(0x3e66376972bea4d0ull);
constexpr double lg2 = Bits(0x3fe62e42fefa39efull), lg2_h = Bits(0x3fe62e4300000000ull);
constexpr double lg2_l = Bits(0xbe205c610ca86c39ull), ovt = 8.0085662595372944372e-17;
constexpr double cp = Bits(0x3feec709dc3a03fdull), cp_h = Bits(0x3feec709e0000000ull);
constexpr double cp_l = Bits(0xbe3e2fe0145b01f5ull);
constexpr double ivln2 = Bits(0x3ff71547652b82feull), ivln2_h = Bits(0x3ff7154760000000ull);
constexpr double ivln2_l = Bits(0x3e54ae0bf85ddf44ull);

double Truncate(double x) noexcept { return Join(High(x), 0); }

// 0 = noninteger, 1 = odd, 2 = even.
int Integral(std::uint32_t iy, std::uint32_t ly) noexcept {
    if (iy >= 0x43400000u) return 2;
    if (iy < 0x3ff00000u) return 0;
    const auto exponent = (iy >> 20) - 0x3ffu;
    if (exponent > 20) {
        const auto shift = 52u - exponent;
        const auto whole = ly >> shift;
        if ((whole << shift) == ly) return 2 - static_cast<int>(whole & 1u);
    } else if (!ly) {
        const auto shift = 20u - exponent;
        const auto whole = iy >> shift;
        if ((whole << shift) == iy) return 2 - static_cast<int>(whole & 1u);
    }
    return 0;
}

double Eval(double x, double y) noexcept {
    auto ix = Magnitude(x);
    const auto iy = Magnitude(y), lx = Low(x), ly = Low(y), hy = High(y);
    const bool neg_x = Negative(x), neg_y = Negative(y);
    if (!(iy | ly) || (High(x) == 0x3ff00000u && !lx)) return 1.0;
    if (NaN(x) || NaN(y)) return (x + 0.0) + (y + 0.0);
    const int integral = neg_x ? Integral(iy, ly) : 0;
    if (!ly) {
        if (iy == 0x7ff00000u) {
            if (ix == 0x3ff00000u && !lx) return 1.0;
            if (ix >= 0x3ff00000u) return neg_y ? 0.0 : y;
            return neg_y ? -y : 0.0;
        }
        if (iy == 0x3ff00000u) return neg_y ? 1.0 / x : x;
        if (hy == 0x40000000u) return x * x;
        if (hy == 0x40080000u) return x * x * x;
        if (hy == 0x40100000u) { const double u = x * x; return u * u; }
        if (hy == 0x3fe00000u && !neg_x) return std::sqrt(x);
    }
    double ax = std::fabs(x);
    if (!lx && (ix == 0x7ff00000u || ix == 0 || ix == 0x3ff00000u)) {
        double z = neg_y ? 1.0 / ax : ax;
        if (neg_x) {
            if (ix == 0x3ff00000u && !integral) z = (z - z) / (z - z);
            else if (integral == 1) z = -z;
        }
        return z;
    }
    if (neg_x && !integral) return (x - x) / (x - x);
    const double sign = neg_x && integral == 1 ? -1.0 : 1.0;

    double log_hi, log_lo;
    if (iy > 0x41e00000u) {
        if (iy > 0x43f00000u) {
            if (ix <= 0x3fefffffu) return neg_y ? huge * huge : tiny * tiny;
            if (ix >= 0x3ff00000u) return neg_y ? tiny * tiny : huge * huge;
        }
        if (ix < 0x3fefffffu) return neg_y ? sign * huge * huge : sign * tiny * tiny;
        if (ix > 0x3ff00000u) return neg_y ? sign * tiny * tiny : sign * huge * huge;
        const double t = ax - 1.0;
        const double w = (t * t) * (0.5 - t * (0.3333333333333333333333 - t * 0.25));
        const double u = ivln2_h * t;
        const double v = t * ivln2_l - w * ivln2;
        log_hi = Truncate(u + v);
        log_lo = v - (log_hi - u);
    } else {
        int exponent = 0;
        if (ix < 0x00100000u) {
            ax *= 0x1p53;
            exponent -= 53;
            ix = High(ax);
        }
        exponent += static_cast<int>(ix >> 20) - 0x3ff;
        const auto j = ix & 0x000fffffu;
        ix = j | 0x3ff00000u;
        unsigned interval = 0;
        if (j > 0x3988eu) {
            if (j < 0xbb67au) interval = 1;
            else {
                ++exponent;
                ix -= 0x00100000u;
            }
        }
        ax = Join(ix, Low(ax));
        const double u0 = ax - bp[interval];
        const double v0 = 1.0 / (ax + bp[interval]);
        const double ss = u0 * v0;
        const double s_h = Truncate(ss);
        double t_h = Join(((ix >> 1) | 0x20000000u) + 0x00080000u + (interval << 18), 0);
        double t_l = ax - (t_h - bp[interval]);
        const double s_l = v0 * ((u0 - s_h * t_h) - s_h * t_l);
        double s2 = ss * ss;
        double r = s2 * s2 * (l1 + s2 * (l2 + s2 * (l3 + s2 * (l4 + s2 * (l5 + s2 * l6)))));
        r += s_l * (s_h + ss);
        s2 = s_h * s_h;
        t_h = Truncate(3.0 + s2 + r);
        t_l = r - ((t_h - 3.0) - s2);
        const double u = s_h * t_h;
        const double v = s_l * t_h + t_l * ss;
        const double p_h = Truncate(u + v);
        const double p_l = v - (p_h - u);
        const double z_h = cp_h * p_h;
        const double z_l = cp_l * p_h + p_l * cp + dp_l[interval];
        const auto t = static_cast<double>(exponent);
        log_hi = Truncate(((z_h + z_l) + dp_h[interval]) + t);
        log_lo = z_l - (((log_hi - t) - dp_h[interval]) - z_h);
    }

    const double y1 = Truncate(y);
    const double p_l = (y - y1) * log_hi + y * log_lo;
    double p_h = y1 * log_hi;
    double z = p_l + p_h;
    const auto j = High(z), i = Magnitude(z);
    if (!Negative(z) && j >= 0x40900000u) {
        if (j != 0x40900000u || Low(z) || p_l + ovt > z - p_h) return sign * huge * huge;
    } else if (i >= 0x4090cc00u) {
        if (j != 0xc090cc00u || Low(z) || p_l <= z - p_h) return sign * tiny * tiny;
    }
    int n = 0;
    if (i > 0x3fe00000u) {
        auto k = static_cast<int>(i >> 20) - 0x3ff;
        const auto rounded = j + (0x00100000u >> (k + 1));
        k = static_cast<int>((rounded & 0x7fffffffu) >> 20) - 0x3ff;
        const double integral_part = Join(rounded & ~(0x000fffffu >> k), 0);
        n = static_cast<int>(((rounded & 0x000fffffu) | 0x00100000u) >> (20 - k));
        if (Negative(z)) n = -n;
        p_h -= integral_part;
    }
    double t = Truncate(p_l + p_h);
    const double u = t * lg2_h;
    const double v = (p_l - (t - p_h)) * lg2 + t * lg2_l;
    z = u + v;
    const double w = v - (z - u);
    t = z * z;
    const double t1 = z - t * (p1 + t * (p2 + t * (p3 + t * (p4 + t * p5))));
    const double r = (z * t1) / (t1 - 2.0) - (w + z * w);
    z = 1.0 - (r - z);
    const int adjusted = static_cast<int>(High(z)) + n * 0x00100000;
    if (adjusted < 0x00100000) z = std::scalbn(z, n);
    else z = Join(static_cast<std::uint32_t>(adjusted), Low(z));
    return sign * z;
}

} // namespace pow_kernel

} // namespace

double Atan(double x) noexcept { return Quiet(atan_kernel::Eval(x)); }
double Atan2(double y, double x) noexcept { return Quiet(atan2_kernel::Eval(y, x)); }
double Pow(double base, double exponent) noexcept { return Quiet(pow_kernel::Eval(base, exponent)); }

double Sin(double x) noexcept {
    const auto ix = Magnitude(x);
    if (ix <= 0x3fe921fbu) {
        if (ix < 0x3e500000u && static_cast<int>(x) == 0) return x;
        return sin_kernel::Eval(x, 0.0, false);
    }
    if (ix >= 0x7ff00000u) return Quiet(x - x);
    double y[2];
    switch (static_cast<unsigned>(reduction::Reduce(x, y)) & 3u) {
    case 0: return sin_kernel::Eval(y[0], y[1], true);
    case 1: return cos_kernel::Eval(y[0], y[1]);
    case 2: return -sin_kernel::Eval(y[0], y[1], true);
    default: return -cos_kernel::Eval(y[0], y[1]);
    }
}

double Cos(double x) noexcept {
    const auto ix = Magnitude(x);
    if (ix <= 0x3fe921fbu) {
        if (ix < 0x3e46a09eu && static_cast<int>(x) == 0) return 1.0;
        return cos_kernel::Eval(x, 0.0);
    }
    if (ix >= 0x7ff00000u) return Quiet(x - x);
    double y[2];
    switch (static_cast<unsigned>(reduction::Reduce(x, y)) & 3u) {
    case 0: return cos_kernel::Eval(y[0], y[1]);
    case 1: return -sin_kernel::Eval(y[0], y[1], true);
    case 2: return -cos_kernel::Eval(y[0], y[1]);
    default: return sin_kernel::Eval(y[0], y[1], true);
    }
}

} // namespace dk::sim_math
