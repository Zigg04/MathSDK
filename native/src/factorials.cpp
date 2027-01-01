#include "steps.h"

#include <cstdlib>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/subs.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

using SymEngine::is_a;

constexpr long long max_factors = 20;

// The u of gamma(u), or of factorial(u - 1), which is the same. Null for the rest.
Expr gamma_argument(const Expr &f)
{
    if (is_a<SymEngine::Gamma>(*f)) {
        return f->get_args().front();
    }
    if (is_a<SymEngine::FunctionSymbol>(*f)
        && SymEngine::down_cast<const SymEngine::FunctionSymbol &>(*f).get_name() == "factorial"
        && f->get_args().size() == 1) {
        return SymEngine::add(f->get_args().front(), SymEngine::one);
    }
    return Expr();
}

struct Quotient
{
    // The larger and the smaller of the two, and the factors between them.
    Expr larger;
    Expr smaller;
    SymEngine::vec_basic factors;
    // 1 when the larger one is multiplying.
    int side = 0;
    Expr rest;
};

// The first two factorials of a product that divide each other with a whole
// number between them.
std::optional<Quotient> quotient_in(const Expr &product)
{
    if (!is_a<SymEngine::Mul>(*product)) {
        return std::nullopt;
    }
    struct Factor
    {
        Expr call;
        Expr argument;
        int side;
    };
    std::vector<Factor> found;
    for (const auto &factor : product->get_args()) {
        const auto args = factor->get_args();
        const bool is_power = is_a<SymEngine::Pow>(*factor) && is_a<SymEngine::Integer>(*args.back());
        const auto call = is_power ? args.front() : factor;
        const auto argument = gamma_argument(call);
        if (!argument.is_null()) {
            const bool divides = is_power && SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).is_negative();
            found.push_back({call, argument, divides ? -1 : 1});
        }
    }
    for (const auto &top : found) {
        for (const auto &bottom : found) {
            long long distance = 0;
            if (top.side != 1 || bottom.side != -1
                || !small_integer(SymEngine::expand(SymEngine::sub(top.argument, bottom.argument)), distance)
                || distance == 0 || std::abs(distance) > max_factors) {
                continue;
            }
            const auto &larger = distance > 0 ? top : bottom;
            const auto &smaller = distance > 0 ? bottom : top;
            Quotient out{larger.call, smaller.call, {}, larger.side, SymEngine::mul(product, SymEngine::div(bottom.call, top.call))};
            for (auto i = std::abs(distance); i-- > 0;) {
                out.factors.push_back(SymEngine::expand(SymEngine::add(smaller.argument, SymEngine::integer(i))));
            }
            return out;
        }
    }
    return std::nullopt;
}

Expr worked_out(const Quotient &quotient)
{
    const auto factors = SymEngine::mul(quotient.factors);
    return quotient.side > 0 ? SymEngine::mul(quotient.rest, factors) : SymEngine::div(quotient.rest, factors);
}

// x >= 2 for (x - 2)!, which has a value from 0! on.
std::string condition_of(const Expr &smaller)
{
    const auto least = SymEngine::expand(SymEngine::sub(gamma_argument(smaller), SymEngine::one));
    for (const auto &x : SymEngine::free_symbols(*least)) {
        const auto offset = SymEngine::expand(SymEngine::sub(least, x));
        if (SymEngine::is_a_Number(*offset)) {
            return str(x) + " >= " + str(SymEngine::neg(offset));
        }
    }
    return str(least) + " >= 0";
}

// Every quotient of f, from the inside out.
Expr simplified(const Expr &f, StepTrace *trace)
{
    SymEngine::map_basic_basic changed;
    for (const auto &arg : f->get_args()) {
        const auto simple = simplified(arg, trace);
        if (!SymEngine::eq(*simple, *arg)) {
            changed[arg] = simple;
        }
    }
    auto out = changed.empty() ? f : f->xreplace(changed);
    while (const auto quotient = quotient_in(out)) {
        const auto next = worked_out(*quotient);
        if (trace != nullptr) {
            std::string factors;
            for (const auto &factor : quotient->factors) {
                factors += wrap(str(factor)) + "*";
            }
            const auto smaller = str(quotient->smaller);
            const auto rest = SymEngine::eq(*quotient->rest, *SymEngine::one) ? "" : wrap(str(quotient->rest)) + "*";
            const auto expanded = quotient->side > 0 ? rest + factors + smaller + "/" + smaller
                                                     : rest + smaller + "/(" + factors + smaller + ")";
            trace->operation("expand_factorial", str(out), expanded, condition_of(quotient->smaller));
            trace->add("cancel_common_factor", expanded, str(next), true);
        }
        out = next;
    }
    return out;
}

} // namespace

Expr without_factorial_quotients(const Expr &expr)
{
    return simplified(expr, nullptr);
}

bool trace_factorial_quotients(const Expr &expr, const std::string &result, StepTrace &trace)
{
    StepTrace steps;
    if (str(simplified(expr, &steps)) != result || steps.empty()) {
        return false;
    }
    trace.append(steps);
    return true;
}

} // namespace mathsdk
