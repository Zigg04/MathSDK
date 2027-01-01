#include "steps.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <numeric>
#include <optional>

#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/ntheory.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/real_double.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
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

Expr reduced(const Expr &value, const Expr &period)
{
    const auto turns = std::floor(SymEngine::eval_double(*SymEngine::div(value, period)) + 1e-9);
    const auto whole = whole_number(turns);
    const auto rest = SymEngine::expand(SymEngine::sub(value, SymEngine::mul(whole, period)));
    return SymEngine::atoms<SymEngine::RealDouble>(*rest).empty()
        ? rest
        : Expr(SymEngine::real_double(SymEngine::eval_double(*rest)));
}

namespace
{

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

// asin((1/5)*sqrt(5)) - atan(1/2) is 0, which only its decimals tell.
bool is_zero(const Expr &value)
{
    if (equivalent(value, SymEngine::zero)) {
        return true;
    }
    try {
        const double rough = std::abs(SymEngine::eval_double(*value));
        const bool is_exact = SymEngine::atoms<SymEngine::RealDouble>(*value).empty();
        return is_exact ? rough < 1e-3 && is_zero_to_100_digits(value) : rough < 1e-10;
    } catch (const SymEngine::SymEngineException &) {
        return false;
    }
}

// Whether sin and cos take it. 1 + 1/10**20 is 1 in doubles.
bool is_sine_or_cosine(const Expr &value)
{
    const double size = std::abs(SymEngine::eval_double(*value));
    if (std::abs(size - 1) > 1e-9 || !SymEngine::atoms<SymEngine::RealDouble>(*value).empty()) {
        return size <= 1;
    }
    const auto room = SymEngine::sub(SymEngine::one, SymEngine::abs(value));
    return is_zero(room) || digits_of(room, 5).front() != '-';
}

// Families evenly spaced over their period are one: 0 + 2*k*pi and pi + 2*k*pi
// are k*pi.
std::vector<RootFamily> merged(std::vector<RootFamily> families)
{
    std::vector<double> values;
    for (auto count = families.size(); count > 1; --count) {
        if (values.empty()) {
            std::transform(families.begin(), families.end(), std::back_inserter(values), [](const auto &family) {
                return SymEngine::eval_double(*family.value);
            });
        }
        for (std::size_t i = 0; i < families.size(); ++i) {
            const auto family = families[i];
            const auto step = SymEngine::eval_double(*family.period) / static_cast<double>(count);
            const auto steps_to = [&](double value) { return std::round((value - values[i]) / step); };
            const auto lies_on_step = [&](double value) {
                return std::abs((value - values[i]) / step - steps_to(value)) < 1e-9;
            };
            if (static_cast<std::size_t>(std::count_if(values.begin(), values.end(), lies_on_step)) < count) {
                continue;
            }
            const auto part = SymEngine::div(family.period, SymEngine::integer(static_cast<long>(count)));
            const auto in_step = [&](const RootFamily &other) {
                const double value = SymEngine::eval_double(*other.value);
                const auto there = SymEngine::add(family.value, SymEngine::mul(whole_number(steps_to(value)), part));
                return lies_on_step(value) && is_zero(SymEngine::sub(other.value, there)) && equivalent(other.period, family.period);
            };
            if (static_cast<std::size_t>(std::count_if(families.begin(), families.end(), in_step)) == count) {
                const auto lowest = *std::min_element(families.begin(), families.end(), [&](const auto &a, const auto &b) {
                    return in_step(a) && (!in_step(b) || SymEngine::eval_double(*a.value) < SymEngine::eval_double(*b.value));
                });
                families.erase(std::remove_if(families.begin(), families.end(), in_step), families.end());
                families.insert(families.begin(), {reduced(lowest.value, part), part});
                count = families.size() + 1;
                values.clear();
                break;
            }
        }
    }
    return families;
}

bool have_angle(const SymEngine::set_basic &atoms, const Expr &argument)
{
    return std::all_of(atoms.begin(), atoms.end(), [&](const auto &atom) {
        return SymEngine::eq(*atom->get_args().front(), *argument);
    });
}

// The turns of the argument in which a denominator repeats: 2 for 1 + cos(x)
// and the argument 2*x, 1 for the argument x/2. 0 when it may not repeat.
long turns_of(const Expr &expr, const Expr &argument, const Var &x)
{
    SymEngine::set_basic atoms;
    collect_trigonometric(expr, x, atoms);
    SymEngine::map_basic_basic hidden;
    long turns = 1;
    for (const auto &atom : atoms) {
        Expr times;
        Expr per;
        SymEngine::as_numer_denom(
            SymEngine::div(SymEngine::diff(argument, x), SymEngine::diff(atom->get_args().front(), x)),
            SymEngine::outArg(times),
            SymEngine::outArg(per)
        );
        long long each = 0;
        if (!small_integer(times, each) || !SymEngine::is_a<SymEngine::Integer>(*per)) {
            return 0;
        }
        turns = std::lcm(turns, static_cast<long>(each));
        hidden[atom] = SymEngine::zero;
    }
    return SymEngine::has_symbol(*SymEngine::subs(expr, hidden), *x) ? 0 : turns;
}

} // namespace

Var integer_symbol(const Var &x, const SymEngine::set_basic &letters)
{
    for (const auto &name : {"k", "n", "m"}) {
        if (const auto k = SymEngine::symbol(name); !SymEngine::eq(*k, *x) && letters.count(k) == 0) {
            return k;
        }
    }
    return SymEngine::symbol("j");
}

namespace
{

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

// sine*sin(angle) + cosine*cos(angle) + constant.
struct Wave
{
    Expr angle;
    Expr sine;
    Expr cosine;
    Expr constant;
};

std::optional<Wave> as_wave(const Expr &g, const Var &x)
{
    static const auto s = SymEngine::symbol("__mathsdk_sine");
    static const auto c = SymEngine::symbol("__mathsdk_cosine");
    for (const auto &sine : SymEngine::atoms<SymEngine::Sin>(*g)) {
        const auto angle = sine->get_args().front();
        const auto in_two = SymEngine::subs(g, {{sine, s}, {SymEngine::cos(angle), c}});
        const auto of_sine = SymEngine::diff(in_two, s);
        const auto of_cosine = SymEngine::diff(in_two, c);
        const auto constant = SymEngine::expand(SymEngine::sub(
            in_two, SymEngine::add(SymEngine::mul(of_sine, s), SymEngine::mul(of_cosine, c))
        ));
        if (SymEngine::free_symbols(*of_sine).empty() && SymEngine::free_symbols(*of_cosine).empty()
            && !SymEngine::has_symbol(*constant, *x)) {
            return Wave{angle, of_sine, of_cosine, constant};
        }
    }
    return std::nullopt;
}

// sin(2*x) as 2*sin(x)*cos(x) when g also has sin(x) or cos(x); empty when
// there is only one angle or they are not small multiples of the same one.
SymEngine::map_basic_basic in_single_angle(const Expr &g, const Var &x)
{
    constexpr long max_multiple = 6;
    std::vector<Expr> angles;
    for (const auto &wave : SymEngine::atoms<SymEngine::Sin, SymEngine::Cos>(*g)) {
        if (SymEngine::has_symbol(*wave, *x)) {
            angles.push_back(wave->get_args().front());
        }
    }
    if (angles.empty()) {
        return {};
    }
    auto common = SymEngine::integer(1);
    for (const auto &angle : angles) {
        const auto ratio = SymEngine::div(angle, angles.front());
        if (SymEngine::is_a<SymEngine::Rational>(*ratio)) {
            common = SymEngine::lcm(*common, *SymEngine::down_cast<const SymEngine::Rational &>(*ratio).get_den());
        } else if (!SymEngine::is_a<SymEngine::Integer>(*ratio)) {
            return {};
        }
    }
    const auto single = SymEngine::div(angles.front(), common);
    SymEngine::map_basic_basic in_single;
    for (const auto &angle : angles) {
        const auto ratio = SymEngine::div(angle, single);
        const auto multiple = SymEngine::down_cast<const SymEngine::Integer &>(*ratio).as_int();
        if (multiple < 1 || multiple > max_multiple) {
            return {};
        }
        if (multiple == 1) {
            continue;
        }
        const Expr s = SymEngine::sin(single);
        const Expr c = SymEngine::cos(single);
        auto sine = s;
        auto cosine = c;
        for (long i = 1; i < multiple; ++i) {
            const auto next = SymEngine::expand(SymEngine::add(SymEngine::mul(sine, c), SymEngine::mul(cosine, s)));
            cosine = SymEngine::expand(SymEngine::sub(SymEngine::mul(cosine, c), SymEngine::mul(sine, s)));
            sine = next;
        }
        in_single[SymEngine::sin(angle)] = sine;
        in_single[SymEngine::cos(angle)] = cosine;
    }
    return in_single;
}

// Every angle of the first family is one of the second.
bool is_within(const RootFamily &inner, const RootFamily &outer)
{
    const auto whole = [&](const Expr &length) {
        const auto turns = SymEngine::eval_double(*SymEngine::div(length, outer.period));
        return std::abs(turns - std::round(turns)) < 1e-9
            && is_zero(SymEngine::sub(length, SymEngine::mul(whole_number(std::round(turns)), outer.period)));
    };
    return whole(inner.period) && whole(SymEngine::sub(inner.value, outer.value));
}

std::vector<RootFamily> joined(std::vector<RootFamily> families)
{
    for (std::size_t before = 0; before != families.size();) {
        before = families.size();
        for (std::size_t i = 0; i < families.size();) {
            const bool repeated = std::any_of(families.begin(), families.end(), [&](const auto &other) {
                return &other != &families[i] && is_within(families[i], other);
            });
            if (repeated) {
                families.erase(families.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
        }
        families = merged(families);
    }
    std::sort(families.begin(), families.end(), [](const auto &a, const auto &b) {
        return SymEngine::eval_double(*a.value) < SymEngine::eval_double(*b.value);
    });
    return families;
}

// 2*atan(-1 + sqrt(2)) and 0.785398163397448 as pi/4, when the equation holds
// there.
Expr as_multiple_of_pi(const Expr &value, const Expr &zero_form, const Var &x)
{
    constexpr long parts = 5040;
    const auto count = SymEngine::eval_double(*SymEngine::div(value, SymEngine::pi)) * parts;
    if (std::abs(count - std::round(count)) > 1e-8) {
        return value;
    }
    const auto exact = SymEngine::mul(
        SymEngine::div(SymEngine::integer(std::lround(count)), SymEngine::integer(parts)), SymEngine::pi
    );
    return is_zero_at(zero_form, x, exact) ? exact : value;
}

struct RootSolution
{
    Expr root;
    Expr reference;
    std::vector<RootFamily> angles;
    std::vector<RootFamily> written;
};

std::vector<RootFamily> families_of(
    const Expr &lhs,
    const Expr &rhs,
    const std::vector<Expr> &denominators,
    const Var &x,
    StepTrace *trace
);

// The solutions of an equation that is a product, or a sum with a common
// factor: the ones of each factor. Nothing for any other equation.
std::optional<std::vector<RootFamily>> families_of_product(
    const Expr &lhs,
    const Expr &rhs,
    const std::vector<Expr> &denominators,
    const Var &x,
    StepTrace *trace
)
{
    const auto factors = zero_factors(lhs, rhs, x, trace);
    if (factors.empty()) {
        return std::nullopt;
    }
    std::vector<RootFamily> found;
    for (const auto &factor : factors) {
        const auto families = families_of(factor, SymEngine::zero, denominators, x, trace);
        found.insert(found.end(), families.begin(), families.end());
    }
    const auto families = joined(found);
    if (trace != nullptr && factors.size() > 1 && !families.empty()) {
        trace->add("simplify_families", families_str(found, x), families_str(families, x), true);
    }
    return families;
}

// a*sin(angle) + b*cos(angle) = c as sin(angle + phase) = c/sqrt(a**2 + b**2),
// or as the cosine when a and b have different signs, for a positive phase.
std::pair<Expr, Expr> single_wave(const Wave &wave, const Expr &lhs, const Expr &rhs, StepTrace *trace)
{
    const auto two = SymEngine::integer(2);
    auto amplitude = in_school_form(SymEngine::sqrt(SymEngine::expand(
        SymEngine::add(SymEngine::pow(wave.sine, two), SymEngine::pow(wave.cosine, two))
    )));
    const bool in_sine = SymEngine::eval_double(*SymEngine::mul(wave.sine, wave.cosine)) > 0;
    const auto phase = SymEngine::atan(
        in_sine ? SymEngine::div(wave.cosine, wave.sine) : SymEngine::neg(SymEngine::div(wave.sine, wave.cosine))
    );
    if (SymEngine::eval_double(*wave.cosine) < 0) {
        amplitude = SymEngine::neg(amplitude);
    }
    const auto over = [&](const Expr &expr) { return SymEngine::expand(SymEngine::div(expr, amplitude)); };
    const auto combined = [&](const Expr &sine, const Expr &cosine) {
        return SymEngine::add(
            SymEngine::mul(sine, SymEngine::sin(wave.angle)), SymEngine::mul(cosine, SymEngine::cos(wave.angle))
        );
    };
    const auto whole = SymEngine::add(wave.angle, phase);
    const Expr shifted = in_sine ? SymEngine::sin(whole) : SymEngine::cos(whole);
    const auto value = over(SymEngine::neg(wave.constant));
    if (trace != nullptr) {
        auto current = equation_str(lhs, rhs);
        const auto apart = equation_str(combined(wave.sine, wave.cosine), SymEngine::neg(wave.constant));
        if (current != apart) {
            trace->add("isolate_sine_and_cosine", current, apart, true);
            current = apart;
        }
        const auto divided = equation_str(combined(over(wave.sine), over(wave.cosine)), value);
        if (current != divided) {
            trace->operation("divide_by_amplitude", current, divided, str(amplitude));
            current = divided;
        }
        if (SymEngine::is_a_Number(*SymEngine::div(phase, SymEngine::pi))) {
            const auto sine = str(SymEngine::sin(wave.angle));
            const auto cosine = str(SymEngine::cos(wave.angle));
            const auto named = "cos(" + str(phase) + ")*" + (in_sine ? sine + " + " : cosine + " - ")
                + "sin(" + str(phase) + ")*" + (in_sine ? cosine : sine) + " = " + str(value);
            trace->add("angle_of_coefficients", current, named, true);
            current = named;
        }
        trace->add("angle_sum_identity", current, equation_str(shifted, value), true);
    }
    return {shifted, value};
}

std::vector<RootFamily> families_of_wave(
    const Wave &wave,
    const Expr &lhs,
    const Expr &rhs,
    const std::vector<Expr> &denominators,
    const Var &x,
    StepTrace *trace
)
{
    if (SymEngine::eq(*wave.constant, *SymEngine::zero)) {
        // The cosine cannot be zero, because the sine would be too.
        const auto tangent = SymEngine::tan(wave.angle);
        const auto value = SymEngine::neg(SymEngine::div(wave.cosine, wave.sine));
        if (trace != nullptr) {
            trace->operation(
                "divide_by_cosine",
                equation_str(lhs, rhs),
                equation_str(tangent, value),
                str(SymEngine::cos(wave.angle))
            );
        }
        return families_of(tangent, value, denominators, x, trace);
    }
    const auto [shifted, value] = single_wave(wave, lhs, rhs, trace);
    const auto found = families_of(shifted, value, denominators, x, trace);
    auto families = found;
    for (auto &family : families) {
        family.value = reduced(as_multiple_of_pi(family.value, SymEngine::sub(lhs, rhs), x), family.period);
    }
    families = joined(families);
    const auto before = families_str(found, x);
    const auto after = families_str(families, x);
    if (trace != nullptr && before != after) {
        trace->add("simplify_families", before, after, true);
    }
    return families;
}

std::vector<Expr> by_total_degree(const Expr &g, const Var &s, const Var &c)
{
    static const auto scale = SymEngine::symbol("__mathsdk_scale");
    return coefficients_of(
        SymEngine::subs(g, {{s, SymEngine::mul(scale, s)}, {c, SymEngine::mul(scale, c)}}), scale
    );
}

// sine*sin(angle)**2 + ... by total degree in sin and cos, each times the power
// of `unit` that takes it to the highest one, or once every `step` degrees.
// Null when a degree is left between two steps.
Expr raised(const Expr &g, const Var &s, const Var &c, const Expr &unit, std::size_t step)
{
    const auto by_degree = by_total_degree(g, s, c);
    Expr sum = SymEngine::zero;
    for (std::size_t degree = 0; degree < by_degree.size(); ++degree) {
        if (SymEngine::eq(*by_degree[degree], *SymEngine::zero)) {
            continue;
        }
        const auto missing = by_degree.size() - 1 - degree;
        if (missing % step != 0) {
            return Expr();
        }
        const auto power = SymEngine::pow(unit, SymEngine::integer(static_cast<long>(missing / step)));
        sum = SymEngine::add(sum, SymEngine::mul(by_degree[degree], power));
    }
    return SymEngine::expand(sum);
}

// s + c + s*c as u + (u**2 - 1)/2 for u = s + c, or with u = s - c when `sign`
// is -1. Null when it is not a polynomial in u.
Expr in_sum(const Expr &g, const Var &s, const Var &c, int sign, const Var &u)
{
    static const auto other = SymEngine::symbol("__mathsdk_other");
    const auto two = SymEngine::integer(2);
    const auto in_two = SymEngine::expand(SymEngine::subs(g, {
        {s, SymEngine::div(SymEngine::add(u, other), two)},
        {c, SymEngine::div(SymEngine::sub(u, other), SymEngine::integer(2 * sign))},
    }));
    SymEngine::map_basic_basic powers;
    collect_even_powers(in_two, other, powers, SymEngine::sub(two, SymEngine::pow(u, two)));
    const auto out = SymEngine::expand(SymEngine::subs(in_two, powers));
    return SymEngine::has_symbol(*out, *other) ? Expr() : out;
}

// An equation that is a polynomial in the sin and the cos of one angle:
// - 2*sin(x)*cos(x) = 1/2 is sin(2*x) = 1/2.
// - With only even degrees, or only odd ones, as sin(x)**3 = cos(x) has, it is
//   a polynomial in tan(x).
// - When it does not change with sin and cos swapped, it is a polynomial in
//   sin(x) + cos(x).
// - Any other is a polynomial in tan(x/2).
std::vector<RootFamily> families_of_polynomial(
    const Expr &angle,
    const Expr &lhs,
    const Expr &rhs,
    const std::vector<Expr> &denominators,
    const Var &x,
    StepTrace *trace
)
{
    static const auto s = SymEngine::symbol("__mathsdk_sine");
    static const auto c = SymEngine::symbol("__mathsdk_cosine");
    const auto two = SymEngine::integer(2);
    const Expr one = SymEngine::one;
    const Expr zero = SymEngine::zero;
    const Expr sine = SymEngine::sin(angle);
    const Expr cosine = SymEngine::cos(angle);
    const auto hidden = [&](const Expr &expr) { return SymEngine::subs(expr, {{sine, s}, {cosine, c}}); };
    const auto shown = [&](const Expr &expr) { return SymEngine::subs(expr, {{s, sine}, {c, cosine}}); };
    const auto g = SymEngine::expand(hidden(SymEngine::sub(lhs, rhs)));
    if (!SymEngine::is_polynomial(*g, {s, c})) {
        throw SymEngine::NotImplementedError("the equation must be polynomial in sin, cos and tan");
    }
    auto current = equation_str(lhs, rhs);
    const auto step = [&](const std::string &rule, const std::string &after) {
        if (trace != nullptr && current != after) {
            trace->add(rule, current, after, true);
        }
        current = after;
    };
    const auto rewritten = [&](const Expr &simpler) {
        step("move_terms", equation_str(shown(g), zero));
        step("pythagorean_identity", equation_str(shown(simpler), zero));
        return families_of(shown(simpler), zero, denominators, x, trace);
    };

    Expr lowest = zero;
    const auto by_sine = coefficients_of(g, s);
    for (std::size_t power = 0; power < by_sine.size(); ++power) {
        const auto squares = SymEngine::pow(
            SymEngine::sub(one, SymEngine::pow(c, two)), SymEngine::integer(static_cast<long>(power / 2))
        );
        lowest = SymEngine::add(
            lowest, SymEngine::mul({by_sine[power], squares, power % 2 == 0 ? one : Expr(s)})
        );
    }
    lowest = SymEngine::expand(lowest);
    const auto degree = coefficients_of(SymEngine::subs(lowest, {{s, c}}), c).size();
    if (degree > 16) {
        throw SymEngine::NotImplementedError("the degree of the equation in sin and cos is above 16");
    }

    const auto product = SymEngine::diff(SymEngine::diff(lowest, s), c);
    const auto number = SymEngine::expand(SymEngine::sub(lowest, SymEngine::mul({product, s, c})));
    if (SymEngine::free_symbols(*product).empty() && SymEngine::free_symbols(*number).empty()) {
        if (!SymEngine::eq(*g, *lowest)) {
            return rewritten(lowest);
        }
        const auto doubled = SymEngine::sin(SymEngine::expand(SymEngine::mul(two, angle)));
        const auto left = SymEngine::mul(SymEngine::div(product, two), doubled);
        const auto right = SymEngine::neg(number);
        step("double_angle_identity", equation_str(left, right));
        return families_of(left, right, denominators, x, trace);
    }

    const auto even = raised(lowest, s, c, SymEngine::add(SymEngine::pow(s, two), SymEngine::pow(c, two)), 2);
    if (!even.is_null()) {
        if (!SymEngine::eq(*g, *even)) {
            return rewritten(even);
        }
        const auto in_tangent = SymEngine::subs(even, {{s, SymEngine::tan(angle)}, {c, one}});
        const auto power = static_cast<long>(by_total_degree(even, s, c).size()) - 1;
        if (trace != nullptr) {
            trace->operation(
                "divide_by_cosine",
                current,
                equation_str(in_tangent, zero),
                str(SymEngine::pow(cosine, SymEngine::integer(power)))
            );
        }
        return families_of(in_tangent, zero, denominators, x, trace);
    }

    const auto k = integer_symbol(x);
    const auto u = SymEngine::symbol(x->get_name() == "u" ? "t" : "u");
    std::vector<RootFamily> found;
    const auto all_found = [&]() {
        const auto families = joined(found);
        const auto before = families_str(found, x);
        const auto after = families_str(families, x);
        if (trace != nullptr && before != after) {
            trace->add("simplify_families", before, after, true);
        }
        return families;
    };
    for (const int sign : {1, -1}) {
        const auto whole = in_sum(g, s, c, sign, u);
        if (whole.is_null()) {
            continue;
        }
        const Expr sum = SymEngine::add(sine, SymEngine::mul(SymEngine::integer(sign), cosine));
        auto left = in_sum(SymEngine::expand(hidden(lhs)), s, c, sign, u);
        auto right = in_sum(SymEngine::expand(hidden(rhs)), s, c, sign, u);
        if (left.is_null() || right.is_null()) {
            left = whole;
            right = zero;
            step("move_terms", equation_str(shown(g), zero));
        }
        step(
            "sum_and_product_identity",
            equation_str(SymEngine::subs(left, {{u, sum}}), SymEngine::subs(right, {{u, sum}}))
        );
        const auto roots = readable_roots(whole, u);
        if (trace != nullptr) {
            const auto in_u = ordered(left, u) + " = " + ordered(right, u);
            trace->operation("substitution", current, in_u, u->get_name() + " = " + str(sum));
            trace_solve(in_u, u, whole, roots, *trace);
            std::string back;
            for (const auto &root : roots) {
                back += (back.empty() ? "" : ", ") + equation_str(sum, root);
            }
            if (!roots.empty()) {
                trace->add("undo_substitution", roots_str(u, roots), back, true);
            }
        }
        for (const auto &root : roots) {
            const auto families = families_of(sum, root, denominators, x, trace);
            found.insert(found.end(), families.begin(), families.end());
        }
        return all_found();
    }

    const Expr tangent = SymEngine::tan(SymEngine::expand(SymEngine::div(angle, two)));
    const auto square = SymEngine::pow(tangent, two);
    const auto over = SymEngine::add(one, square);
    const auto twice = SymEngine::mul(two, tangent);
    const auto rest = SymEngine::sub(one, square);
    const auto in_half = [&](const Expr &expr) {
        return SymEngine::subs(hidden(expr), {{s, SymEngine::div(twice, over)}, {c, SymEngine::div(rest, over)}});
    };
    step("half_angle_identity", equation_str(in_half(lhs), in_half(rhs)));
    const auto cleared = SymEngine::expand(SymEngine::subs(raised(lowest, s, c, u, 1), {{s, twice}, {c, rest}, {u, over}}));
    step("clear_denominators", equation_str(cleared, zero));
    found = families_of(cleared, zero, denominators, x, trace);

    // tan(x/2) has no value where x is pi.
    Expr slope;
    Expr offset;
    linear_in(angle, x, slope, offset);
    const auto turn = SymEngine::div(SymEngine::mul(two, SymEngine::pi), slope);
    const auto period = SymEngine::eval_double(*turn) < 0 ? SymEngine::neg(turn) : turn;
    const RootFamily half_turn{reduced(SymEngine::div(SymEngine::sub(SymEngine::pi, offset), slope), period), period};
    const auto at_half_turn = [&](const Expr &expr) { return is_zero(SymEngine::subs(expr, {{x, half_turn.value}})); };
    const bool is_solution = at_half_turn(SymEngine::sub(lhs, rhs))
        && std::none_of(denominators.begin(), denominators.end(), at_half_turn);
    if (trace != nullptr) {
        auto after = family_str(x->get_name(), half_turn, k);
        if (!is_solution) {
            after.replace(after.find('='), 1, "!=");
        }
        trace->add("check_half_turn", equation_str(lhs, rhs), after, true);
    }
    if (is_solution) {
        found.push_back(half_turn);
    }
    return all_found();
}

// Turns an equation in several functions or angles into simpler ones.
std::vector<RootFamily> families_of_mixed(
    const Expr &lhs,
    const Expr &rhs,
    std::vector<Expr> denominators,
    const Var &x,
    StepTrace *trace
)
{
    const auto zero_form = SymEngine::sub(lhs, rhs);
    SymEngine::set_basic atoms;
    collect_trigonometric(zero_form, x, atoms);
    const auto argument = (*atoms.begin())->get_args().front();
    const bool shared = have_angle(atoms, argument);
    SymEngine::map_basic_basic hidden;
    SymEngine::map_basic_basic as_quotient;
    for (const auto &atom : atoms) {
        hidden[atom] = SymEngine::one;
        if (SymEngine::is_a<SymEngine::Tan>(*atom)) {
            const auto angle = atom->get_args().front();
            as_quotient[atom] = SymEngine::div(SymEngine::sin(angle), SymEngine::cos(angle));
        }
    }
    if (SymEngine::has_symbol(*SymEngine::subs(zero_form, hidden), *x)) {
        throw SymEngine::NotImplementedError(
            x->get_name() + " appears outside sin, cos and tan; math_sdk_solve_numeric finds its roots"
        );
    }

    // sin(3*x)*cos(2*x) = 0 would be a polynomial of degree 5 in one angle.
    const bool is_whole = std::none_of(denominators.begin(), denominators.end(), [&](const auto &each) {
        return SymEngine::has_symbol(*each, *x);
    });
    if (shared || is_whole) {
        if (const auto families = families_of_product(lhs, rhs, denominators, x, trace)) {
            return *families;
        }
    }

    const auto rewritten = [&](const std::string &rule, const SymEngine::map_basic_basic &replacements) {
        const auto in_new = [&](const Expr &expr) -> Expr {
            const auto out = SymEngine::subs(expr, replacements);
            return SymEngine::eq(*out, *expr) ? expr : SymEngine::expand(out);
        };
        std::transform(denominators.begin(), denominators.end(), denominators.begin(), in_new);
        if (trace != nullptr) {
            trace->add(rule, equation_str(lhs, rhs), equation_str(in_new(lhs), in_new(rhs)), true);
        }
        return families_of(in_new(lhs), in_new(rhs), denominators, x, trace);
    };
    if (!as_quotient.empty()) {
        return rewritten("tangent_identity", as_quotient);
    }
    if (!shared) {
        const auto in_single = in_single_angle(zero_form, x);
        if (in_single.empty()) {
            throw SymEngine::NotImplementedError(
                "every sin, cos and tan must have the same argument a*" + x->get_name() + " + b, with a rational"
            );
        }
        return rewritten("multiple_angle_identity", in_single);
    }

    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(zero_form, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    if (SymEngine::has_symbol(*denominator, *x)) {
        const auto cleared = SymEngine::expand(numerator);
        if (trace != nullptr) {
            const auto moved = str(zero_form) + " = 0";
            if (!SymEngine::eq(*rhs, *SymEngine::zero)) {
                trace->add("move_terms", equation_str(lhs, rhs), moved, true);
            }
            trace->add("clear_denominators", moved, str(cleared) + " = 0", true);
        }
        denominators.push_back(denominator);
        return families_of(cleared, SymEngine::zero, denominators, x, trace);
    }
    if (const auto wave = as_wave(zero_form, x)) {
        return families_of_wave(*wave, lhs, rhs, denominators, x, trace);
    }
    return families_of_polynomial(argument, lhs, rhs, denominators, x, trace);
}

bool is_trigonometric(const Expr &expr)
{
    return SymEngine::is_a<SymEngine::Sin>(*expr) || SymEngine::is_a<SymEngine::Cos>(*expr)
        || SymEngine::is_a<SymEngine::Tan>(*expr);
}

// The outermost expressions that keep the equation from being a polynomial in
// sin, cos and tan: sqrt(sin(x)), abs(cos(x)), 2**sin(x), log(tan(x)).
void collect_wrappers(const Expr &expr, const Var &x, SymEngine::set_basic &wrappers)
{
    SymEngine::set_basic inside;
    for (const auto &arg : expr->get_args()) {
        collect_trigonometric(arg, x, inside);
    }
    if (inside.empty()) {
        return;
    }
    if (SymEngine::is_a<SymEngine::Add>(*expr) || SymEngine::is_a<SymEngine::Mul>(*expr)
        || (SymEngine::is_a<SymEngine::Pow>(*expr) && SymEngine::is_a<SymEngine::Integer>(*expr->get_args().back()))) {
        for (const auto &arg : expr->get_args()) {
            collect_wrappers(arg, x, wrappers);
        }
    } else {
        wrappers.insert(expr);
    }
}

bool collect_slopes(const Expr &expr, const Var &x, std::vector<Expr> &slopes)
{
    if (!SymEngine::has_symbol(*expr, *x)) {
        return true;
    }
    Expr slope;
    Expr offset;
    if (is_trigonometric(expr) && linear_in(expr->get_args().front(), x, slope, offset)) {
        slopes.push_back(slope);
        return true;
    }
    const auto args = expr->get_args();
    return !args.empty()
        && std::all_of(args.begin(), args.end(), [&](const auto &arg) { return collect_slopes(arg, x, slopes); });
}

} // namespace

Expr common_period(const std::vector<Expr> &exprs, const Var &x)
{
    std::vector<Expr> slopes;
    for (const auto &expr : exprs) {
        if (!collect_slopes(expr, x, slopes)) {
            return Expr();
        }
    }
    if (slopes.empty()) {
        return Expr();
    }
    auto numerators = SymEngine::integer(0);
    auto denominators = SymEngine::integer(1);
    for (const auto &slope : slopes) {
        const auto ratio = SymEngine::div(slope, slopes.front());
        if (!SymEngine::is_a<SymEngine::Integer>(*ratio) && !SymEngine::is_a<SymEngine::Rational>(*ratio)) {
            return Expr();
        }
        Expr numerator;
        Expr denominator;
        SymEngine::as_numer_denom(ratio, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        numerators = SymEngine::gcd(*numerators, SymEngine::down_cast<const SymEngine::Integer &>(*numerator));
        denominators = SymEngine::lcm(*denominators, SymEngine::down_cast<const SymEngine::Integer &>(*denominator));
    }
    const auto turn = SymEngine::div(SymEngine::mul({SymEngine::integer(2), denominators, SymEngine::pi}), numerators);
    const auto period = SymEngine::div(turn, slopes.front());
    return SymEngine::could_extract_minus(*period) ? SymEngine::neg(period) : period;
}

namespace
{

// Only the solutions where something with that period holds.
std::vector<RootFamily> those_where(
    const std::function<bool(const Expr &)> &holds,
    const Expr &period,
    const std::vector<RootFamily> &families
)
{
    std::vector<RootFamily> valid;
    bool all_valid = true;
    for (const auto &family : families) {
        Expr numerator;
        Expr denominator;
        SymEngine::as_numer_denom(
            SymEngine::div(family.period, period), SymEngine::outArg(numerator), SymEngine::outArg(denominator)
        );
        const auto count = SymEngine::down_cast<const SymEngine::Integer &>(*denominator).as_int();
        const auto whole = SymEngine::mul(denominator, family.period);
        for (long i = 0; i < count; ++i) {
            const auto shift = SymEngine::mul(SymEngine::integer(i), family.period);
            const auto value = reduced(SymEngine::add(family.value, shift), whole);
            if (holds(value)) {
                valid.push_back({value, whole});
            } else {
                all_valid = false;
            }
        }
    }
    return all_valid ? families : joined(valid);
}

// Without the solutions that raising both sides to a power, or removing a
// logarithm, adds to the ones of lhs = rhs.
std::vector<RootFamily> checked(
    const std::vector<RootFamily> &families,
    const Expr &lhs,
    const Expr &rhs,
    const Var &x,
    StepTrace *trace
)
{
    const auto zero_form = SymEngine::sub(lhs, rhs);
    const auto valid = those_where(
        [&](const Expr &value) { return is_zero_at(zero_form, x, value); }, common_period({zero_form}, x), families
    );
    const auto before = families_str(families, x);
    const auto after = families_str(valid, x);
    if (trace != nullptr && before != after) {
        trace->add("check_solutions", before, after, true);
    }
    return valid;
}

// What is typed besides denominators, which the solutions already avoid.
std::vector<Expr> conditions_of(const TypedDomain &domain, const Var &x)
{
    std::vector<Expr> all;
    for (const auto *part : {&domain.radicands, &domain.logarithms, &domain.poles, &domain.others}) {
        std::copy_if(part->begin(), part->end(), std::back_inserter(all), [&](const auto &each) {
            return SymEngine::has_symbol(*each, *x);
        });
    }
    return all;
}

// Without the solutions where something cancelled while parsing has no value, as
// sqrt(cos(x)) in sin(x) + sqrt(cos(x)) - sqrt(cos(x)) = 1/2.
std::vector<RootFamily> defined(
    const std::vector<RootFamily> &families,
    const TypedDomain &domain,
    const std::string &equation,
    const Var &x,
    StepTrace *trace
)
{
    const auto conditions = conditions_of(domain, x);
    if (conditions.empty() || families.empty()) {
        return families;
    }
    const auto period = common_period(conditions, x);
    if (period.is_null()) {
        throw SymEngine::NotImplementedError("the domain of the equation does not repeat");
    }
    const auto valid = those_where([&](const Expr &value) { return is_defined_at(domain, x, value); }, period, families);
    const auto before = families_str(families, x);
    const auto after = families_str(valid, x);
    if (trace != nullptr && before != after) {
        trace_cancelled_domain(equation, x, *trace);
        trace->add("check_solutions", before, after, true);
    }
    return valid;
}

// The solutions of an equation that has sin, cos or tan inside a root, an
// absolute value, an exponent or a logarithm. Nothing for any other equation.
std::optional<std::vector<RootFamily>> families_of_wrapped(
    const Expr &lhs,
    const Expr &rhs,
    std::vector<Expr> denominators,
    const Var &x,
    StepTrace *trace
)
{
    const auto zero_form = SymEngine::sub(lhs, rhs);
    SymEngine::set_basic wrappers;
    collect_wrappers(zero_form, x, wrappers);
    if (wrappers.empty()) {
        return std::nullopt;
    }
    if (common_period({zero_form}, x).is_null()) {
        throw SymEngine::NotImplementedError(
            x->get_name() + " appears outside sin, cos and tan; math_sdk_solve_numeric finds its roots"
        );
    }
    const auto solutions_of = [&](const Equations &equations) {
        std::vector<RootFamily> found;
        for (const auto &[left, right] : equations) {
            const auto families = families_of(left, right, denominators, x, trace);
            found.insert(found.end(), families.begin(), families.end());
        }
        const auto families = joined(found);
        const auto before = families_str(found, x);
        const auto after = families_str(families, x);
        if (trace != nullptr && before != after) {
            trace->add("simplify_families", before, after, true);
        }
        return checked(families, lhs, rhs, x, trace);
    };

    if (const auto equations = equal_powers(lhs, rhs, wrappers, x, true, trace)) {
        return solutions_of(*equations);
    }
    if (const auto families = families_of_product(lhs, rhs, denominators, x, trace)) {
        return checked(*families, lhs, rhs, x, trace);
    }
    if (const auto equations = simpler_equations(lhs, rhs, wrappers, denominators, x, false, trace)) {
        return solutions_of(*equations);
    }
    throw SymEngine::NotImplementedError("the equation must be polynomial in sin, cos and tan");
}

// Not for tan(x), log(sin(x)) or 1/sin(x), which have no largest value.
bool is_bounded(const Expr &expr, const Var &x)
{
    if (!SymEngine::has_symbol(*expr, *x) || SymEngine::is_a<SymEngine::Sin>(*expr) || SymEngine::is_a<SymEngine::Cos>(*expr)) {
        return true;
    }
    const auto args = expr->get_args();
    const bool grows = SymEngine::is_a<SymEngine::Tan>(*expr) || SymEngine::is_a<SymEngine::Log>(*expr)
        || (SymEngine::is_a<SymEngine::Pow>(*expr) && SymEngine::is_a_Number(*args.back())
            && SymEngine::down_cast<const SymEngine::Number &>(*args.back()).is_negative());
    return !grows && std::all_of(args.begin(), args.end(), [&](const auto &arg) { return is_bounded(arg, x); });
}

// Whether the power goes from 0 to 1 and back between two of the 1000 values that
// numeric_roots tries, as sin(x)**1000001 next to pi/2.
bool is_too_steep(const Expr &power, const Var &x, double lower, double upper)
{
    constexpr int tried = 16;
    constexpr double max_exponent = 1000;
    const auto args = power->get_args();
    const auto base = SymEngine::has_symbol(*args.front(), *x) ? std::nullopt : rough_value(args.front());
    const auto scale = base && *base > 0 ? std::abs(std::log(*base)) : 1;
    for (int k = 0; k <= tried; ++k) {
        const auto exponent = precise_value_at(args.back(), x, lower + (upper - lower) * k / tried);
        if (exponent && std::abs(*exponent) * scale > max_exponent) {
            return true;
        }
    }
    return false;
}

// Whether the angle goes around more times than 1000 values can follow, as in
// sin(1001*x) = cos(x), where most of the solutions would be missing.
bool turns_too_much(const Expr &angle, const Var &x, double lower, double upper)
{
    constexpr int tried = 64;
    constexpr double max_turns = 50;
    double turned = 0;
    std::optional<double> last;
    for (int k = 0; k <= tried; ++k) {
        const auto now = precise_value_at(angle, x, lower + (upper - lower) * k / tried);
        turned += now && last ? std::abs(*now - *last) : 0;
        last = now;
    }
    return turned > max_turns * 2 * SymEngine::eval_double(*SymEngine::pi);
}

// Every solution over one period, as decimals, for exp(sin(x)) = 2 - sin(x).
std::vector<RootFamily> numeric_families(
    const Expr &zero_form,
    TypedDomain domain,
    const Var &x,
    const Expr &period
)
{
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(zero_form, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    domain.denominators.push_back(denominator);
    for (const auto &wave : SymEngine::atoms<SymEngine::Sin, SymEngine::Cos, SymEngine::Tan>(*zero_form)) {
        const auto angle = wave->get_args().front();
        Expr slope;
        Expr offset;
        if (SymEngine::has_symbol(*angle, *x) && !linear_in(angle, x, slope, offset) && !is_bounded(angle, x)) {
            throw SymEngine::NotImplementedError("the equation may have infinitely many solutions in one period");
        }
    }
    // Off 0, so that no simple fraction of the period is at an end or at a value
    // tried: one that f only touches is not told from rounding there.
    const auto lower = -0.0137 * SymEngine::eval_double(*period);
    const auto upper = lower + SymEngine::eval_double(*period);
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*zero_form)) {
        if (SymEngine::has_symbol(*power, *x) && is_too_steep(power, x, lower, upper)) {
            throw SymEngine::NotImplementedError("the equation has a power too large to find every solution");
        }
    }
    for (const auto &wave : SymEngine::atoms<SymEngine::Sin, SymEngine::Cos, SymEngine::Tan>(*zero_form)) {
        if (turns_too_much(wave->get_args().front(), x, lower, upper)) {
            throw SymEngine::NotImplementedError("the equation has too many solutions in one period to find them all");
        }
    }
    std::vector<RootFamily> families;
    const auto keep = [&](const std::string &root) {
        const auto value = reduced(parse(root), period);
        families.push_back({reduced(as_multiple_of_pi(value, zero_form, x), period), period});
    };
    for (const auto &root : numeric_roots(zero_form, domain, x, lower, upper)) {
        keep(root);
    }
    // sqrt(sin(x)) has no value to the left of 0, so it does not change sign.
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*zero_form)) {
        if (!is_root_of(power, x)) {
            continue;
        }
        try {
            for (const auto &root : numeric_roots(power->get_args().front(), domain, x, lower, upper)) {
                if (is_zero_at(zero_form, x, parse(root))) {
                    keep(root);
                }
            }
        } catch (const SymEngine::NotImplementedError &) {
        }
    }
    return joined(families);
}

std::vector<RootFamily> families_of(
    const Expr &lhs,
    const Expr &rhs,
    const std::vector<Expr> &denominators,
    const Var &x,
    StepTrace *trace
)
{
    const auto zero_form = SymEngine::sub(lhs, rhs);
    const auto every_value = "every value of " + x->get_name() + " is a solution";
    const auto sum = SymEngine::expand(zero_form);
    const auto expanded = without_hidden_zeros(sum, x);
    if (SymEngine::eq(*expanded, *SymEngine::zero)) {
        throw SymEngine::NotImplementedError(every_value);
    }
    if (SymEngine::free_symbols(*expanded).empty()) {
        if (trace != nullptr) {
            trace->add("contradiction", equation_str(lhs, rhs), "EmptySet", true);
        }
        return {};
    }
    if (SymEngine::free_symbols(*zero_form).size() != 1) {
        throw SymEngine::NotImplementedError("the equation can only contain " + x->get_name());
    }
    SymEngine::set_basic atoms;
    collect_trigonometric(zero_form, x, atoms);
    if (atoms.empty()) {
        throw SymEngine::NotImplementedError("the equation has no sin, cos or tan of " + x->get_name());
    }
    // 1 + cos(x) = cos(x) + sin(x) has no cosine left.
    SymEngine::set_basic remaining;
    collect_trigonometric(expanded, x, remaining);
    if (!remaining.empty() && (remaining.size() < atoms.size() || !SymEngine::eq(*sum, *expanded))) {
        if (trace != nullptr) {
            trace->add("move_terms", equation_str(lhs, rhs), str(expanded) + " = 0", true);
        }
        return families_of(expanded, SymEngine::zero, denominators, x, trace);
    }
    if (const auto families = families_of_wrapped(lhs, rhs, denominators, x, trace)) {
        return *families;
    }
    const auto argument = (*atoms.begin())->get_args()[0];
    Expr slope;
    Expr offset;
    const bool shared = have_angle(atoms, argument);
    if (!shared) {
        return families_of_mixed(lhs, rhs, denominators, x, trace);
    }
    if (!linear_in(argument, x, slope, offset)) {
        throw SymEngine::NotImplementedError(
            "every sin, cos and tan must have the same argument a*" + x->get_name() + " + b, with a rational"
        );
    }
    long turns = 1;
    for (const auto &each : denominators) {
        turns = std::lcm(turns, turns_of(each, argument, x));
    }
    if (turns == 0) {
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
        return families_of_mixed(lhs, rhs, denominators, x, trace);
    }

    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(in_u, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    numerator = SymEngine::expand(numerator);
    if (!SymEngine::is_polynomial(*numerator, SymEngine::set_basic{u})) {
        throw SymEngine::NotImplementedError("the equation must be polynomial in one of sin, cos or tan");
    }
    if (SymEngine::eq(*numerator, *SymEngine::zero)) {
        throw SymEngine::NotImplementedError(every_value);
    }

    const auto turn = SymEngine::down_cast<const SymEngine::Number &>(*slope).is_negative()
        ? SymEngine::neg(slope)
        : slope;
    const auto full_turn = SymEngine::mul(SymEngine::integer(2), SymEngine::pi);
    const auto once = SymEngine::div(full_turn, turn);
    const auto period = SymEngine::mul(SymEngine::integer(turns), once);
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
    for (const auto &each : readable_roots(numerator, u)) {
        // 2*sqrt(2)/sqrt(8) is 1, and its decimals are more than 1.
        const auto root = in_school_form(polynomial_degree(numerator, u) == 1 ? SymEngine::expand(each) : each);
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
        } else if (is_sine_or_cosine(root)) {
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
            for (long i = 0; i < turns; ++i) {
                const auto shifted = SymEngine::add(in_x(angle).value, SymEngine::mul(SymEngine::integer(i), once));
                const auto value = as_multiple_of_pi(reduced(shifted, period), zero_form, x);
                const bool repeated = std::any_of(families.begin(), families.end(), [&](const auto &family) {
                    return is_zero(SymEngine::sub(family.value, value));
                });
                const bool undefined = std::any_of(denominators.begin(), denominators.end(), [&](const auto &each) {
                    return is_zero(SymEngine::subs(each, {{x, value}}));
                });
                undefined_somewhere = undefined_somewhere || undefined;
                if (!repeated && !undefined) {
                    families.push_back({value, period});
                }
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
        auto current = equation_str(lhs, rhs);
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

} // namespace

std::string families_str(const std::vector<RootFamily> &families, const Var &x, const SymEngine::set_basic &letters)
{
    return families_str(x->get_name(), families, integer_symbol(x, letters));
}

void replace_reciprocals(Expr &lhs, Expr &rhs, std::vector<Expr> &denominators, const Var &x, StepTrace *trace)
{
    SymEngine::map_basic_basic reciprocals;
    const auto both = SymEngine::sub(lhs, rhs);
    for (const auto &function : SymEngine::atoms<SymEngine::Sec, SymEngine::Csc, SymEngine::Cot>(*both)) {
        if (!SymEngine::has_symbol(*function, *x)) {
            continue;
        }
        const auto angle = function->get_args().front();
        const Expr sine = SymEngine::sin(angle);
        const Expr cosine = SymEngine::cos(angle);
        const auto divisor = SymEngine::is_a<SymEngine::Sec>(*function) ? cosine : sine;
        reciprocals[function] = SymEngine::div(SymEngine::is_a<SymEngine::Cot>(*function) ? cosine : Expr(SymEngine::one), divisor);
        denominators.push_back(divisor);
    }
    if (reciprocals.empty()) {
        return;
    }
    const auto before = equation_str(lhs, rhs);
    const auto in_sine_and_cosine = [&](const Expr &expr) { return SymEngine::subs(expr, reciprocals); };
    lhs = in_sine_and_cosine(lhs);
    rhs = in_sine_and_cosine(rhs);
    std::transform(denominators.begin(), denominators.end(), denominators.begin(), in_sine_and_cosine);
    if (trace != nullptr) {
        trace->add("reciprocal_identity", before, equation_str(lhs, rhs), true);
    }
}

std::optional<SingleFunction> in_single_function(
    Expr lhs,
    Expr rhs,
    std::vector<Expr> &others,
    const Var &x,
    const Var &u,
    StepTrace *trace
)
{
    static const auto s = SymEngine::symbol("__mathsdk_sine");
    static const auto c = SymEngine::symbol("__mathsdk_cosine");
    static const auto mark = SymEngine::symbol("__mathsdk_mark");
    const auto two = SymEngine::integer(2);
    const Expr one = SymEngine::one;
    const Expr zero = SymEngine::zero;
    const auto typed = SymEngine::sub(lhs, rhs);
    const auto depends = [&](const Expr &expr) { return SymEngine::has_symbol(*expr, *x); };
    const auto step = [&](const std::string &rule, const Expr &left, const Expr &right) {
        const auto before = equation_str(lhs, rhs);
        const auto after = equation_str(left, right);
        if (trace != nullptr && before != after) {
            trace->add(rule, before, after, true);
        }
        lhs = left;
        rhs = right;
    };
    const auto rewrite = [&](const std::string &rule, const SymEngine::map_basic_basic &replacements) {
        const auto in_new = [&](const Expr &expr) -> Expr {
            const auto out = SymEngine::subs(expr, replacements);
            return SymEngine::eq(*out, *expr) ? expr : SymEngine::expand(out);
        };
        std::transform(others.begin(), others.end(), others.begin(), in_new);
        step(rule, in_new(lhs), in_new(rhs));
    };
    // Every angle there is, also in what goes with the equation.
    const auto atoms_with = [&](bool with_others) {
        SymEngine::set_basic atoms;
        collect_trigonometric(SymEngine::sub(lhs, rhs), x, atoms);
        for (const auto &each : with_others ? others : std::vector<Expr>{}) {
            collect_trigonometric(each, x, atoms);
        }
        return atoms;
    };
    auto atoms = atoms_with(false);
    SymEngine::map_basic_basic hidden_atoms;
    for (const auto &atom : atoms) {
        hidden_atoms[atom] = one;
    }
    if (atoms.empty() || depends(SymEngine::subs(SymEngine::sub(lhs, rhs), hidden_atoms))) {
        return std::nullopt;
    }
    SymEngine::map_basic_basic as_quotient;
    for (const auto &atom : atoms_with(true)) {
        if (SymEngine::is_a<SymEngine::Tan>(*atom)) {
            const auto angle = atom->get_args().front();
            as_quotient[atom] = SymEngine::div(SymEngine::sin(angle), SymEngine::cos(angle));
        }
    }
    if (!as_quotient.empty()) {
        rewrite("tangent_identity", as_quotient);
    }
    for (const bool is_split : {false, true}) {
        atoms = atoms_with(true);
        if (have_angle(atoms, (*atoms.begin())->get_args().front())) {
            break;
        }
        SymEngine::map_basic_basic apart;
        for (const auto &atom : is_split ? atoms : SymEngine::set_basic{}) {
            // sin(x + a) as sin(x)*cos(a) + cos(x)*sin(a).
            const auto angle = SymEngine::expand(atom->get_args().front());
            const auto fixed = SymEngine::subs(angle, {{x, zero}});
            const auto moving = SymEngine::expand(SymEngine::sub(angle, fixed));
            apart[SymEngine::sin(atom->get_args().front())] = SymEngine::add(
                SymEngine::mul(SymEngine::sin(moving), SymEngine::cos(fixed)),
                SymEngine::mul(SymEngine::cos(moving), SymEngine::sin(fixed))
            );
            apart[SymEngine::cos(atom->get_args().front())] = SymEngine::sub(
                SymEngine::mul(SymEngine::cos(moving), SymEngine::cos(fixed)),
                SymEngine::mul(SymEngine::sin(moving), SymEngine::sin(fixed))
            );
        }
        if (is_split) {
            rewrite("angle_sum_identity", apart);
        }
        Expr all = SymEngine::sub(lhs, rhs);
        for (const auto &each : others) {
            all = SymEngine::add(all, SymEngine::mul(mark, each));
        }
        if (const auto in_single = in_single_angle(all, x); !in_single.empty()) {
            rewrite("multiple_angle_identity", in_single);
        }
    }
    atoms = atoms_with(true);
    const auto angle = (*atoms.begin())->get_args().front();
    if (!have_angle(atoms, angle)) {
        return std::nullopt;
    }

    const Expr sine = SymEngine::sin(angle);
    const Expr cosine = SymEngine::cos(angle);
    const auto hidden = [&](const Expr &expr) { return SymEngine::subs(expr, {{sine, s}, {cosine, c}}); };
    const auto shown = [&](const Expr &expr) { return SymEngine::subs(expr, {{s, sine}, {c, cosine}}); };
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(SymEngine::sub(lhs, rhs), SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    if (depends(denominator)) {
        step("clear_denominators", SymEngine::expand(numerator), zero);
    }
    if (!SymEngine::eq(*SymEngine::sub(lhs, rhs), *typed)) {
        // It may have a common factor now, as 2*sin(x)*cos(x) = a*cos(x) does.
        return SingleFunction{Expr(), lhs, rhs, Expr(), Expr(), Expr()};
    }
    const auto g = SymEngine::expand(hidden(SymEngine::sub(lhs, rhs)));
    if (depends(g) || !SymEngine::is_polynomial(*g, {s, c})) {
        return std::nullopt;
    }
    if (equivalent(g, zero)) {
        return SingleFunction{sine, zero, zero, Expr(), Expr(), Expr()};
    }

    for (const auto &[kept, rewritten] : {std::pair{cosine, sine}, std::pair{sine, cosine}}) {
        const auto same = SymEngine::symbol("__mathsdk_kept");
        if (depends(in_one_function(SymEngine::sub(lhs, rhs), kept, rewritten, same))) {
            continue;
        }
        const auto in_kept = [&, &kept = kept, &rewritten = rewritten](const Expr &expr) {
            return SymEngine::subs(in_one_function(expr, kept, rewritten, same), {{same, kept}});
        };
        step("pythagorean_identity", in_kept(lhs), in_kept(rhs));
        return SingleFunction{kept, lhs, rhs, Expr(), Expr(), Expr()};
    }

    Expr lowest = zero;
    const auto by_sine = coefficients_of(g, s);
    for (std::size_t power = 0; power < by_sine.size(); ++power) {
        const auto squares = SymEngine::pow(
            SymEngine::sub(one, SymEngine::pow(c, two)), SymEngine::integer(static_cast<long>(power / 2))
        );
        lowest = SymEngine::add(lowest, SymEngine::mul({by_sine[power], squares, power % 2 == 0 ? one : Expr(s)}));
    }
    lowest = SymEngine::expand(lowest);

    if (std::none_of(others.begin(), others.end(), depends)) {
        const auto wave = as_wave(SymEngine::sub(lhs, rhs), x);
        if (wave && !SymEngine::eq(*wave->constant, *zero)) {
            const auto [shifted, value] = single_wave(*wave, lhs, rhs, trace);
            return SingleFunction{shifted, shifted, value, Expr(), Expr(), Expr()};
        }
        const auto product = SymEngine::diff(SymEngine::diff(lowest, s), c);
        const auto number = SymEngine::expand(SymEngine::sub(lowest, SymEngine::mul({product, s, c})));
        if (SymEngine::free_symbols(*SymEngine::add(product, number)).count(s) == 0 && !SymEngine::has_symbol(*product, *c)
            && !SymEngine::has_symbol(*number, *c)) {
            if (!SymEngine::eq(*g, *lowest)) {
                step("pythagorean_identity", shown(lowest), zero);
            }
            const auto doubled = SymEngine::sin(SymEngine::expand(SymEngine::mul(two, angle)));
            step("double_angle_identity", SymEngine::mul(SymEngine::div(product, two), doubled), SymEngine::neg(number));
            return SingleFunction{doubled, lhs, rhs, Expr(), Expr(), Expr()};
        }
    }

    const auto even = raised(lowest, s, c, SymEngine::add(SymEngine::pow(s, two), SymEngine::pow(c, two)), 2);
    if (!even.is_null()) {
        if (!SymEngine::eq(*g, *even)) {
            step("pythagorean_identity", shown(even), zero);
        }
        const Expr tangent = SymEngine::tan(angle);
        const auto in_tangent = SymEngine::subs(even, {{s, tangent}, {c, one}});
        const auto power = static_cast<long>(by_total_degree(even, s, c).size()) - 1;
        if (trace != nullptr) {
            trace->operation(
                "divide_by_cosine", equation_str(lhs, rhs), equation_str(in_tangent, zero),
                str(SymEngine::pow(cosine, SymEngine::integer(power)))
            );
        }
        return SingleFunction{tangent, in_tangent, zero, cosine, zero, SymEngine::subs(even, {{s, one}, {c, zero}})};
    }

    for (const int sign : {1, -1}) {
        const auto whole = in_sum(g, s, c, sign, u);
        if (whole.is_null() || std::any_of(others.begin(), others.end(), depends)) {
            continue;
        }
        const Expr sum = SymEngine::add(sine, SymEngine::mul(SymEngine::integer(sign), cosine));
        step("sum_and_product_identity", SymEngine::subs(whole, {{u, sum}}), zero);
        return SingleFunction{sum, whole, zero, Expr(), Expr(), Expr()};
    }

    const Expr tangent = SymEngine::tan(SymEngine::expand(SymEngine::div(angle, two)));
    const auto over = SymEngine::add(one, SymEngine::pow(tangent, two));
    const auto twice = SymEngine::mul(two, tangent);
    const auto rest = SymEngine::sub(one, SymEngine::pow(tangent, two));
    const auto in_half = [&](const Expr &expr) {
        return SymEngine::subs(hidden(expr), {{s, SymEngine::div(twice, over)}, {c, SymEngine::div(rest, over)}});
    };
    step("half_angle_identity", in_half(lhs), in_half(rhs));
    std::transform(others.begin(), others.end(), others.begin(), in_half);
    const auto leading = SymEngine::expand(SymEngine::subs(lowest, {{s, zero}, {c, SymEngine::minus_one}}));
    const auto sign = starts_negative(leading) ? Expr(SymEngine::minus_one) : one;
    const auto cleared = SymEngine::expand(SymEngine::mul(
        sign, SymEngine::subs(raised(lowest, s, c, u, 1), {{s, twice}, {c, rest}, {u, over}})
    ));
    step("clear_denominators", cleared, zero);
    return SingleFunction{tangent, cleared, zero, cosine, SymEngine::minus_one, leading};
}

std::vector<RootFamily> trigonometric_families(
    const std::string &equation,
    TypedDomain domain,
    const Var &x,
    StepTrace *trace
)
{
    auto &denominators = domain.denominators;
    const auto typed = sides(equation);
    // sqrt(12) - 2*sqrt(3) is only 0 once both are written the same way.
    auto lhs = in_school_form(typed.first);
    auto rhs = in_school_form(typed.second);
    std::transform(denominators.begin(), denominators.end(), denominators.begin(), in_school_form);
    replace_reciprocals(lhs, rhs, denominators, x, trace);
    const auto zero_form = SymEngine::sub(lhs, rhs);
    SymEngine::set_basic atoms;
    collect_trigonometric(zero_form, x, atoms);
    for (const auto &atom : atoms) {
        // tan(x)*cos(x) = 0 is not true where the cosine is zero.
        if (atoms.size() > 1 && SymEngine::is_a<SymEngine::Tan>(*atom)) {
            denominators.push_back(SymEngine::cos(atom->get_args().front()));
        }
    }
    denominators = distinct_roots(denominators);
    if (trace != nullptr) {
        trace_real_domain(lhs, rhs, denominators, x, *trace);
    }
    const auto start = trace == nullptr ? 0 : trace->size();
    try {
        return defined(families_of(lhs, rhs, denominators, x, trace), domain, equation, x, trace);
    } catch (const SymEngine::NotImplementedError &) {
        auto parts = conditions_of(domain, x);
        parts.insert(parts.end(), denominators.begin(), denominators.end());
        parts.push_back(zero_form);
        const auto period = common_period(parts, x);
        if (period.is_null() || atoms.empty() || SymEngine::free_symbols(*zero_form).size() != 1) {
            throw;
        }
        bool is_identity = true;
        for (int value = 1; value <= 8; ++value) {
            is_identity = is_identity && is_zero_at(zero_form, x, SymEngine::integer(value));
        }
        if (is_identity) {
            throw SymEngine::NotImplementedError("every value of " + x->get_name() + " is a solution");
        }
        const auto families = numeric_families(zero_form, domain, x, period);
        if (trace != nullptr) {
            trace->truncate(start);
            trace->add("numeric_search", equation_str(lhs, rhs), families_str(families, x), true);
        }
        return families;
    }
}

} // namespace mathsdk
