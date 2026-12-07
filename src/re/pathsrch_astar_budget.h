#pragma once

namespace dk {

enum class AStarBudgetResult { finished, pending };

// Both runtimes charge a popped node, prefer a goal over the budget, and
// prefer the per-call yield over the total-search cutoff at equal boundaries.
template<class Pop, class Examine, class Charge, class CallLimit, class UnitLimit>
AStarBudgetResult Pathsrch_RunAStarBudget(Pop pop, Examine examine, Charge charge,
                                         CallLimit reached_call_limit, UnitLimit reached_unit_limit) {
    for (;;) {
        const auto node = pop();
        if (!node) break;
        const bool reached_goal = examine(*node);
        charge();
        if (reached_goal) break;
        if (reached_call_limit()) return AStarBudgetResult::pending;
        if (reached_unit_limit()) break;
    }
    return AStarBudgetResult::finished;
}

} // namespace dk
