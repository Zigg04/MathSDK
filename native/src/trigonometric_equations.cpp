#include "steps.h"

#include <algorithm>
#include <cmath>

#include <symengine/constants.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

void collect_trigonometric(const Expr &expr, const Var &x, SymEngine::set_basic &atoms)
{
    if ((SymEngine::is_a<SymEngine::Sin>(*expr) || SymEngine::is_a<SymEngine::Cos>(*expr)
         || SymEngine::is_a<SymEngine::Tan>(*expr))
        && SymEngine::has_symbol(*expr, *x)) {
        atoms.insert(expr);
        return;
    }
    for (const auto &arg : expr->get_args()) {
        collect_trigonometric(arg, x, atoms);
    }
}

void collect_even_powers(const Expr &expr, const Expr &atom, SymEngine::map_basic_basic &powers, const Expr &square)
{
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*expr);
        if (SymEngine::eq(*power.get_base(), *atom) && SymEngine::is_a<SymEngine::Integer>(*power.get_exp())) {
            const auto n = SymEngine::down_cast<const SymEngine::Integer &>(*power.get_exp()).as_int();
            if (n % 2 == 0) {
                powers[expr] = SymEngine::pow(square, SymEngine::integer(n / 2));
                return;
            }
        }
    }
    for (const auto &arg : expr->get_args()) {
        collect_even_powers(arg, atom, powers, square);
    }
}

// With both sin and cos of the argument, sin(g)**2 = 1 - cos(g)**2 leaves
// one of them when the other only appears in even powers.
Expr in_one_function(const Expr &expr, const Expr &kept, const Expr &rewritten, const Var &u)
{
    SymEngine::map_basic_basic powers;
    const auto square = SymEngine::sub(SymEngine::one, SymEngine::pow(u, SymEngine::integer(2)));
    collect_even_powers(expr, rewritten, powers, square);
    powers[kept] = u;
    return SymEngine::subs(expr, powers);
}

Expr reduced(const Expr &value, const Expr &period)
{
    const auto turns = std::floor(SymEngine::eval_double(*SymEngine::div(value, period)) + 1e-9);
    const auto whole = SymEngine::integer(static_cast<long>(turns));
    return SymEngine::expand(SymEngine::sub(value, SymEngine::mul(whole, period)));
}

// Two families half a period apart are one family with half the period:
// 0 + 2*k*pi and pi + 2*k*pi are k*pi.
std::vector<RootFamily> merged(std::vector<RootFamily> families)
{
    for (bool changed = true; changed;) {
        changed = false;
        for (std::size_t i = 0; i < families.size() && !changed; ++i) {
            for (std::size_t j = i + 1; j < families.size() && !changed; ++j) {
                const auto half = SymEngine::div(families[i].period, SymEngine::integer(2));
                const auto gap = SymEngine::sub(families[i].value, families[j].value);
                if (equivalent(families[i].period, families[j].period)
                    && (equivalent(gap, half) || equivalent(gap, SymEngine::neg(half)))) {
                    families[i] = {reduced(families[i].value, half), half};
                    families.erase(families.begin() + static_cast<std::ptrdiff_t>(j));
                    changed = true;
                }
            }
        }
    }
    return families;
}

// A denominator cancelled while parsing is only checked at one value of
// each family, which covers the family when it repeats with the argument.
bool depends_only_on(const Expr &expr, const Expr &argument, const Var &x)
{
    SymEngine::set_basic atoms;
    collect_trigonometric(expr, x, atoms);
    SymEngine::map_basic_basic hidden;
    for (const auto &atom : atoms) {
        if (!SymEngine::eq(*atom->get_args()[0], *argument)) {
            return false;
        }
        hidden[atom] = SymEngine::zero;
    }
    return !SymEngine::has_symbol(*SymEngine::subs(expr, hidden), *x);
}

Var integer_symbol(const Var &x)
{
    return SymEngine::symbol(x->get_name() == "k" ? "n" : "k");
}

std::string family_str(const std::string &lhs, const RootFamily &family, const Var &k)
{
    const auto term = str(SymEngine::mul(k, family.period));
    return lhs + " = " + (SymEngine::eq(*family.value, *SymEngine::zero) ? term : str(family.value) + " + " + term);
}

std::string families_str(const std::string &lhs, const std::vector<RootFamily> &families, const Var &k)
{
    std::string out;
    for (const auto &family : families) {
        out += (out.empty() ? "" : ", ") + family_str(lhs, family, k);
    }
    return out.empty() ? "EmptySet" : out;
}

struct RootSolution
{
    Expr root;
    Expr reference;
    std::vector<RootFamily> angles;
    std::vector<RootFamily> written;
};

} // namespace

std::string families_str(const std::vector<RootFamily> &families, const Var &x)
{
    return families_str(x->get_name(), families, integer_symbol(x));
}

std::vector<RootFamily> trigonometric_families(
    const std::string &equation,
    const std::vector<Expr> &denominators,
    const Var &x,
    StepTrace *trace
)
{
    const auto [lhs, rhs] = sides(equation);
    const auto zero_form = SymEngine::sub(lhs, rhs);
    if (SymEngine::free_symbols(*zero_form).size() != 1) {
        throw SymEngine::NotImplementedError("the equation can only contain " + x->get_name());
    }
    SymEngine::set_basic atoms;
    collect_trigonometric(zero_form, x, atoms);
    if (atoms.empty()) {
        throw SymEngine::NotImplementedError("the equation has no sin, cos or tan of " + x->get_name());
    }
    const auto argument = (*atoms.begin())->get_args()[0];
    Expr slope;
    Expr offset;
    const bool shared = std::all_of(atoms.begin(), atoms.end(), [&](const auto &atom) {
        return SymEngine::eq(*atom->get_args()[0], *argument);
    });
    if (!shared || !linear_in(argument, x, slope, offset)) {
        throw SymEngine::NotImplementedError(
            "every sin, cos and tan must have the same argument a*" + x->get_name() + " + b, with a rational"
        );
    }
    const bool checkable = std::all_of(denominators.begin(), denominators.end(), [&](const auto &each) {
        return depends_only_on(each, argument, x);
    });
    if (!checkable) {
        throw SymEngine::NotImplementedError(
            "every denominator must depend only on sin, cos and tan of the argument"
        );
    }

    const auto u = SymEngine::symbol(x->get_name() == "u" ? "t" : "u");
    const auto sine = SymEngine::sin(argument);
    const auto cosine = SymEngine::cos(argument);
    Expr kind;
    Expr other;
    Expr in_u;
    if (atoms.size() == 1) {
        kind = *atoms.begin();
        in_u = SymEngine::subs(zero_form, {{kind, u}});
    } else if (atoms.size() == 2 && atoms.count(sine) == 1 && atoms.count(cosine) == 1) {
        for (const auto &[kept, rewritten] : {std::pair{cosine, sine}, std::pair{sine, cosine}}) {
            in_u = in_one_function(zero_form, kept, rewritten, u);
            if (!SymEngine::has_symbol(*in_u, *x)) {
                kind = kept;
                other = rewritten;
                break;
            }
        }
    }
    if (kind.is_null() || SymEngine::has_symbol(*in_u, *x)) {
        SymEngine::map_basic_basic hidden;
        for (const auto &atom : atoms) {
            hidden[atom] = u;
        }
        if (SymEngine::has_symbol(*SymEngine::subs(zero_form, hidden), *x)) {
            throw SymEngine::NotImplementedError(
                x->get_name() + " appears outside sin, cos and tan; math_sdk_solve_numeric finds its roots"
            );
        }
        throw SymEngine::NotImplementedError(
            "the equation must be in one of sin, cos or tan; with both sin and cos, one of them only in even powers"
        );
    }

    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(in_u, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    numerator = SymEngine::expand(numerator);
    if (!SymEngine::is_polynomial(*numerator, SymEngine::set_basic{u})) {
        throw SymEngine::NotImplementedError("the equation must be polynomial in one of sin, cos or tan");
    }
    if (SymEngine::eq(*numerator, *SymEngine::zero)) {
        throw SymEngine::NotImplementedError("every value of " + x->get_name() + " is a solution");
    }

    const auto turn = SymEngine::down_cast<const SymEngine::Number &>(*slope).is_negative()
        ? SymEngine::neg(slope)
        : slope;
    const auto full_turn = SymEngine::mul(SymEngine::integer(2), SymEngine::pi);
    const auto period = SymEngine::div(full_turn, turn);
    const auto in_x = [&](const RootFamily &angle) {
        return RootFamily{
            SymEngine::expand(SymEngine::div(SymEngine::sub(angle.value, offset), slope)),
            SymEngine::div(angle.period, turn),
        };
    };
    std::vector<Expr> u_roots;
    std::vector<RootSolution> solutions;
    std::vector<RootFamily> families;
    bool undefined_somewhere = false;
    for (const auto &root : real_roots(numerator, u)) {
        if (equivalent(SymEngine::subs(denominator, {{u, root}}), SymEngine::zero)) {
            continue;
        }
        u_roots.push_back(root);
        RootSolution solution{root, Expr(), {}, {}};
        if (SymEngine::is_a<SymEngine::Tan>(*kind)) {
            solution.reference = SymEngine::atan(root);
            const auto opposite = SymEngine::add(solution.reference, SymEngine::pi);
            solution.angles = {{solution.reference, full_turn}, {opposite, full_turn}};
            solution.written = {{solution.reference, SymEngine::pi}};
        } else if (std::abs(SymEngine::eval_double(*root)) <= 1) {
            const bool sine_kind = SymEngine::is_a<SymEngine::Sin>(*kind);
            solution.reference = sine_kind ? SymEngine::asin(root) : SymEngine::acos(root);
            const auto second = sine_kind ? SymEngine::sub(SymEngine::pi, solution.reference)
                                          : SymEngine::neg(solution.reference);
            solution.angles = {{solution.reference, full_turn}, {second, full_turn}};
            solution.written = {{solution.reference, full_turn}};
            if (!equivalent(reduced(solution.reference, full_turn), reduced(second, full_turn))) {
                solution.written.push_back({second, full_turn});
            }
        } else {
            continue;
        }
        for (const auto &angle : solution.angles) {
            const auto value = reduced(in_x(angle).value, period);
            const bool repeated = std::any_of(families.begin(), families.end(), [&](const auto &family) {
                return equivalent(family.value, value);
            });
            const bool undefined = std::any_of(denominators.begin(), denominators.end(), [&](const auto &each) {
                return equivalent(SymEngine::subs(each, {{x, value}}), SymEngine::zero);
            });
            undefined_somewhere = undefined_somewhere || undefined;
            if (!repeated && !undefined) {
                families.push_back({value, period});
            }
        }
        solutions.push_back(solution);
    }

    families = merged(families);
    std::sort(families.begin(), families.end(), [](const auto &a, const auto &b) {
        return SymEngine::eval_double(*a.value) < SymEngine::eval_double(*b.value);
    });

    if (trace != nullptr) {
        const auto k = integer_symbol(x);
        auto current = str(lhs) + " = " + str(rhs);
        std::string restriction;
        for (const auto &each : denominators) {
            if (SymEngine::has_symbol(*each, *x)) {
                restriction += (restriction.empty() ? "" : ", ") + str(each) + " != 0";
            }
        }
        if (!restriction.empty()) {
            trace->add("domain_restriction", current, restriction, true);
        }
        auto lhs_kind = lhs;
        auto rhs_kind = rhs;
        if (!other.is_null()) {
            lhs_kind = SymEngine::subs(in_one_function(lhs, kind, other, u), {{u, kind}});
            rhs_kind = SymEngine::subs(in_one_function(rhs, kind, other, u), {{u, kind}});
            const auto rewritten = str(lhs_kind) + " = " + str(rhs_kind);
            trace->add("pythagorean_identity", current, rewritten, true);
            current = rewritten;
        }
        const auto lhs_u = SymEngine::subs(lhs_kind, {{kind, u}});
        const auto rhs_u = SymEngine::subs(rhs_kind, {{kind, u}});
        const bool by_sides = !SymEngine::has_symbol(*lhs_u, *x) && !SymEngine::has_symbol(*rhs_u, *x);
        if (!by_sides || !solved_for(lhs_u, rhs_u, u)) {
            const auto in_u_text = by_sides
                ? ordered(lhs_u, u) + " = " + ordered(rhs_u, u)
                : ordered(numerator, u) + " = 0";
            trace->operation("substitution", current, in_u_text, u->get_name() + " = " + str(kind));
            trace_solve(in_u_text, u, by_sides ? SymEngine::sub(lhs_u, rhs_u) : numerator, u_roots, *trace);
        }
        std::vector<Expr> in_range;
        for (const auto &solution : solutions) {
            in_range.push_back(solution.root);
        }
        if (in_range.size() < u_roots.size()) {
            const auto name = by_sides && solved_for(lhs_u, rhs_u, u) ? kind : Expr(u);
            const auto listed = [&](const std::vector<Expr> &roots) {
                std::string out;
                for (const auto &root : roots) {
                    out += (out.empty() ? "" : ", ") + str(name) + " = " + str(root);
                }
                return out.empty() ? std::string("EmptySet") : out;
            };
            trace->add("discard_roots", listed(u_roots), listed(in_range), true);
        }
        std::vector<RootFamily> written;
        for (const auto &solution : solutions) {
            const auto general = families_str(str(argument), solution.written, k);
            trace->add("general_solution", str(kind) + " = " + str(solution.root), general, true);
            trace->set_data(trace->size() - 1, boost::json::object{{"reference_angle", str(solution.reference)}});
            std::vector<RootFamily> solved;
            for (const auto &angle : solution.written) {
                solved.push_back(in_x(angle));
            }
            if (!SymEngine::eq(*argument, *x)) {
                trace->add("solve_for_variable", general, families_str(x->get_name(), solved, k), true);
            }
            written.insert(written.end(), solved.begin(), solved.end());
        }
        if (!written.empty()) {
            trace->add(
                undefined_somewhere ? "discard_roots" : "simplify_families",
                families_str(x->get_name(), written, k),
                families_str(x->get_name(), families, k),
                undefined_somewhere
            );
        }
    }
    return families;
}

} // namespace mathsdk
