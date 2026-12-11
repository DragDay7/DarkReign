#pragma once

#include <cstdint>

namespace dk {

struct ExpressionContext;
struct ExpressionToken;

// The root receives the starting index by value; the six precedence levels
// receive the same index by pointer. The inclusive end stays on the stack.
double expression(ExpressionContext*, std::int32_t, std::int32_t,
                             const std::int32_t*, const double*, const ExpressionToken*,
                             const std::int32_t*, std::int32_t*, std::int32_t*, std::int32_t*);
double equals_not_equals(ExpressionContext*, std::int32_t*, std::int32_t,
                                    const std::int32_t*, const double*, const ExpressionToken*,
                                    const std::int32_t*, std::int32_t*, std::int32_t*, std::int32_t*);
double greater_than_less_than(ExpressionContext*, std::int32_t*, std::int32_t,
                                         const std::int32_t*, const double*, const ExpressionToken*,
                                         const std::int32_t*, std::int32_t*, std::int32_t*, std::int32_t*);
double add_or_subtract(ExpressionContext*, std::int32_t*, std::int32_t,
                                  const std::int32_t*, const double*, const ExpressionToken*,
                                  const std::int32_t*, std::int32_t*, std::int32_t*, std::int32_t*);
double multiply_or_divide(ExpressionContext*, std::int32_t*, std::int32_t,
                                     const std::int32_t*, const double*, const ExpressionToken*,
                                     const std::int32_t*, std::int32_t*, std::int32_t*, std::int32_t*);
double exponent(ExpressionContext*, std::int32_t*, std::int32_t,
                           const std::int32_t*, const double*, const ExpressionToken*,
                           const std::int32_t*, std::int32_t*, std::int32_t*, std::int32_t*);
double negation(ExpressionContext*, std::int32_t*, std::int32_t,
                           const std::int32_t*, const double*, const ExpressionToken*,
                           const std::int32_t*, std::int32_t*, std::int32_t*, std::int32_t*);

} // namespace dk
