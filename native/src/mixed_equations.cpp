#include "steps.h"

#include <algorithm>

#include <symengine/eval_double.h>
#include <symengine/real_double.h>
#include <symengine/symengine_exception.h>
#include <symengine/visitor.h>

namespace mathsdk
{

bool mixed_roots(
    const std::string &equation,
    const Expr &zero_form,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
)
{
    if (SymEngine::free_symbols(*zero_form).size() != 1) {
        return false;
    }
    const auto [lhs, rhs] = sides(equation);
    check_digits(zero_form);
    const auto found = real_zeros(SymEngine::sub(lhs, rhs), x);
    const auto domain = typed_domain(equation, {x});

    std::vector<Expr> valid;
    for (const auto &zero : found.zeros) {
        if (is_defined_at(domain, x, zero.value, zero.rounded)) {
            const auto value = printed_value(zero);
            // Two roots can be the same one to 15 digits.
            if (valid.empty() || str(valid.back()) != str(value)) {
                valid.push_back(value);
            }
        }
    }
    roots = valid;
    if (trace == nullptr) {
        return true;
    }
    trace_real_domain(lhs, rhs, domain.denominators, x, *trace);
    if (!found.lower.is_null()) {
        const auto name = x->get_name();
        trace->add(
            "search_interval",
            equation_str(lhs, rhs),
            name + " >= " + str(found.lower) + ", " + name + " <= " + str(found.upper),
            true
        );
    }
    trace->add("numeric_search", equation_str(lhs, rhs), roots_str(x, valid), true);
    verify_roots(lhs, rhs, valid, x, *trace);
    return true;
}

} // namespace mathsdk
