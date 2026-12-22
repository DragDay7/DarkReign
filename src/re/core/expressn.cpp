#include "core/expressn.h"
#include "core/sim_math.h"
#include "core/dk_globals.h"
#include "core/dk_data.h"
#include "io/parse_it.h"
#include "core/tlog.h"

#include "core/dk_numeric.h"
#include "platform/dk_platform.h"

#include <bit>
#include <cmath>
#include <exception>
#include <limits>
#ifdef _WIN32
#include <windows.h>
#else
#include "platform/dk_platform_posix.h"
#endif

#pragma float_control(precise, on, push)
#pragma float_control(except, on)

namespace dk {

struct ExpressionToken {
    char text_start;
    std::uint8_t opaque[0x4F];
};

namespace {

using Int = std::int32_t;
using Word = std::uint32_t;
using ExpressionLevel = decltype(&equals_not_equals);
static_assert(sizeof(double) == sizeof(std::uint64_t));

struct Input {
    ExpressionContext* context;
    Int last;
    const Int* integers;
    const double* reals;
    const ExpressionToken* tokens;
    const Int* kinds;
    Int* error;
};

struct Value {
    Int integral{};
    Int integer{};
    double real{};
};

using GetReal = double (*)(ExpressionContext*, const char*, Int*);

inline const char*& log_file() noexcept { return ::dk::g_trace_file; }
inline Int& log_line() noexcept { return ::dk::g_trace_line; }


void log_error(const char* file, Int line, const char* message) {
    log_file() = file;
    log_line() = line;
    ::dk::tlog(1, message);
}

void undeclared(const Input& input, const char* token) {
    *input.error = -1;
    log_file() = original_data::str_005C27D8;
    log_line() = 0x319;
    ::dk::tlog(1, original_data::str_005C2800, token);
}

Int wrap(Word value) {
    return std::bit_cast<Int>(value);
}

void advance(Int& index) {
    index = wrap(static_cast<Word>(index) + 1U);
}

double native_pow(double base, double power) {
    const volatile double rounded = sim_math::Pow(base, power);
    return rounded;
}

Int divide(Int numerator, Int denominator) {
    if (denominator == 0 || (numerator == (std::numeric_limits<Int>::min)() && denominator == -1)) {
        // Both cases fault on the native signed IDIV. Do not invoke C++ UB.
#ifdef _WIN32
        RaiseException(EXCEPTION_INT_DIVIDE_BY_ZERO, EXCEPTION_NONCONTINUABLE, 0, nullptr);
#else
        dk_integer_divide_fault();
#endif
        std::terminate();
    }
    return numerator / denominator;
}

unsigned compare(double lhs, double rhs) {
    // Model only the x87 status bits consumed by this module.
    if (lhs < rhs) return 0x01U;
    if (lhs == rhs) return 0x40U;
    if (lhs > rhs) return 0;
    return 0x45U;
}

void real_operation(char op, double& lhs, double rhs) {
    volatile double rounded;
    switch (op) {
    case '+': rounded = rhs + lhs; break;
    case '-': rounded = lhs - rhs; break;
    case '*': rounded = rhs * lhs; break;
    case '/': rounded = lhs / rhs; break;
    default: return;
    }
    lhs = rounded;
}

const char* text(const Input& input, Int index) {
    return reinterpret_cast<const char*>(&input.tokens[index]);
}

template<std::size_t N>
bool matches(const char* text, const char (&literal)[N]) {
    for (std::size_t i = 0; i < N; ++i) {
        if (text[i] != literal[i]) return false;
    }
    return true;
}

Int cast_kind(const char* name) {
    if (matches(name, "int") || matches(name, "char") || matches(name, "long")) return 1;
    if (matches(name, "float") || matches(name, "double")) return 2;
    return 0;
}

double parse(ExpressionLevel level, const Input& input, Int& index, Int* integral, Int* integer) {
    return level(input.context, &index, input.last, input.integers, input.reals, input.tokens,
                 input.kinds, integral, integer, input.error);
}

double publish(const Value& value, Int* integral, Int* integer) {
    *integral = value.integral;
    if (value.integral) {
        *integer = value.integer;
        return static_cast<double>(*integer);
    }
    *integer = ftol_low_word(value.real);
    return value.real;
}

double arithmetic(const Input& input, Int& index, Int* integral, Int* integer,
                  ExpressionLevel lower, char first_op, char second_op) {
    Value left;
    left.real = parse(lower, input, index, &left.integral, &left.integer);
    if (index <= input.last) {
        // Only the first iteration checks the end. Integer operations leave
        // the separate binary64 accumulator untouched, even before promotion.
        for (char op = text(input, index)[0]; op == first_op || op == second_op;
             op = text(input, index)[0]) {
            advance(index);
            Value right;
            right.real = parse(lower, input, index, &right.integral, &right.integer);
            left.integral = left.integral && right.integral;
            if (left.integral) {
                const Word lhs = static_cast<Word>(left.integer);
                const Word rhs = static_cast<Word>(right.integer);
                switch (op) {
                case '+': left.integer = wrap(lhs + rhs); break;
                case '-': left.integer = wrap(lhs - rhs); break;
                case '*': left.integer = wrap(lhs * rhs); break;
                case '/': left.integer = divide(left.integer, right.integer); break;
                }
            } else {
                real_operation(op, left.real, right.real);
            }
        }
    }
    return publish(left, integral, integer);
}

// Both native floating lookups return an x87 value from a binary64 slot.
bool try_real(GetReal target, const Input& input, Int index, Int& status, double& value) {
    value = target(input.context, text(input, index), &status);
    return status != -1;
}

} // namespace

double expression(ExpressionContext* context, Int start, Int last,
                             const Int* integers, const double* reals, const ExpressionToken* tokens,
                             const Int* kinds, Int* integral, Int* integer, Int* error) {
    *error = 0;
    if (last < start) {
        // The original loads [ebp-8] as binary64 after writing only its high
        // dword ([ebp-4], the starting index). Zero the unwritten low dword.
        const auto bits = static_cast<std::uint64_t>(static_cast<Word>(start)) << 32U;
        *error = -1;
        return std::bit_cast<double>(bits);
    }
    // The top-level call spills ST(0) to binary64 before reloading it for return.
    const volatile double result = parse(equals_not_equals,
        {context, last, integers, reals, tokens, kinds, error}, start, integral, integer);
    return result;
}

double equals_not_equals(ExpressionContext* context, Int* index, Int last,
                                    const Int* integers, const double* reals, const ExpressionToken* tokens,
                                    const Int* kinds, Int* integral, Int* integer, Int* error) {
    const Input input{context, last, integers, reals, tokens, kinds, error};
    Value lhs;
    lhs.real = parse(greater_than_less_than, input, *index, &lhs.integral, &lhs.integer);
    if (*index <= last) {
        const auto* token = text(input, *index);
        const char lead = token[0];
        bool equals = false;
        if (lead == '=' || lead == '!') {
            if (text(input, wrap(static_cast<Word>(*index) + 1U))[0] != '=') {
                return publish(lhs, integral, integer);
            }
            equals = lead == '=';
            advance(*index);
        } else if (matches(token, "is")) {
            equals = true;
        } else if (!matches(token, "isnt")) {
            return publish(lhs, integral, integer);
        }
        advance(*index);
        Value rhs;
        rhs.real = parse(greater_than_less_than, input, *index, &rhs.integral, &rhs.integer);
        const bool equal = lhs.integral && rhs.integral
            ? rhs.integer == lhs.integer : (compare(rhs.real, lhs.real) & 0x40U) != 0;
        lhs.integral = 1;
        lhs.integer = equal == equals;
    }
    return publish(lhs, integral, integer);
}

double greater_than_less_than(ExpressionContext* context, Int* index, Int last,
                                         const Int* integers, const double* reals, const ExpressionToken* tokens,
                                         const Int* kinds, Int* integral, Int* integer, Int* error) {
    const Input input{context, last, integers, reals, tokens, kinds, error};
    Value lhs;
    lhs.real = parse(add_or_subtract, input, *index, &lhs.integral, &lhs.integer);
    if (*index <= last) {
        const auto* token = text(input, *index);
        const bool greater = matches(token, ">");
        if (greater || matches(token, "<")) {
            advance(*index);
            const bool inclusive = matches(text(input, *index), "=");
            if (inclusive) advance(*index);
            Value rhs;
            rhs.real = parse(add_or_subtract, input, *index, &rhs.integral, &rhs.integer);
            if (lhs.integral && rhs.integral) {
                if (greater) lhs.integer = inclusive ? rhs.integer <= lhs.integer : rhs.integer < lhs.integer;
                else lhs.integer = inclusive ? rhs.integer >= lhs.integer : rhs.integer > lhs.integer;
            } else {
                // Native fcomp compares right against left and tests C0/C3;
                // in particular, unordered is not handled like C++ comparisons.
                const auto status = compare(rhs.real, lhs.real);
                const auto mask = (greater == inclusive) ? 0x41U : 0x01U;
                lhs.integer = greater == ((status & mask) != 0);
            }
            lhs.integral = 1;
        }
    }
    return publish(lhs, integral, integer);
}

double add_or_subtract(ExpressionContext* context, Int* index, Int last,
                                  const Int* integers, const double* reals, const ExpressionToken* tokens,
                                  const Int* kinds, Int* integral, Int* integer, Int* error) {
    return arithmetic({context, last, integers, reals, tokens, kinds, error}, *index,
                      integral, integer, multiply_or_divide, '+', '-');
}

double multiply_or_divide(ExpressionContext* context, Int* index, Int last,
                                     const Int* integers, const double* reals, const ExpressionToken* tokens,
                                     const Int* kinds, Int* integral, Int* integer, Int* error) {
    return arithmetic({context, last, integers, reals, tokens, kinds, error}, *index,
                      integral, integer, exponent, '*', '/');
}

double exponent(ExpressionContext* context, Int* index, Int last,
                           const Int* integers, const double* reals, const ExpressionToken* tokens,
                           const Int* kinds, Int* integral, Int* integer, Int* error) {
    const Input input{context, last, integers, reals, tokens, kinds, error};
    const bool negative = text(input, *index)[0] == '-';
    if (negative) advance(*index);
    Value value;
    if (text(input, *index)[0] == '(') {
        advance(*index);
        const Int cast = cast_kind(text(input, *index));
        if (cast != 0) {
            advance(*index);
            if (text(input, *index)[0] != ')') {
                log_error(original_data::str_005C2748, 0x29F, original_data::str_005C2770);
                value.real = -1.0;
            } else {
                advance(*index);
                value.real = parse(negation, input, *index, &value.integral, &value.integer);
                value.integral = cast == 1;
                if (value.integral) {
                    value.real = static_cast<double>(ftol_low_word(value.real));
                }
            }
        } else {
            value.real = parse(equals_not_equals, input, *index, &value.integral, &value.integer);
            if (text(input, *index)[0] != ')') {
                log_error(original_data::str_005C2798, 0x2C1, original_data::str_005C27C0);
                value.real = -1.0;
            } else {
                advance(*index);
            }
        }
    } else {
        switch (kinds[*index]) {
        case 3:
            value.integer = ftol_low_word(reals[*index]);
            value.integral = 0;
            value.real = reals[*index];
            advance(*index);
            break;
        case 1:
            value.integral = 1;
            value.integer = integers[*index];
            value.real = static_cast<double>(value.integer);
            advance(*index);
            break;
        case 4: {
            Int status{};
            if (try_real(&::dk::IParse_Get_Runtime_Double, input, *index, status, value.real) ||
                try_real(&::dk::IParse_Get_Runtime_Float, input, *index, status, value.real)) {
                value.integral = 0;
                value.integer = ftol_low_word(value.real);
                advance(*index);
                break;
            }
            value.integer = ::dk::IParse_Get_Runtime_Int(context, text(input, *index), &status);
            if (status == -1) {
                undeclared(input, text(input, *index));
                value.real = -1.0;
            } else {
                value.integral = 1;
                value.real = static_cast<double>(value.integer);
                advance(*index);
            }
            break;
        }
        default:
            advance(*index);
            break;
        }
    }
    if (value.integral) {
        if (negative) value.integer = wrap(0U - static_cast<Word>(value.integer));
        value.real = static_cast<double>(value.integer);
    } else {
        if (negative) value.real = -value.real;
        // This conversion happens before checking for '^', even though the
        // floating return path later converts the real result again.
        value.integer = ftol_low_word(value.real);
    }
    if (text(input, *index)[0] == '^') {
        advance(*index);
        Value power;
        power.real = parse(exponent, input, *index, &power.integral, &power.integer);
        value.integral = value.integral && power.integral;
        if (value.integral) {
            Word product = 1;
            if (compare(0.0, power.real) & 1U) {
                const Word base = static_cast<Word>(ftol_low_word(value.real));
                Word count = 0;
                do {
                    product *= base;
                    ++count;
                } while (compare(static_cast<double>(wrap(count)), power.real) & 1U);
            }
            value.integer = wrap(product);
        } else {
            value.real = native_pow(value.real, power.real);
        }
    }
    return publish(value, integral, integer);
}

double negation(ExpressionContext* context, Int* index, Int last,
                           const Int* integers, const double* reals, const ExpressionToken* tokens,
                           const Int* kinds, Int* integral, Int* integer, Int* error) {
    const Input input{context, last, integers, reals, tokens, kinds, error};
    const bool negative = text(input, *index)[0] == '-';
    if (negative) advance(*index);
    double value{};
    if (text(input, *index)[0] == '(') {
        advance(*index);
        const Int cast = cast_kind(text(input, *index));
        if (cast != 0) {
            advance(*index);
            if (text(input, *index)[0] != ')') {
                log_error(original_data::str_005C2748, 0x29F, original_data::str_005C2770);
                value = -1.0;
            } else {
                advance(*index);
                value = parse(negation, input, *index, integral, integer);
                *integral = cast == 1;
                if (cast == 1) {
                    value = static_cast<double>(ftol_low_word(value));
                }
            }
        } else {
            value = parse(equals_not_equals, input, *index, integral, integer);
            if (text(input, *index)[0] != ')') {
                log_error(original_data::str_005C2798, 0x2C1, original_data::str_005C27C0);
                value = -1.0;
            } else {
                advance(*index);
            }
        }
    } else {
        switch (kinds[*index]) {
        case 3:
            *integer = ftol_low_word(reals[*index]);
            value = reals[*index];
            *integral = 0;
            advance(*index);
            break;
        case 1:
            *integer = integers[*index];
            value = static_cast<double>(integers[*index]);
            *integral = 1;
            advance(*index);
            break;
        case 4: {
            Int status{};
            if (try_real(&::dk::IParse_Get_Runtime_Double, input, *index, status, value) ||
                try_real(&::dk::IParse_Get_Runtime_Float, input, *index, status, value)) {
                *integral = 0;
                *integer = ftol_low_word(value);
                advance(*index);
                break;
            }
            *integer = ::dk::IParse_Get_Runtime_Int(context, text(input, *index), &status);
            if (status == -1) {
                undeclared(input, text(input, *index));
                value = -1.0;
            } else {
                *integral = 1;
                value = static_cast<double>(*integer);
                advance(*index);
            }
            break;
        }
        default:
            advance(*index);
            break;
        }
    }
    // The native code keeps a caller-provided flag on these error paths.
    // The owned call site passes a zero-initialized Value to this routine.
    if (*integral) {
        if (negative) *integer = wrap(0U - static_cast<Word>(*integer));
        return static_cast<double>(*integer);
    }
    if (negative) value = -value;
    *integer = ftol_low_word(value);
    return value;
}

} // namespace dk

#pragma float_control(pop)
