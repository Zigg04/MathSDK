#include "parametric_equations.h"
#include "wrapped_equations.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <numeric>
#include <tuple>

#include <symengine/add.h>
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
namespace
{

enum class Relation { not_negative, positive, zero, nonzero };

struct Condition
{
    Expr value;
    Relation relation;
};

using Conditions = std::vector<Condition>;

// With a period, value + k*period for any integer k.
struct Found
{
    Expr value;
    Conditions conditions;
    Expr period;
};

// A root of a quartic is one function with these arguments, so that what is done
// to it, such as its square, does not write its long formula again. The names
// are constants there, for the only symbols to be the letters.
enum class Named
{
    formula,
    // The formula with m, whose definition is another argument.
    in_name,
    name,
    definition,
    // It is a root of this one in `unknown_name`.
    polynomial,
    // Where this is 0 the formula may change from a root to another.
    breaks,
};

constexpr char named_root[] = "__mathsdk_root";
constexpr char unknown_name[] = "__mathsdk_unknown";

Expr argument(const Expr &root, Named which)
{
    return root->get_args()[static_cast<std::size_t>(which)];
}

bool is_named_root(const Expr &expr)
{
    return SymEngine::is_a<SymEngine::FunctionSymbol>(*expr)
        && SymEngine::down_cast<const SymEngine::FunctionSymbol &>(*expr).get_name() == named_root;
}

// Null when there is none.
Expr named_root_in(const Expr &expr)
{
    for (const auto &each : SymEngine::atoms<SymEngine::FunctionSymbol>(*expr)) {
        if (is_named_root(each)) {
            return each;
        }
    }
    return Expr();
}

Expr in_full(Expr expr)
{
    for (auto root = named_root_in(expr); !root.is_null(); root = named_root_in(expr)) {
        expr = expr->xreplace({{root, argument(root, Named::formula)}});
    }
    return expr;
}

Expr in_symbols(const Expr &expr)
{
    SymEngine::map_basic_basic symbols;
    for (const auto &each : SymEngine::atoms<SymEngine::Constant>(*expr)) {
        const auto &name = SymEngine::down_cast<const SymEngine::Constant &>(*each).get_name();
        if (!SymEngine::eq(*each, *SymEngine::pi) && !SymEngine::eq(*each, *SymEngine::E)) {
            symbols[each] = SymEngine::symbol(name);
        }
    }
    return symbols.empty() ? expr : expr->xreplace(symbols);
}

Expr in_short(Expr expr)
{
    for (auto root = named_root_in(expr); !root.is_null(); root = named_root_in(expr)) {
        expr = expr->xreplace({{root, in_symbols(argument(root, Named::in_name))}});
    }
    return expr;
}

std::string str(const Expr &expr)
{
    return mathsdk::str(in_short(expr));
}

std::string ordered(const Expr &expr, const Var &x)
{
    return mathsdk::ordered(in_short(expr), x);
}

std::string equation_str(const Expr &lhs, const Expr &rhs)
{
    return mathsdk::equation_str(in_short(lhs), in_short(rhs));
}

std::string equations_str(Equations equations)
{
    for (auto &[lhs, rhs] : equations) {
        lhs = in_short(lhs);
        rhs = in_short(rhs);
    }
    Equations distinct;
    for (const auto &each : equations) {
        const bool is_new = std::none_of(distinct.begin(), distinct.end(), [&](const auto &other) {
            return SymEngine::eq(*each.first, *other.first) && SymEngine::eq(*each.second, *other.second);
        });
        if (is_new) {
            distinct.push_back(each);
        }
    }
    return mathsdk::equations_str(distinct);
}

std::vector<Expr> in_short(const std::vector<Expr> &values)
{
    std::vector<Expr> distinct;
    for (const auto &each : values) {
        const auto value = in_short(each);
        if (std::none_of(distinct.begin(), distinct.end(), [&](const auto &other) { return SymEngine::eq(*value, *other); })) {
            distinct.push_back(value);
        }
    }
    return distinct;
}

std::string roots_str(const Var &x, const std::vector<Expr> &roots)
{
    return mathsdk::roots_str(x, in_short(roots));
}

// Whether a and b have different values for some values of their letters, which
// takes much less than simplifying a - b. With `real_together`, also when only
// one of them is a real number.
bool are_apart(const Expr &a, const Expr &b, bool real_together)
{
    const auto letters = SymEngine::free_symbols(*SymEngine::sub(a, b));
    for (const auto &[first, step] : {std::pair{37L, 49L}, std::pair{-185L, 312L}, std::pair{-723L, -118L}, std::pair{461L, -977L}}) {
        SymEngine::map_basic_basic place;
        for (const auto &letter : letters) {
            place[letter] = SymEngine::rational(first + step * static_cast<long>(place.size()), 100);
        }
        const auto at_place = [&](const Expr &expr) -> std::optional<double> {
            try {
                return rough_value(SymEngine::subs(expr, place));
            } catch (const SymEngine::SymEngineException &) {
                return std::nullopt;
            }
        };
        const auto left = at_place(a);
        const auto right = at_place(b);
        if (left && right ? std::abs(*left - *right) > 1e-6 * (1 + std::abs(*left) + std::abs(*right)) : real_together && (left || right)) {
            return true;
        }
    }
    return false;
}

bool equivalent(const Expr &a, const Expr &b)
{
    const auto left = in_full(a);
    const auto right = in_full(b);
    return !are_apart(left, right, !named_root_in(a).is_null() || !named_root_in(b).is_null()) && mathsdk::equivalent(left, right);
}

bool is_zero_to_100_digits(const Expr &value)
{
    return mathsdk::is_zero_to_100_digits(in_full(value));
}

[[noreturn]] void unsupported(const std::string &reason)
{
    throw SymEngine::NotImplementedError(reason);
}

// sin(3*x) = -a*cos(a - x) takes 45000 characters, and x**3 + a*x**2 + b*x + c = 0 1100.
void check_length(const std::string &formula)
{
    if (formula.size() > 2000) {
        unsupported("the formula of the solutions is too long to be read");
    }
}

bool has_letters(const Expr &expr)
{
    return !SymEngine::free_symbols(*expr).empty();
}

std::vector<Var> letters_of(const Expr &expr)
{
    std::vector<Var> letters;
    for (const auto &each : SymEngine::free_symbols(*expr)) {
        letters.push_back(SymEngine::rcp_static_cast<const SymEngine::Symbol>(each));
    }
    std::sort(letters.begin(), letters.end(), [](const auto &a, const auto &b) { return a->get_name() < b->get_name(); });
    return letters;
}

bool holds(int sign, Relation relation)
{
    switch (relation) {
    case Relation::not_negative:
        return sign >= 0;
    case Relation::positive:
        return sign > 0;
    case Relation::zero:
        return sign == 0;
    default:
        return sign != 0;
    }
}

// Not when the constant is not real.
bool holds(const Condition &condition)
{
    static const auto unused = SymEngine::symbol("__mathsdk_none");
    const auto sign = sign_near(in_full(condition.value), unused, {SymEngine::zero});
    return sign && holds(*sign, condition.relation);
}

// 4 for 4*a**2 - 8*b and 1/2 for a/2 + 1: what is left has whole coefficients
// without a common divisor.
Expr numeric_content(const Expr &expr)
{
    SymEngine::vec_basic coefficients;
    if (SymEngine::is_a<SymEngine::Add>(*expr)) {
        const auto &sum = SymEngine::down_cast<const SymEngine::Add &>(*expr);
        coefficients.push_back(sum.get_coef());
        for (const auto &term : sum.get_dict()) {
            coefficients.push_back(term.second);
        }
    } else if (SymEngine::is_a<SymEngine::Mul>(*expr)) {
        coefficients.push_back(SymEngine::down_cast<const SymEngine::Mul &>(*expr).get_coef());
    } else if (SymEngine::is_a_Number(*expr)) {
        coefficients.push_back(expr);
    }
    auto top = SymEngine::integer(0);
    auto bottom = SymEngine::integer(1);
    for (const auto &each : coefficients) {
        if (SymEngine::is_a<SymEngine::Integer>(*each)) {
            top = SymEngine::gcd(*top, SymEngine::down_cast<const SymEngine::Integer &>(*each));
        } else if (SymEngine::is_a<SymEngine::Rational>(*each)) {
            const auto &fraction = SymEngine::down_cast<const SymEngine::Rational &>(*each);
            top = SymEngine::gcd(*top, *fraction.get_num());
            bottom = SymEngine::lcm(*bottom, *fraction.get_den());
        } else {
            return SymEngine::one;
        }
    }
    return top->is_zero() ? Expr(SymEngine::one) : SymEngine::div(top, bottom);
}

// 2 for a**2*b - a**3.
long lowest_power(const Expr &expr, const Var &letter)
{
    std::optional<long> lowest;
    for (const auto &term : SymEngine::is_a<SymEngine::Add>(*expr) ? expr->get_args() : SymEngine::vec_basic{expr}) {
        long power = 0;
        for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*term) ? term->get_args() : SymEngine::vec_basic{term}) {
            const auto args = factor->get_args();
            if (SymEngine::eq(*factor, *letter)) {
                power = 1;
            } else if (SymEngine::is_a<SymEngine::Pow>(*factor) && SymEngine::eq(*args.front(), *letter)
                       && SymEngine::is_a<SymEngine::Integer>(*args.back())) {
                power = SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).as_int();
            }
        }
        lowest = std::min(lowest.value_or(power), power);
    }
    return std::max(0L, *lowest);
}

// 2*a**2 for the cubic root of 8*a**6. For an even root it may be the negative one.
Expr exact_root(const Expr &power, long n)
{
    Expr root = SymEngine::one;
    for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*power) ? power->get_args() : SymEngine::vec_basic{power}) {
        const auto args = factor->get_args();
        if (SymEngine::is_a_Number(*factor)) {
            const bool is_opposite = n % 2 != 0 && SymEngine::down_cast<const SymEngine::Number &>(*factor).is_negative();
            const auto size = SymEngine::pow(is_opposite ? SymEngine::neg(factor) : factor, SymEngine::div(SymEngine::one, SymEngine::integer(n)));
            root = SymEngine::mul(root, is_opposite ? SymEngine::neg(size) : size);
        } else if (SymEngine::is_a<SymEngine::Pow>(*factor) && SymEngine::is_a<SymEngine::Integer>(*args.back())
                   && SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).as_int() % n == 0) {
            root = SymEngine::mul(root, SymEngine::pow(args.front(), SymEngine::div(args.back(), SymEngine::integer(n))));
        } else {
            return SymEngine::pow(power, SymEngine::div(SymEngine::one, SymEngine::integer(n)));
        }
    }
    return root;
}

// The 2 in 2*sqrt(a**2 - b), for sqrt(4*a**2 - 4*b).
Expr outside_root(const Expr &radicand)
{
    const auto content = numeric_content(radicand);
    const auto square_in = [](const Expr &number) {
        long long outside = 1;
        long long inside = 1;
        split_square(number, outside, inside);
        return SymEngine::integer(SymEngine::integer_class(outside));
    };
    Expr top;
    Expr bottom;
    SymEngine::as_numer_denom(content, SymEngine::outArg(top), SymEngine::outArg(bottom));
    return SymEngine::div(square_in(top), square_in(bottom));
}

Expr common_divisor(Expr a, Expr b, const Var &letter)
{
    while (!SymEngine::eq(*b, *SymEngine::zero)) {
        const auto rest = SymEngine::expand(divide_polynomials(a, b, letter, nullptr).remainder);
        a = b;
        b = rest;
    }
    return a;
}

// (a**2 - 1)/(a - 1) as a + 1.
Expr simplest_fraction(const Expr &numerator, const Expr &denominator)
{
    auto top = SymEngine::expand(numerator);
    auto bottom = SymEngine::expand(denominator);
    for (const auto &letter : letters_of(bottom)) {
        if (!SymEngine::has_symbol(*top, *letter) || !SymEngine::is_polynomial(*top, {letter})
            || !SymEngine::is_polynomial(*bottom, {letter})) {
            continue;
        }
        try {
            const bool only_one = letters_of(SymEngine::add(top, bottom)).size() == 1;
            const auto common = only_one ? common_divisor(top, bottom, letter) : bottom;
            const auto over = divide_polynomials(top, common, letter, nullptr);
            if (SymEngine::has_symbol(*common, *letter) && SymEngine::eq(*over.remainder, *SymEngine::zero)) {
                top = SymEngine::expand(over.quotient);
                bottom = SymEngine::expand(divide_polynomials(bottom, common, letter, nullptr).quotient);
            }
        } catch (const SymEngine::NotImplementedError &) {
        }
    }
    if (!has_letters(bottom)) {
        return SymEngine::expand(SymEngine::div(top, bottom));
    }
    const auto shared = numeric_content(SymEngine::add(
        SymEngine::mul(numeric_content(top), SymEngine::symbol("__mathsdk_top")),
        SymEngine::mul(numeric_content(bottom), SymEngine::symbol("__mathsdk_bottom"))
    ));
    top = SymEngine::expand(SymEngine::div(top, shared));
    bottom = SymEngine::expand(SymEngine::div(bottom, shared));
    return starts_negative(bottom)
        ? SymEngine::div(SymEngine::expand(SymEngine::neg(top)), SymEngine::expand(SymEngine::neg(bottom)))
        : SymEngine::div(top, bottom);
}

// 1 or -1 for an expression that is never negative, or never positive, for any
// values of its letters. It is `strict` when it is never 0 either.
struct KnownSign
{
    int sign = 0;
    bool strict = false;
};

KnownSign known_sign(const Expr &expr)
{
    if (!has_letters(expr)) {
        const bool is_zero = is_zero_to_100_digits(expr);
        return {is_zero || holds({expr, Relation::positive}) ? 1 : -1, !is_zero};
    }
    const auto args = expr->get_args();
    if (SymEngine::is_a<SymEngine::Abs>(*expr)) {
        return {1, known_sign(args.front()).strict};
    }
    if (SymEngine::is_a<SymEngine::LambertW>(*expr)) {
        return known_sign(args.front());
    }
    if (is_lower_lambert(*expr)) {
        return {-1, true};
    }
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto base = known_sign(args.front());
        const bool is_even = SymEngine::is_a<SymEngine::Integer>(*args.back())
            && SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).as_integer_class() % 2 == 0;
        const bool is_even_root = SymEngine::is_a<SymEngine::Rational>(*args.back())
            && SymEngine::down_cast<const SymEngine::Rational &>(*args.back()).get_den()->as_integer_class() % 2 == 0;
        if (is_even || is_even_root || base.sign > 0) {
            return {1, base.strict};
        }
        return {};
    }
    if (SymEngine::is_a<SymEngine::Mul>(*expr)) {
        KnownSign product{1, true};
        for (const auto &arg : args) {
            const auto each = known_sign(arg);
            product = {product.sign * each.sign, product.strict && each.strict};
        }
        return product;
    }
    if (SymEngine::is_a<SymEngine::Add>(*expr)) {
        KnownSign sum{known_sign(args.front()).sign, false};
        for (const auto &arg : args) {
            const auto each = known_sign(arg);
            sum = {each.sign == sum.sign ? sum.sign : 0, sum.strict || each.strict};
        }
        if (sum.sign != 0) {
            return sum;
        }
        return !square_root_of(expr).is_null()                                 ? KnownSign{1, false}
            : !square_root_of(SymEngine::expand(SymEngine::neg(expr))).is_null() ? KnownSign{-1, false}
                                                                                 : KnownSign{};
    }
    return {};
}

// What the condition is without knowing the letters, or nothing.
std::optional<bool> known(const Condition &condition)
{
    if (!has_letters(condition.value)) {
        return holds(condition);
    }
    const auto [sign, strict] = known_sign(condition.value);
    if (sign == 0) {
        return std::nullopt;
    }
    if (condition.relation == Relation::not_negative) {
        return sign > 0 ? std::optional(true) : strict ? std::optional(false) : std::nullopt;
    }
    if (condition.relation == Relation::positive && sign < 0) {
        return false;
    }
    return strict ? std::optional(condition.relation != Relation::zero) : std::nullopt;
}

// The letters of a function, for another one to have the same.
SymEngine::vec_basic letters_as_arguments(const Expr &expr)
{
    const auto letters = letters_of(expr);
    return {letters.begin(), letters.end()};
}

std::string condition_str(const Expr &left, const std::string &relation, const Expr &right)
{
    return str(left) + " " + relation + " " + str(right);
}

std::string condition_str(const Condition &condition)
{
    auto value = SymEngine::expand(SymEngine::div(condition.value, numeric_content(condition.value)));
    if (condition.relation == Relation::zero || condition.relation == Relation::nonzero) {
        const bool is_opposite = starts_negative(value) || (!SymEngine::is_a<SymEngine::Add>(*value) && SymEngine::could_extract_minus(*value));
        value = is_opposite ? SymEngine::expand(SymEngine::neg(value)) : value;
    }
    const auto relation = condition.relation == Relation::not_negative ? ">="
        : condition.relation == Relation::positive                    ? ">"
        : condition.relation == Relation::zero                        ? "="
                                                                      : "!=";
    return condition_str(value, relation, SymEngine::zero);
}

// 2*2**(1/3) for 4**(2/3).
Expr with_small_roots(const Expr &expr)
{
    constexpr long largest = 1000000;
    SymEngine::map_basic_basic simpler;
    for (const auto &root : SymEngine::atoms<SymEngine::Pow>(*expr)) {
        const auto args = root->get_args();
        long long base = 0;
        if (!small_integer(args.front(), base) || base < 2 || !SymEngine::is_a<SymEngine::Rational>(*args.back())) {
            continue;
        }
        Expr top;
        Expr bottom;
        SymEngine::as_numer_denom(args.back(), SymEngine::outArg(top), SymEngine::outArg(bottom));
        long long inside = 0;
        long long index = 0;
        if (!small_integer(SymEngine::pow(args.front(), top), inside) || !small_integer(bottom, index) || inside > largest) {
            continue;
        }
        long outside = 1;
        for (long factor = 2; std::pow(factor, index) <= static_cast<double>(inside); ++factor) {
            const auto power = static_cast<long long>(std::llround(std::pow(factor, index)));
            for (; inside % power == 0; inside /= power) {
                outside *= factor;
            }
        }
        simpler[root] = SymEngine::mul(
            SymEngine::integer(outside), SymEngine::pow(SymEngine::integer(static_cast<long>(inside)), SymEngine::div(SymEngine::one, bottom))
        );
    }
    return simpler.empty() ? expr : expr->xreplace(simpler);
}

// Whether it has something like sin(a), which cos(acos(a)/3) is not.
bool repeats(const Expr &expr)
{
    if (SymEngine::is_a_sub<SymEngine::TrigFunction>(*expr)) {
        const auto angle = expr->get_args().front();
        SymEngine::map_basic_basic bounded;
        for (const auto &inverse : SymEngine::atoms<SymEngine::ASin, SymEngine::ACos, SymEngine::ATan>(*angle)) {
            bounded[inverse] = SymEngine::zero;
        }
        return has_letters(angle->xreplace(bounded));
    }
    const auto args = expr->get_args();
    return std::any_of(args.begin(), args.end(), repeats);
}

// The numbers where the polynomials in y have a common root, as a polynomial in
// the letters that is 0 there.
Expr resultant(const Expr &p, const Expr &q, const Var &y)
{
    const auto of_p = coefficients_of(p, y);
    const auto of_q = coefficients_of(q, y);
    const auto size = static_cast<unsigned>(of_p.size() + of_q.size() - 2);
    SymEngine::DenseMatrix rows(size, size);
    for (unsigned row = 0; row < size; ++row) {
        const bool is_first = row < of_q.size() - 1;
        const auto &coefficients = is_first ? of_p : of_q;
        const auto shift = is_first ? row : row - static_cast<unsigned>(of_q.size() - 1);
        for (unsigned column = 0; column < size; ++column) {
            const bool is_inside = column >= shift && column - shift < coefficients.size();
            rows.set(row, column, is_inside ? coefficients[column - shift] : Expr(SymEngine::zero));
        }
    }
    return SymEngine::expand(SymEngine::det_berkowitz(rows));
}

Expr without_squares(const Expr &expr, int times = 2);
std::pair<Expr, Expr> fraction_of(const Expr &expr);

// The zeros for one letter, and where it may change without being 0. A root of a
// polynomial in the letter is not searched: its values are in a resultant.
RealZeros zeros_in_letter(const Expr &expr, const Var &letter)
{
    const auto root = named_root_in(expr);
    if (root.is_null()) {
        return zeros_and_breakpoints(expr, letter);
    }
    static const auto y = SymEngine::symbol(unknown_name);
    const auto [top, bottom] = fraction_of(expr->xreplace({{root, y}}));
    const auto is_simple = [&](const Expr &part) { return named_root_in(part).is_null() && SymEngine::is_polynomial(*part, {y, letter}); };
    if (!is_simple(top) || !is_simple(bottom)) {
        return zeros_and_breakpoints(in_full(expr), letter);
    }
    RealZeros found;
    const auto polynomial = in_symbols(argument(root, Named::polynomial));
    for (const auto &part : {top, bottom, argument(root, Named::breaks)}) {
        const auto in_letter = SymEngine::has_symbol(*part, *y) ? resultant(polynomial, SymEngine::expand(part), y) : SymEngine::expand(part);
        if (SymEngine::eq(*in_letter, *SymEngine::zero)) {
            return zeros_and_breakpoints(in_full(expr), letter);
        }
        if (!has_letters(in_letter)) {
            continue;
        }
        for (const auto &point : zeros_and_breakpoints(without_squares(in_letter, 1), letter).zeros) {
            const bool is_zero = SymEngine::eq(*part, *top) && sign_near(in_full(expr), letter, point, true) == 0;
            (is_zero ? found.zeros : found.breakpoints).push_back(point);
        }
    }
    return found;
}

// The conditions on one letter, solved: where each one changes, and which of the
// pieces of the line between those points meet them all.
class LetterRange
{
public:
    LetterRange(const Conditions &conditions, const Var &letter)
        : letter_(letter)
    {
        std::vector<RealPoint> points;
        for (const auto &each : conditions) {
            if (repeats(each.value)) {
                unsupported("the conditions repeat without end");
            }
            const auto zeros = zeros_in_letter(each.value, letter);
            points.insert(points.end(), zeros.zeros.begin(), zeros.zeros.end());
            points.insert(points.end(), zeros.breakpoints.begin(), zeros.breakpoints.end());
        }
        std::sort(points.begin(), points.end(), [](const auto &a, const auto &b) { return at(a) < at(b); });
        for (const auto &point : points) {
            if (points_.empty() || at(point) - at(points_.back()) > 1e-10 * (1 + std::abs(at(point)))) {
                points_.push_back(point);
            } else if (!is_zero_to_100_digits(SymEngine::sub(point.value, points_.back().value))) {
                unsupported("two values of a letter are too close to tell them apart");
            } else if (points_.back().rounded) {
                points_.back() = point;
            }
        }
        // An open piece, then a point, then an open piece...
        for (std::size_t piece = 0; piece <= 2 * points_.size(); ++piece) {
            const auto point = piece % 2 != 0 ? points_[piece / 2] : RealPoint{typed_fraction(inside(piece / 2))};
            std::vector<bool> met;
            for (const auto &each : conditions) {
                met.push_back(is_met(each, point));
            }
            met_.push_back(met);
        }
    }

    // Whether the conditions that are not `skipped` hold in each piece.
    std::vector<bool> pieces(const std::vector<bool> &skipped = {}) const
    {
        std::vector<bool> all;
        for (const auto &met : met_) {
            bool each = true;
            for (std::size_t i = 0; i < met.size(); ++i) {
                each = each && (met[i] || (i < skipped.size() && skipped[i]));
            }
            all.push_back(each);
        }
        return all;
    }

    // a >= 0, a <= 4, a != 1. Nothing when they are not an interval or its ends
    // are not known exactly.
    std::optional<std::vector<std::string>> as_interval() const
    {
        const auto all = pieces();
        const auto first = static_cast<std::size_t>(std::find(all.begin(), all.end(), true) - all.begin());
        const auto last = all.size() - 1
            - static_cast<std::size_t>(std::find(all.rbegin(), all.rend(), true) - all.rbegin());
        std::vector<std::string> out;
        bool is_exact = true;
        const auto add = [&](const std::string &relation, std::size_t point) {
            is_exact = is_exact && !points_[point].rounded;
            out.push_back(condition_str(letter_, relation, with_small_roots(SymEngine::expand(points_[point].value))));
        };
        if (first == last && first % 2 != 0) {
            add("=", first / 2);
            return is_exact ? std::optional(out) : std::nullopt;
        }
        if (first > 0) {
            add(first % 2 != 0 ? ">=" : ">", first % 2 != 0 ? first / 2 : first / 2 - 1);
        }
        if (last + 1 < all.size()) {
            add(last % 2 != 0 ? "<=" : "<", last / 2);
        }
        for (auto piece = first; piece <= last; ++piece) {
            if (!all[piece]) {
                if (piece % 2 == 0) {
                    return std::nullopt;
                }
                add("!=", piece / 2);
            }
        }
        return is_exact ? std::optional(out) : std::nullopt;
    }

private:
    static double at(const RealPoint &point)
    {
        return SymEngine::eval_double(*point.value);
    }

    double inside(std::size_t piece) const
    {
        if (points_.empty()) {
            return 0.3719;
        }
        if (piece == 0) {
            return at(points_.front()) - 1.3719;
        }
        return piece == points_.size() ? at(points_.back()) + 1.3719
                                       : at(points_[piece - 1]) + 0.4871 * (at(points_[piece]) - at(points_[piece - 1]));
    }

    // Where it has no value it is another condition that is not met.
    bool is_met(const Condition &condition, const RealPoint &point) const
    {
        const auto value = in_full(condition.value);
        if (!is_defined_at(domain_of(value), letter_, point.value, point.rounded)) {
            return true;
        }
        const auto sign = sign_near(value, letter_, point, true);
        return sign && holds(*sign, condition.relation);
    }

    Var letter_;
    std::vector<RealPoint> points_;
    std::vector<std::vector<bool>> met_;
};

// What the roots, the logarithms, the denominators and the powers with a
// letter above need to be real numbers.
void collect_requirements(const Expr &expr, Conditions &conditions)
{
    // A root has them in its own conditions.
    if (!has_letters(expr) || is_named_root(expr)) {
        return;
    }
    const auto args = expr->get_args();
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        if (SymEngine::is_a_Number(*args.back())) {
            const auto &exponent = SymEngine::down_cast<const SymEngine::Number &>(*args.back());
            if (exponent.is_negative()) {
                conditions.push_back({args.front(), Relation::nonzero});
            }
            if (SymEngine::is_a<SymEngine::Rational>(exponent)
                && SymEngine::down_cast<const SymEngine::Rational &>(exponent).get_den()->as_integer_class() % 2 == 0) {
                conditions.push_back({args.front(), Relation::not_negative});
            }
        } else if (has_letters(args.front())) {
            conditions.push_back({args.front(), Relation::positive});
        }
    } else if (SymEngine::is_a<SymEngine::Log>(*expr)) {
        conditions.push_back({args.front(), Relation::positive});
    } else if (SymEngine::is_a<SymEngine::Tan>(*expr) || SymEngine::is_a<SymEngine::Sec>(*expr)) {
        conditions.push_back({SymEngine::cos(args.front()), Relation::nonzero});
    } else if (SymEngine::is_a<SymEngine::Cot>(*expr) || SymEngine::is_a<SymEngine::Csc>(*expr)) {
        conditions.push_back({SymEngine::sin(args.front()), Relation::nonzero});
    }
    for (const auto &arg : args) {
        collect_requirements(arg, conditions);
    }
}

// a**2 for abs(a)**2.
Expr without_even_sizes(const Expr &expr)
{
    SymEngine::map_basic_basic simpler;
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*expr)) {
        const auto args = power->get_args();
        if (SymEngine::is_a<SymEngine::Abs>(*args.front()) && SymEngine::is_a<SymEngine::Integer>(*args.back())
            && SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).as_integer_class() % 2 == 0) {
            simpler[power] = SymEngine::pow(args.front()->get_args().front(), args.back());
        }
    }
    return simpler.empty() ? expr : expr->xreplace(simpler);
}

// sqrt((a - 1)**2/(4*b**2)) as abs(a - 1)/(2*abs(b)), and sqrt(a/b) as
// sqrt(a*b)/abs(b): sqrt(a)/sqrt(b) would leave out a = b = -1. The powers of
// the letters that are not 0 go out, as in sqrt(a**3) = abs(a)*sqrt(a).
Expr with_simple_roots(const Expr &expr, const std::vector<Var> &nonzero = {})
{
    if (const auto root = named_root_in(expr); !root.is_null()) {
        const auto hidden = SymEngine::function_symbol("__mathsdk_hidden", letters_as_arguments(root));
        return with_simple_roots(expr->xreplace({{root, hidden}}), nonzero)->xreplace({{hidden, root}});
    }
    const auto size = [](const Expr &value) {
        const auto sign = known_sign(value).sign;
        const auto content = numeric_content(value);
        return sign > 0 ? value
            : sign < 0  ? Expr(SymEngine::neg(value))
                        : SymEngine::mul(content, SymEngine::abs(SymEngine::expand(SymEngine::div(value, content))));
    };
    SymEngine::map_basic_basic simpler;
    for (const auto &each : SymEngine::atoms<SymEngine::Abs>(*expr)) {
        Expr top;
        Expr bottom;
        SymEngine::as_numer_denom(with_simple_roots(each->get_args().front(), nonzero), SymEngine::outArg(top), SymEngine::outArg(bottom));
        SymEngine::as_numer_denom(simplest_fraction(top, bottom), SymEngine::outArg(top), SymEngine::outArg(bottom));
        const auto simplest = SymEngine::div(size(SymEngine::expand(top)), size(SymEngine::expand(bottom)));
        if (!SymEngine::eq(*simplest, *each)) {
            simpler[each] = simplest;
        }
    }
    for (const auto &root : SymEngine::atoms<SymEngine::Pow>(*expr)) {
        const auto args = root->get_args();
        if (!has_letters(args.front()) || !SymEngine::is_a<SymEngine::Rational>(*args.back())) {
            continue;
        }
        const auto index = SymEngine::down_cast<const SymEngine::Rational &>(*args.back()).get_den();
        const auto times = SymEngine::mul(index, args.back());
        if (index->as_int() % 2 != 0) {
            continue;
        }
        Expr top;
        Expr bottom;
        SymEngine::as_numer_denom(with_simple_roots(args.front(), nonzero), SymEngine::outArg(top), SymEngine::outArg(bottom));
        top = SymEngine::expand(top);
        bottom = SymEngine::expand(bottom);
        if (starts_negative(bottom)) {
            top = SymEngine::expand(SymEngine::neg(top));
            bottom = SymEngine::expand(SymEngine::neg(bottom));
        }
        if (index->as_int() > 2) {
            if (has_letters(bottom)) {
                const auto inside = SymEngine::mul(top, SymEngine::pow(bottom, SymEngine::sub(index, SymEngine::one)));
                simpler[root] = SymEngine::pow(
                    SymEngine::div(SymEngine::pow(inside, SymEngine::div(SymEngine::one, index)), size(bottom)), times
                );
            }
            continue;
        }
        auto under = square_root_of(bottom);
        if (under.is_null()) {
            under = bottom;
            top = SymEngine::expand(SymEngine::mul(top, bottom));
        }
        const auto over = square_root_of(top);
        Expr outside = SymEngine::one;
        for (const auto &letter : over.is_null() ? nonzero : std::vector<Var>{}) {
            const auto half = SymEngine::pow(letter, SymEngine::integer(lowest_power(top, letter) / 2));
            outside = SymEngine::mul(outside, size(half));
            top = SymEngine::expand(SymEngine::div(top, SymEngine::mul(half, half)));
        }
        if (!over.is_null() || has_letters(bottom) || has_letters(outside)) {
            const auto simplest = SymEngine::div(
                over.is_null() ? SymEngine::mul(outside, SymEngine::sqrt(top)) : size(over), size(under)
            );
            simpler[root] = SymEngine::pow(simplest, times);
        }
    }
    return simpler.empty() ? expr : expr->xreplace(simpler);
}

// exp(-a) is not a denominator.
std::pair<Expr, Expr> fraction_of(const Expr &expr)
{
    SymEngine::map_basic_basic hidden;
    SymEngine::map_basic_basic shown;
    const auto simple = with_simple_roots(expr);
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*simple)) {
        if (!SymEngine::is_a_Number(*power->get_args().back())) {
            const auto name = SymEngine::symbol("__mathsdk_power_" + std::to_string(hidden.size()));
            hidden[power] = name;
            shown[name] = power;
        }
    }
    Expr top;
    Expr bottom;
    SymEngine::as_numer_denom(simple->xreplace(hidden), SymEngine::outArg(top), SymEngine::outArg(bottom));
    while (!shown.empty() && !SymEngine::eq(*top->xreplace(shown), *top)) {
        top = top->xreplace(shown);
    }
    return {top, bottom->xreplace(shown)};
}

// a for a*(a - 1)**2, which has its sign where it is not 0. With one of the
// `times` that each factor is repeated it has the same zeros: a*(a - 1).
Expr without_squares(const Expr &expr, int times)
{
    const auto letters = letters_of(expr);
    if (letters.size() != 1 || !SymEngine::is_polynomial(*expr, {letters.front()})) {
        return expr;
    }
    const auto &letter = letters.front();
    try {
        const auto repeated = common_divisor(expr, SymEngine::expand(expr->diff(letter)), letter);
        const auto square = SymEngine::expand(SymEngine::pow(repeated, SymEngine::integer(times)));
        const auto rest = divide_polynomials(expr, square, letter, nullptr);
        const bool is_exact = SymEngine::eq(*SymEngine::expand(rest.remainder), *SymEngine::zero);
        return is_exact && SymEngine::has_symbol(*repeated, *letter) ? SymEngine::expand(rest.quotient) : expr;
    } catch (const SymEngine::NotImplementedError &) {
        return expr;
    }
}

// What has to be 0 for expr to be 0. sqrt(a/b) stays as it is in x - sqrt(a/b).
Expr numerator_in(const Expr &expr, const Var &v)
{
    const bool has_fraction_in_root = !SymEngine::eq(*with_simple_roots(expr), *expr);
    return has_fraction_in_root && SymEngine::is_polynomial(*expr, {v}) ? expr : fraction_of(expr).first;
}

// sqrt(x + 1/2) - sqrt(2)*sqrt(2*x + 1)/2, by its values. Only for roots of
// a*x + b, which are real in one interval: being 0 in a part of it is then
// being 0 in all of it, unlike x - abs(x).
bool is_always_zero(const Expr &expr, const SymEngine::set_basic &roots, const Var &x)
{
    constexpr int tries = 24;
    constexpr int enough = 6;
    if (letters_of(expr).size() != 1) {
        return false;
    }
    for (const auto &each : roots) {
        const auto args = each->get_args();
        const bool is_root = SymEngine::is_a<SymEngine::Pow>(*each) && SymEngine::is_a_Number(*args.back())
            && SymEngine::is_polynomial(*args.front(), {x}) && polynomial_degree(args.front(), x) == 1;
        if (!is_root) {
            return false;
        }
    }
    int zeros = 0;
    for (int k = 0; k < tries; ++k) {
        const auto sign = sign_near(expr, x, {SymEngine::div(SymEngine::integer((k * 37 + 11) % 97 - 48), SymEngine::integer(3 + k % 5))});
        if (sign && *sign != 0) {
            return false;
        }
        zeros += sign ? 1 : 0;
    }
    return zeros >= enough;
}

// a for lambertw(a)*exp(b), which has the same sign.
Expr with_same_sign(const Expr &expr)
{
    Expr out = SymEngine::one;
    for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*expr) ? expr->get_args() : SymEngine::vec_basic{expr}) {
        const bool is_exponential = SymEngine::is_a<SymEngine::Pow>(*factor)
            && !SymEngine::is_a_Number(*factor->get_args().back()) && known({factor, Relation::positive}).value_or(false);
        out = SymEngine::mul(
            out,
            SymEngine::is_a<SymEngine::LambertW>(*factor) ? factor->get_args().front()
                : is_lower_lambert(*factor)               ? Expr(SymEngine::minus_one)
                : is_exponential                          ? Expr(SymEngine::one)
                                                          : factor
        );
    }
    return out;
}

// b/a >= 0 as a*b >= 0 and a != 0, and a**2*b != 0 as a != 0 and b != 0.
void simplest_conditions(const Condition &typed, Conditions &simplest)
{
    // 1 + 1/a**2 > 0 only needs a != 0.
    if (has_letters(typed.value) && known(typed).value_or(false)) {
        if (const auto bottom = fraction_of(typed.value).second; has_letters(bottom)) {
            simplest_conditions({bottom, Relation::nonzero}, simplest);
        }
        return;
    }
    if (const auto plain = with_same_sign(typed.value); has_letters(typed.value) && !SymEngine::eq(*plain, *typed.value)) {
        return simplest_conditions({plain, typed.relation}, simplest);
    }
    std::vector<Var> nonzero;
    for (const auto &each : simplest) {
        if (SymEngine::is_a<SymEngine::Symbol>(*each.value)
            && (each.relation == Relation::nonzero || each.relation == Relation::positive)) {
            nonzero.push_back(SymEngine::rcp_static_cast<const SymEngine::Symbol>(each.value));
        }
    }
    const Condition condition{with_simple_roots(typed.value, nonzero), typed.relation};
    const auto letters = letters_of(condition.value);
    const auto [top, bottom] = fraction_of(condition.value);
    const auto sign = known_sign(bottom).sign;
    if (has_letters(bottom) && (sign != 0 || SymEngine::is_polynomial(*bottom, {letters.begin(), letters.end()}))) {
        const bool is_equality = condition.relation == Relation::zero || condition.relation == Relation::nonzero;
        simplest_conditions({bottom, Relation::nonzero}, simplest);
        const auto times = is_equality || sign > 0 ? Expr(SymEngine::one)
            : sign < 0                             ? Expr(SymEngine::minus_one)
                                                   : without_squares(SymEngine::expand(bottom));
        simplest_conditions({SymEngine::mul(top, times), condition.relation}, simplest);
        return;
    }
    if (condition.relation == Relation::nonzero && SymEngine::is_a<SymEngine::Mul>(*condition.value)) {
        for (const auto &factor : condition.value->get_args()) {
            simplest_conditions({factor, condition.relation}, simplest);
        }
        return;
    }
    if (condition.relation == Relation::nonzero
        && (SymEngine::is_a<SymEngine::Abs>(*condition.value) || SymEngine::is_a<SymEngine::Pow>(*condition.value))) {
        return simplest_conditions({condition.value->get_args().front(), condition.relation}, simplest);
    }
    const auto value = without_even_sizes(SymEngine::expand(condition.value));
    if (const auto content = numeric_content(value); has_letters(value) && !SymEngine::eq(*content, *SymEngine::one)) {
        return simplest_conditions({SymEngine::expand(SymEngine::div(value, content)), condition.relation}, simplest);
    }
    if (const auto known_one = known_sign(value); !letters.empty() && known_one.sign != 0 && !known_one.strict) {
        // -a**2 >= 0 is a = 0 and a**2 > 0 is a != 0.
        auto relation = condition.relation;
        relation = relation == Relation::not_negative && known_one.sign < 0 ? Relation::zero
            : relation == Relation::positive && known_one.sign > 0          ? Relation::nonzero
                                                                            : relation;
        auto root = square_root_of(known_one.sign > 0 ? value : SymEngine::expand(SymEngine::neg(value)));
        const auto plain = SymEngine::could_extract_minus(*value) ? SymEngine::neg(value) : value;
        if (root.is_null() && (SymEngine::is_a<SymEngine::Abs>(*plain) || SymEngine::is_a<SymEngine::Pow>(*plain))) {
            root = plain->get_args().front();
        }
        if (!root.is_null() && (relation == Relation::zero || relation == Relation::nonzero)) {
            return simplest_conditions({root, relation}, simplest);
        }
        if (relation != condition.relation) {
            return simplest_conditions({value, relation}, simplest);
        }
    }
    // a**2*b - a**2 > 0 as a != 0 and b - 1 > 0.
    for (const auto &letter : letters) {
        const auto power = lowest_power(value, letter);
        if (power == 0 || SymEngine::eq(*value, *letter)) {
            continue;
        }
        const auto rest = SymEngine::expand(SymEngine::div(value, SymEngine::pow(letter, SymEngine::integer(power))));
        if (condition.relation == Relation::nonzero) {
            simplest_conditions({letter, condition.relation}, simplest);
            return simplest_conditions({rest, condition.relation}, simplest);
        }
        const bool is_not_zero = std::any_of(nonzero.begin(), nonzero.end(), [&](const auto &each) {
            return SymEngine::eq(*each, *letter);
        });
        if (is_not_zero && (power > 1 || condition.relation == Relation::zero)) {
            const bool keeps_sign = power % 2 == 0 || condition.relation == Relation::zero;
            return simplest_conditions(
                {keeps_sign ? rest : SymEngine::expand(SymEngine::mul(letter, rest)), condition.relation}, simplest
            );
        }
    }
    // a - b >= 0 and a - b != 0 as a - b > 0.
    for (auto &each : simplest) {
        const bool is_same = SymEngine::eq(*each.value, *value);
        if (is_same && each.relation != Relation::zero && condition.relation != Relation::zero) {
            each.relation = each.relation == condition.relation ? each.relation : Relation::positive;
            return;
        }
    }
    simplest.push_back({value, condition.relation});
}

// The conditions as few and as short as they can be told, or nothing when they
// are never met.
std::optional<std::vector<std::string>> told(const Conditions &conditions)
{
    std::map<std::string, std::pair<Var, Conditions>> of_one;
    std::vector<std::string> of_several;
    Conditions simplest;
    auto in_order = conditions;
    std::stable_partition(in_order.begin(), in_order.end(), [](const auto &each) { return each.relation == Relation::nonzero; });
    for (const auto &each : in_order) {
        simplest_conditions(each, simplest);
    }
    for (const auto &each : simplest) {
        if (const auto is_met = known(each)) {
            if (!*is_met) {
                return std::nullopt;
            }
            continue;
        }
        const auto letters = letters_of(each.value);
        if (letters.size() == 1) {
            auto &entry = of_one.emplace(letters.front()->get_name(), std::pair{letters.front(), Conditions{}}).first->second;
            entry.second.push_back(each);
        } else if (const auto text = condition_str(each);
                   std::find(of_several.begin(), of_several.end(), text) == of_several.end()) {
            of_several.push_back(text);
        }
    }
    std::vector<std::string> out;
    for (auto &[name, entry] : of_one) {
        auto &[letter, all] = entry;
        Conditions needed;
        for (const auto &each : all) {
            collect_requirements(each.value, needed);
        }
        for (const auto &each : needed) {
            if (!known(each)) {
                simplest_conditions(each, all);
            }
        }
        std::vector<std::string> plain;
        for (const auto &each : all) {
            const auto text = condition_str(each);
            if (std::find(plain.begin(), plain.end(), text) == plain.end()) {
                plain.push_back(text);
            }
        }
        try {
            const LetterRange range(all, letter);
            const auto pieces = range.pieces();
            if (std::none_of(pieces.begin(), pieces.end(), [](bool met) { return met; })) {
                return std::nullopt;
            }
            if (const auto interval = range.as_interval()) {
                plain = *interval;
            } else {
                std::vector<bool> skipped(all.size(), false);
                plain.clear();
                for (std::size_t i = 0; i < all.size(); ++i) {
                    skipped[i] = true;
                    skipped[i] = range.pieces(skipped) == pieces;
                }
                for (std::size_t i = 0; i < all.size(); ++i) {
                    if (!skipped[i]) {
                        plain.push_back(condition_str(all[i]));
                    }
                }
            }
        } catch (const SymEngine::SymEngineException &) {
        }
        out.insert(out.end(), plain.begin(), plain.end());
    }
    out.insert(out.end(), of_several.begin(), of_several.end());
    return out;
}

Conditions with(Conditions conditions, const Expr &value, Relation relation)
{
    conditions.push_back({value, relation});
    return conditions;
}

bool is_wave(const Expr &expr)
{
    return SymEngine::is_a<SymEngine::Sin>(*expr) || SymEngine::is_a<SymEngine::Cos>(*expr);
}

bool is_trigonometric(const Expr &expr)
{
    return SymEngine::is_a_sub<SymEngine::TrigFunction>(*expr);
}

// sqrt(1 - a**2) for cos(asin(a)).
Expr without_inverses(const Expr &expr)
{
    const auto expanded = with_expanded_arguments(expr);
    SymEngine::map_basic_basic simpler;
    for (const auto &atom : SymEngine::atoms<SymEngine::Sin, SymEngine::Cos, SymEngine::Tan>(*expanded)) {
        const auto inverse = atom->get_args().front();
        const bool of_sine = SymEngine::is_a<SymEngine::ASin>(*inverse);
        const bool of_cosine = SymEngine::is_a<SymEngine::ACos>(*inverse);
        if (!of_sine && !of_cosine && !SymEngine::is_a<SymEngine::ATan>(*inverse)) {
            continue;
        }
        const auto value = inverse->get_args().front();
        const auto square = SymEngine::pow(value, SymEngine::integer(2));
        const auto other = SymEngine::sqrt(
            of_sine || of_cosine ? SymEngine::sub(SymEngine::one, square) : SymEngine::add(SymEngine::one, square)
        );
        const auto sine = of_sine ? value : of_cosine ? other : SymEngine::div(value, other);
        const auto cosine = of_sine ? other : of_cosine ? value : SymEngine::div(SymEngine::one, other);
        simpler[atom] = SymEngine::is_a<SymEngine::Sin>(*atom) ? sine
            : SymEngine::is_a<SymEngine::Cos>(*atom)           ? cosine
                                                               : SymEngine::div(sine, cosine);
    }
    return simpler.empty() ? expr : expanded->xreplace(simpler);
}

Conditions at(const Conditions &conditions, const Expr &symbol, const Expr &value)
{
    // 1/a and exp(1/a) have no value at a = 0.
    for (const auto &each : conditions) {
        if (each.relation != Relation::nonzero || !SymEngine::has_symbol(*each.value, *symbol)) {
            continue;
        }
        try {
            if (equivalent(SymEngine::subs(each.value, {{symbol, value}}), SymEngine::zero)) {
                return {{SymEngine::zero, each.relation}};
            }
        } catch (const SymEngine::DomainError &) {
        }
    }
    auto out = conditions;
    for (auto &each : out) {
        if (SymEngine::has_symbol(*each.value, *symbol)) {
            each.value = without_inverses(SymEngine::subs(each.value, {{symbol, value}}));
        }
    }
    return out;
}

// a for sin(x) = sin(a) and pi/2 - a for sin(x) = cos(a). Null for any other value.
Expr angle_of(const Expr &kernel, const Expr &value)
{
    const bool is_opposite = SymEngine::could_extract_minus(*value) && !SymEngine::is_a<SymEngine::Add>(*value);
    const auto plain = is_opposite ? SymEngine::neg(value) : value;
    const bool is_same = plain->get_type_code() == kernel->get_type_code();
    if (!is_same && !(is_wave(plain) && is_wave(kernel))) {
        return Expr();
    }
    const auto inside = plain->get_args().front();
    const auto angle = is_same ? inside : SymEngine::sub(SymEngine::div(SymEngine::pi, SymEngine::integer(2)), inside);
    return !is_opposite                             ? angle
        : SymEngine::is_a<SymEngine::Cos>(*kernel) ? SymEngine::sub(SymEngine::pi, angle)
                                                    : SymEngine::neg(angle);
}

// asin(a), acos(a), atan(a) or pi/2 - atan(a), with -asin(a) for asin(-a).
Expr inverse_of(const Expr &kernel, const Expr &value)
{
    if (SymEngine::is_a<SymEngine::Cos>(*kernel)) {
        return SymEngine::acos(value);
    }
    const auto inverse = [&](const Expr &of) {
        return SymEngine::is_a<SymEngine::Sin>(*kernel) ? SymEngine::asin(of) : SymEngine::atan(of);
    };
    const auto angle = SymEngine::could_extract_minus(*value) && !SymEngine::is_a<SymEngine::Add>(*value)
        ? SymEngine::neg(inverse(SymEngine::neg(value)))
        : inverse(value);
    return SymEngine::is_a<SymEngine::Cot>(*kernel) ? SymEngine::sub(SymEngine::div(SymEngine::pi, SymEngine::integer(2)), angle) : angle;
}

// a + 2*k*pi and a + pi + 2*k*pi as a + k*pi, or the first one when they are the
// same. Nothing for any other two.
std::optional<RootFamily> joined(const RootFamily &first, const RootFamily &second)
{
    const auto with_positive = [](const Expr &value) {
        SymEngine::map_basic_basic positive;
        for (const auto &inverse : SymEngine::atoms<SymEngine::ACos>(*value)) {
            const auto of = inverse->get_args().front();
            if (SymEngine::could_extract_minus(*of) && !SymEngine::is_a<SymEngine::Add>(*of)) {
                positive[inverse] = SymEngine::sub(SymEngine::pi, SymEngine::acos(SymEngine::neg(of)));
            }
        }
        return positive.empty() ? value : SymEngine::expand(value->xreplace(positive));
    };
    if (!SymEngine::eq(*first.period, *second.period)) {
        return std::nullopt;
    }
    const auto a = with_positive(first.value);
    const auto b = with_positive(second.value);
    const auto halves = SymEngine::expand(SymEngine::div(
        SymEngine::mul(SymEngine::integer(2), SymEngine::sub(a, b)), first.period
    ));
    if (!SymEngine::is_a<SymEngine::Integer>(*halves)) {
        return std::nullopt;
    }
    if (SymEngine::down_cast<const SymEngine::Integer &>(*halves).as_integer_class() % 2 == 0) {
        return first;
    }
    return RootFamily{str(b).size() < str(a).size() ? b : a, SymEngine::div(first.period, SymEngine::integer(2))};
}

// The conditions once root = value is known, for a root that is the even power
// of `inside`, which then is not negative.
Conditions with_root(const Conditions &conditions, const Expr &root, const Expr &value, const Expr &inside)
{
    Conditions out;
    for (const auto &each : conditions) {
        if (inside.is_null() || each.relation != Relation::not_negative || !equivalent(each.value, inside)) {
            out.push_back({each.value->xreplace({{root, value}}), each.relation});
        }
    }
    return out;
}

// p > 0 is enough for p*q = 3 and for 3*q = p, without q > 0.
Conditions without_implied_signs(const Conditions &conditions, const Expr &left, const Expr &right)
{
    const auto is_positive = [](const Expr &expr) { return known({expr, Relation::positive}).value_or(false); };
    for (const auto &p : conditions) {
        for (std::size_t i = 0; i < conditions.size(); ++i) {
            const auto &q = conditions[i];
            if (&p == &q || p.relation != Relation::positive || q.relation != Relation::positive) {
                continue;
            }
            const bool is_product = is_positive(right) && equivalent(SymEngine::expand(SymEngine::mul(p.value, q.value)), SymEngine::expand(left));
            const bool is_ratio = SymEngine::eq(*SymEngine::expand(left), *SymEngine::expand(p.value))
                && is_positive(SymEngine::div(right, q.value));
            if (is_product || is_ratio) {
                auto rest = conditions;
                rest.erase(rest.begin() + static_cast<std::ptrdiff_t>(i));
                return rest;
            }
        }
    }
    return conditions;
}

bool is_possible(const Conditions &conditions)
{
    return std::all_of(conditions.begin(), conditions.end(), [](const auto &each) { return known(each).value_or(true); });
}

bool is_supported(const Expr &expr, const Var &x)
{
    if (!has_letters(expr)) {
        try {
            return std::isfinite(SymEngine::eval_double(*expr));
        } catch (const SymEngine::SymEngineException &) {
            return false;
        }
    }
    const auto args = expr->get_args();
    if (!SymEngine::has_symbol(*expr, *x)) {
        return std::all_of(args.begin(), args.end(), [&](const auto &arg) { return is_supported(arg, x); });
    }
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const bool allowed = SymEngine::is_a<SymEngine::Integer>(*args.back())
            || SymEngine::is_a<SymEngine::Rational>(*args.back())
            || (!SymEngine::has_symbol(*args.front(), *x)
                && (has_letters(args.front()) || holds({args.front(), Relation::positive})));
        if (!allowed) {
            return false;
        }
    } else if (!SymEngine::is_a<SymEngine::Add>(*expr) && !SymEngine::is_a<SymEngine::Mul>(*expr)
               && !SymEngine::is_a<SymEngine::Log>(*expr) && !SymEngine::is_a<SymEngine::Abs>(*expr) && !is_trigonometric(expr)) {
        return SymEngine::eq(*expr, *x);
    }
    return std::all_of(args.begin(), args.end(), [&](const auto &arg) { return is_supported(arg, x); });
}

// A value of a letter, such as a = -1/b, which needs b != 0.
struct Special
{
    Var letter;
    Expr value;
    Conditions conditions;
};

// Solves an equation for any values of its letters. What a step needs of them
// is kept as a condition; the values where a formula does not hold, such as
// a = 0 for a*x = 1, are left to be solved on their own.
class Cases
{
public:
    Cases(const Var &x, const SymEngine::set_basic &letters, StepTrace *trace)
        : x_(x)
        , letters_(letters)
        , trace_(trace)
    {
    }

    std::vector<Found> found;
    std::vector<Special> special;

    // The solutions of a cubic need the same, and it takes long to tell.
    const std::optional<std::vector<std::string>> &told_once(const Conditions &conditions)
    {
        std::string key;
        for (const auto &each : conditions) {
            key += each.value->__str__() + "," + std::to_string(static_cast<int>(each.relation)) + ";";
        }
        const auto found_one = told_.find(key);
        return found_one != told_.end() ? found_one->second : told_.emplace(key, told(conditions)).first->second;
    }

    void solve(const Expr &typed_lhs, const Expr &typed_rhs, const Conditions &given, int depth)
    {
        constexpr int max_depth = 10;
        if (depth > max_depth) {
            unsupported("the equation does not reduce to a polynomial in " + x_->get_name());
        }
        const auto lhs = without_even_sizes(typed_lhs);
        const auto rhs = without_even_sizes(typed_rhs);
        if (!SymEngine::eq(*lhs, *typed_lhs) || !SymEngine::eq(*rhs, *typed_rhs)) {
            add_step("simplify", equation_str(typed_lhs, typed_rhs), equation_str(lhs, rhs));
        }
        const auto expanded = without_even_sizes(SymEngine::expand(SymEngine::sub(lhs, rhs)));
        const auto zero = without_hidden_zeros(expanded, x_);
        SymEngine::set_basic wrappers;
        collect_wrappers(zero, x_, wrappers);
        if (wrappers.empty() && (solve_power(lhs, rhs, given, depth) || solve_power(rhs, lhs, given, depth))) {
            return;
        }
        if (wrappers.empty() && !is_long_product(SymEngine::sub(lhs, rhs))) {
            return solve_rational(lhs, rhs, zero, given);
        }
        if (is_always_zero(zero, wrappers, x_)) {
            add_step("always_true", equation_str(lhs, rhs), "0 = 0");
            found.push_back({x_, given});
            return;
        }
        if (wrappers.size() > 1 && solve_powers(lhs, rhs, zero, given, depth)) {
            return;
        }
        for (const auto &product : {zero, SymEngine::sub(lhs, rhs)}) {
            for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*product) ? product->get_args() : SymEngine::vec_basic{}) {
                if (!SymEngine::has_symbol(*factor, *x_)) {
                    add_special(factor);
                }
            }
        }
        const auto factors = zero_factors(lhs, rhs, x_, trace_);
        if (!factors.empty()) {
            // 1 - a in (1 - a)*sqrt(x) = 0.
            const auto [common, rest] = without_common_factor(expanded, x_);
            if (!common.is_null() && !SymEngine::has_symbol(*rest, *x_)) {
                add_special(rest);
            }
            for (const auto &factor : factors) {
                solve(factor, SymEngine::zero, given, depth + 1);
            }
            return;
        }
        if (solve_kernel(lhs, rhs, wrappers, given, depth) || solve_trigonometric(lhs, rhs, wrappers, given, depth)) {
            return;
        }
        if (const auto simpler = without_logarithms(zero, x_)) {
            add_step("remove_logarithms", equation_str(lhs, rhs), equation_str(simpler->left, simpler->right));
            return solve(simpler->left, simpler->right, without_implied_signs(given, simpler->left, simpler->right), depth + 1);
        }
        if (const auto cleared = without_denominators(SymEngine::sub(lhs, rhs), x_)) {
            add_step("clear_denominators", equation_str(lhs, rhs), str(cleared->first) + " = 0");
            return solve(cleared->first, SymEngine::zero, given, depth + 1);
        }
        if (solve_lambert(lhs, rhs, wrappers, given, depth)) {
            return;
        }
        solve_root(lhs, rhs, zero, given, depth);
    }

private:
    // The first name that is not in the equation, where t may be a letter.
    Var unused_name(const std::vector<std::string> &names, const Var &other) const
    {
        for (const auto &name : names) {
            const auto symbol = SymEngine::symbol(name);
            if (letters_.count(symbol) == 0 && !SymEngine::eq(*symbol, *other) && !SymEngine::eq(*symbol, *x_)) {
                return symbol;
            }
        }
        unsupported("the equation has too many letters");
    }

    void add_step(const std::string &rule, const std::string &before, const std::string &after, const std::string &operand = "")
    {
        if (trace_ != nullptr) {
            trace_->operation(rule, before, after, operand);
        }
    }

    // (a*x + b)**3 = c by the root of both sides.
    bool solve_power(const Expr &side, const Expr &other, const Conditions &given, int depth)
    {
        const auto args = side->get_args();
        if (!SymEngine::is_a<SymEngine::Pow>(*side) || !SymEngine::is_a<SymEngine::Integer>(*args.back())
            || SymEngine::has_symbol(*other, *x_) || !SymEngine::has_symbol(*args.front(), *x_)
            || SymEngine::eq(*args.front(), *x_) || letters_of(SymEngine::sub(side, other)).size() == 1
            || SymEngine::eq(*other, *SymEngine::zero)) {
            return false;
        }
        const auto n = SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).as_int();
        if (n < 3) {
            return false;
        }
        const auto equation = equation_str(side, other);
        const auto conditions = n % 2 != 0 ? std::optional(given) : with_sign(equation, given, other, Relation::not_negative);
        if (!conditions) {
            return true;
        }
        Equations equations;
        for (const auto &root : roots_of_power({other, *conditions}, n)) {
            equations.emplace_back(args.front(), root.value);
        }
        add_step("nth_root_both_sides", equation, equations_str(equations));
        for (const auto &[left, right] : equations) {
            solve(left, right, *conditions, depth + 1);
        }
        return true;
    }

    // (x - a)*(2*x + a)*(a*x + 1), which has no formula once it is expanded.
    bool is_long_product(const Expr &expr) const
    {
        return !SymEngine::is_a<SymEngine::Add>(*expr) && SymEngine::is_polynomial(*expr, {x_})
            && coefficients_of(expr, x_).size() > 3;
    }

    // What the other side of sqrt(x) = a needs: a >= 0. Nothing when it is known
    // not to be so.
    std::optional<Conditions> with_sign(const std::string &equation, const Conditions &given, const Expr &value, Relation relation)
    {
        const Condition condition{SymEngine::expand(value), relation};
        const auto is_met = known(condition);
        if (is_met && !*is_met) {
            add_step("contradiction", equation, "EmptySet");
            return std::nullopt;
        }
        if (is_met) {
            return given;
        }
        add_step("sign_condition", equation, condition_str(condition));
        return with(given, condition.value, relation);
    }

    // Whether the values of the letters where expr is 0 can be told one by one.
    bool try_special(const Expr &expr)
    {
        const auto before = special;
        try {
            add_special(expr);
            return true;
        } catch (const SymEngine::NotImplementedError &) {
            special = before;
            return false;
        }
    }

    // The values of the letters where expr is 0.
    void add_special(const Expr &expr)
    {
        const auto letters = letters_of(expr);
        if (letters.empty()) {
            return;
        }
        if (SymEngine::is_a<SymEngine::Mul>(*expr)) {
            for (const auto &factor : expr->get_args()) {
                add_special(factor);
            }
            return;
        }
        if (SymEngine::is_a<SymEngine::Pow>(*expr) && SymEngine::is_a_Number(*expr->get_args().back())) {
            if (!SymEngine::down_cast<const SymEngine::Number &>(*expr->get_args().back()).is_negative()) {
                add_special(expr->get_args().front());
            }
            return;
        }
        if (known_sign(expr).strict && known_sign(expr).sign != 0) {
            return;
        }
        if (SymEngine::is_a<SymEngine::Abs>(*expr)) {
            return add_special(expr->get_args().front());
        }
        if (const auto root = square_root_of(SymEngine::expand(expr)); !root.is_null()) {
            return add_special(root);
        }
        const auto add = [&](const Var &letter, const Expr &value, const Conditions &conditions) {
            const bool is_new = std::none_of(special.begin(), special.end(), [&](const auto &each) {
                return SymEngine::eq(*each.letter, *letter) && SymEngine::eq(*each.value, *value);
            });
            if (is_new) {
                special.push_back({letter, value, conditions});
            }
        };
        for (const auto &letter : letters) {
            if (SymEngine::is_polynomial(*expr, {letter}) && letters.size() > 1) {
                const auto coefficients = coefficients_of(expr, letter);
                const auto lowest = std::find_if(coefficients.begin(), coefficients.end(), [](const auto &each) {
                    return !SymEngine::eq(*each, *SymEngine::zero);
                });
                if (lowest != coefficients.begin()) {
                    add(letter, SymEngine::zero, {});
                    return add_special(polynomial_from({lowest, coefficients.end()}, letter));
                }
            }
        }
        // First a - b = 0, then a*b + 1 = 0, then a**2 - b**2 = 0 and then
        // a*b**2 - a = 0.
        for (const auto &[size, is_leading_numeric] : {std::pair{2, true}, std::pair{2, false}, std::pair{3, true}, std::pair{3, false}}) {
            for (const auto &letter : letters) {
                if (!SymEngine::is_polynomial(*expr, {letter})) {
                    continue;
                }
                const auto coefficients = coefficients_of(expr, letter);
                const auto &leading = coefficients.back();
                if (coefficients.size() != static_cast<std::size_t>(size) || has_letters(leading) == is_leading_numeric
                    || (size == 3 && letters.size() == 1)) {
                    continue;
                }
                const auto given = is_leading_numeric ? Conditions{} : Conditions{{leading, Relation::nonzero}};
                const auto roots = size == 3
                    ? quadratic_roots(coefficients, given)
                    : std::vector<Found>{{simplest_fraction(SymEngine::neg(coefficients[0]), leading), given}};
                if (std::any_of(roots.begin(), roots.end(), [&](const auto &root) { return root.conditions.size() != given.size(); })) {
                    continue;
                }
                add_special(leading);
                for (const auto &root : roots) {
                    add(letter, root.value, root.conditions);
                }
                return;
            }
        }
        if (letters.size() > 1) {
            unsupported("the solutions depend on several letters at once in a way that is not supported");
        }
        for (const auto &zero : (named_root_in(expr).is_null() ? real_zeros(expr, letters.front()) : zeros_in_letter(expr, letters.front())).zeros) {
            if (zero.rounded) {
                unsupported("a value of " + letters.front()->get_name() + " that changes the solutions is not known exactly");
            }
            add(letters.front(), zero.value, {});
        }
    }

    // The real solutions of poly = 0, or v itself when every value is one.
    std::vector<Found> roots_of(const Expr &expr, const Var &v, const Conditions &given)
    {
        const auto poly = without_hidden_zeros(SymEngine::expand(expr), v);
        if (equivalent(poly, SymEngine::zero)) {
            return {{v, given}};
        }
        if (!SymEngine::has_symbol(*poly, *v)) {
            return try_special(poly) ? std::vector<Found>{} : std::vector<Found>{{v, with(given, poly, Relation::zero)}};
        }
        std::vector<Found> roots;
        if (letters_of(poly).size() == 1) {
            const auto readable = readable_roots(in_full(poly), v);
            if (std::none_of(readable.begin(), readable.end(), [](const auto &root) { return SymEngine::is_a<SymEngine::RealDouble>(*root); })) {
                for (const auto &root : readable) {
                    roots.push_back({in_school_form(root), given});
                }
                return roots;
            }
        }
        const auto coefficients = coefficients_of(poly, v);
        std::size_t lowest = 0;
        std::size_t common = 0;
        while (SymEngine::eq(*coefficients[lowest], *SymEngine::zero)) {
            ++lowest;
        }
        for (std::size_t power = lowest; power < coefficients.size(); ++power) {
            common = SymEngine::eq(*coefficients[power], *SymEngine::zero) ? common : std::gcd(common, power - lowest);
        }
        if (lowest > 0) {
            const auto rest = polynomial_from({coefficients.begin() + static_cast<std::ptrdiff_t>(lowest), coefficients.end()}, v);
            if (trace_ != nullptr && coefficients.size() - lowest > 3) {
                const auto power = SymEngine::pow(v, SymEngine::integer(static_cast<long>(lowest)));
                how_.add("factor", ordered(poly, v) + " = 0", str(power) + "*" + wrap(ordered(rest, v)) + " = 0", true);
            }
            roots = roots_of(rest, v, given);
            roots.insert(roots.begin(), {SymEngine::zero, given});
            return roots;
        }
        if (common > 1) {
            std::vector<Expr> of_power;
            for (std::size_t power = 0; power < coefficients.size(); power += common) {
                of_power.push_back(coefficients[power]);
            }
            const auto w = in_new_unknown(v);
            const auto raised = SymEngine::pow(v, SymEngine::integer(static_cast<long>(common)));
            const auto in_w = polynomial_from(of_power, w);
            const bool is_told = trace_ != nullptr && of_power.size() > 3;
            if (is_told) {
                how_.operation("substitution", ordered(poly, v) + " = 0", ordered(in_w, w) + " = 0", equation_str(w, raised));
            }
            const auto powers = roots_of(in_w, w, given);
            if (is_told) {
                std::vector<Expr> values;
                Equations undone;
                for (const auto &each : powers) {
                    values.push_back(each.value);
                    undone.emplace_back(raised, each.value);
                }
                how_.add("undo_substitution", roots_str(w, values), equations_str(undone), true);
            }
            for (const auto &each : powers) {
                if (SymEngine::eq(*each.value, *w)) {
                    roots.push_back({v, each.conditions});
                    continue;
                }
                const auto both = roots_of_power(each, static_cast<long>(common));
                roots.insert(roots.end(), both.begin(), both.end());
            }
            return roots;
        }
        const auto &leading = coefficients.back();
        auto conditions = given;
        std::vector<Found> without_leading;
        if (coefficients.size() > 3) {
            if (const auto factors = roots_of_factors(poly, v, given)) {
                return *factors;
            }
            if (coefficients.size() > 5) {
                unsupported(
                    letters_of(poly).size() == 1 ? "a solution is only known as a decimal"
                                                 : "a polynomial of degree 5 or more with letters is only solved by its factors"
                );
            }
        }
        if (has_letters(leading) && !is_nonzero_with(given, leading)) {
            conditions = with(given, leading, Relation::nonzero);
            if (!try_special(leading)) {
                without_leading = roots_of(
                    polynomial_from({coefficients.begin(), coefficients.end() - 1}, v), v, with(given, leading, Relation::zero)
                );
            }
        }
        roots = coefficients.size() == 5 ? quartic_roots(coefficients, v, conditions)
            : coefficients.size() == 4 ? cubic_roots(coefficients, v, conditions)
            : coefficients.size() == 3
            ? quadratic_roots(coefficients, conditions)
            : std::vector<Found>{{simplest_fraction(SymEngine::neg(coefficients[0]), leading), conditions}};
        roots.insert(roots.end(), without_leading.begin(), without_leading.end());
        return roots;
    }

    // Whether the conditions already say that expr is not 0.
    static bool is_nonzero_with(const Conditions &given, const Expr &expr)
    {
        const auto primitive = [](const Expr &each) {
            const auto top = SymEngine::expand(fraction_of(each).first);
            return SymEngine::expand(SymEngine::div(top, numeric_content(top)));
        };
        const auto value = primitive(expr);
        return std::any_of(given.begin(), given.end(), [&](const auto &each) {
            const auto other = primitive(each.value);
            return (each.relation == Relation::nonzero || each.relation == Relation::positive)
                && (SymEngine::eq(*value, *other) || SymEngine::eq(*value, *SymEngine::expand(SymEngine::neg(other))));
        });
    }

    // The solutions of v**n = r.
    static std::vector<Found> roots_of_power(const Found &power, long n)
    {
        if (n % 2 != 0) {
            return {{exact_root(power.value, n), power.conditions}};
        }
        const auto conditions = with(power.conditions, power.value, Relation::not_negative);
        if (!is_possible(conditions)) {
            return {};
        }
        const auto square = n == 2 ? square_root_of(SymEngine::expand(power.value)) : Expr();
        const auto root = square.is_null() ? exact_root(power.value, n) : square;
        return {{root, conditions}, {SymEngine::neg(root), conditions}};
    }

    static std::vector<Found> quadratic_roots(const std::vector<Expr> &coefficients, const Conditions &given)
    {
        const auto &[c, b, a] = std::tie(coefficients[0], coefficients[1], coefficients[2]);
        const auto twice = SymEngine::mul(SymEngine::integer(2), a);
        const auto discriminant = SymEngine::expand(SymEngine::sub(
            SymEngine::pow(b, SymEngine::integer(2)), SymEngine::mul({SymEngine::integer(4), a, c})
        ));
        const auto opposite = SymEngine::neg(b);
        if (equivalent(discriminant, SymEngine::zero)) {
            return {{simplest_fraction(opposite, twice), given}};
        }
        const auto square = square_root_of(discriminant);
        const auto conditions = square.is_null() ? with(given, discriminant, Relation::not_negative) : given;
        if (!is_possible(conditions)) {
            return {};
        }
        auto outside = square.is_null() ? outside_root(discriminant) : Expr(SymEngine::one);
        for (const auto &letter : square.is_null() ? letters_of(a) : std::vector<Var>{}) {
            // The two roots have the letter with both signs, so its size is not needed.
            if (lowest_power(a, letter) > 0) {
                outside = SymEngine::mul(
                    outside, SymEngine::pow(letter, SymEngine::integer(lowest_power(discriminant, letter) / 2))
                );
            }
        }
        const auto inside = SymEngine::expand(SymEngine::div(discriminant, SymEngine::mul(outside, outside)));
        if (known({inside, Relation::not_negative}) == false) {
            return {};
        }
        const auto root = square.is_null() ? SymEngine::sqrt(inside) : square;
        // What b, 2*a and the root have in common, as in (-2 + 2*sqrt(3))/(2*a).
        auto shared = numeric_content(SymEngine::add({
            SymEngine::mul(numeric_content(b), SymEngine::symbol("__mathsdk_b")),
            SymEngine::mul(numeric_content(outside), SymEngine::symbol("__mathsdk_r")),
            SymEngine::mul(numeric_content(twice), SymEngine::symbol("__mathsdk_a")),
        }));
        for (const auto &letter : letters_of(outside)) {
            auto power = std::min(lowest_power(outside, letter), lowest_power(a, letter));
            power = SymEngine::eq(*b, *SymEngine::zero) ? power : std::min(power, lowest_power(b, letter));
            shared = SymEngine::mul(shared, SymEngine::pow(letter, SymEngine::integer(power)));
        }
        std::vector<Found> roots;
        for (const auto &side : {root, SymEngine::neg(root)}) {
            if (!square.is_null()) {
                roots.push_back({simplest_fraction(SymEngine::add(opposite, side), twice), conditions});
                continue;
            }
            const auto top = SymEngine::expand(SymEngine::div(SymEngine::add(opposite, SymEngine::mul(outside, side)), shared));
            const auto value = SymEngine::div(top, SymEngine::expand(SymEngine::div(twice, shared)));
            roots.push_back({has_letters(a) ? value : SymEngine::expand(value), conditions});
        }
        return roots;
    }

    Var in_new_unknown(const Var &v) const
    {
        return unused_name({"t", "u", "w", "z", "s", "v"}, v);
    }

    // The solutions of t**3 + p*t + q = 0, with p != 0: `one` when `inside` > 0,
    // by Cardano's formula, and size*cos((angle - 2*k*pi)/3) when it is not.
    struct CubicFormula
    {
        Expr inside;
        Expr one;
        Expr size;
        Expr angle;
    };

    static CubicFormula cubic_formula(const Expr &p, const Expr &q)
    {
        const auto n = [](long number) { return SymEngine::integer(number); };
        const auto third = SymEngine::div(SymEngine::one, n(3));
        const auto half = SymEngine::div(q, n(2));
        const auto [top, bottom] = fraction_of(SymEngine::add(SymEngine::pow(half, n(2)), SymEngine::div(SymEngine::pow(p, n(3)), n(27))));
        const auto inside = simplest_fraction(top, bottom);
        const auto root = SymEngine::sqrt(inside);
        const auto one = substitute_real(SymEngine::sub(
            SymEngine::pow(SymEngine::sub(root, half), third), SymEngine::pow(SymEngine::add(root, half), third)
        ), {});
        check_length(str(one));
        const auto [over, under] = fraction_of(SymEngine::div(q, p));
        return {
            inside, one, SymEngine::mul(n(2), SymEngine::sqrt(SymEngine::div(SymEngine::neg(p), n(3)))),
            SymEngine::acos(SymEngine::mul(
                simplest_fraction(SymEngine::mul(n(3), over), SymEngine::mul(n(2), under)), SymEngine::sqrt(SymEngine::div(n(-3), p))
            ))
        };
    }

    static std::vector<Expr> values_of(const std::vector<Found> &roots)
    {
        std::vector<Expr> values;
        for (const auto &each : roots) {
            values.push_back(each.value);
        }
        return values;
    }

    // a*v**3 + b*v**2 + ... = 0 as t**3 + p*t + q = 0, with t = v - shift.
    void tell_simple(const std::vector<Expr> &typed, const Var &v, const std::string &simple, const Var &t, const Expr &shift)
    {
        const auto before = ordered(polynomial_from(typed, v), v) + " = 0";
        if (before != simple) {
            const bool is_moved = !SymEngine::eq(*t, *v);
            how_.operation(
                is_moved ? "substitution" : "divide_both_sides", before, simple,
                is_moved ? equation_str(t, SymEngine::sub(v, shift)) : str(typed.back())
            );
        }
    }

    void undo_shift(std::vector<Found> &roots, const Var &v, const Var &t, const Expr &shift)
    {
        if (SymEngine::eq(*t, *v)) {
            return;
        }
        const auto before = roots_str(t, values_of(roots));
        for (auto &each : roots) {
            each.value = SymEngine::add(shift, each.value);
        }
        if (trace_ != nullptr) {
            how_.add("undo_substitution", before, roots_str(v, values_of(roots)), true);
        }
    }

    // p = a, q = 1. In capitals when p is a letter of the equation.
    std::string named_coefficients(const std::vector<std::pair<std::string, Expr>> &coefficients) const
    {
        const bool is_taken = std::any_of(coefficients.begin(), coefficients.end(), [&](const auto &each) {
            return letters_.count(SymEngine::symbol(each.first)) > 0;
        });
        std::string out;
        for (const auto &[name, value] : coefficients) {
            const auto shown = is_taken ? std::string(1, static_cast<char>(name.front() - 'a' + 'A')) : name;
            out += (out.empty() ? "" : ", ") + shown + " = " + str(value);
        }
        return out;
    }

    // Cardano's formula for the one solution of v**3 + b*v**2 + c*v + d = 0, and
    // with cosines when there are three, which are not real numbers in his.
    std::vector<Found> cubic_roots(const std::vector<Expr> &coefficients, const Var &v, const Conditions &given)
    {
        const auto &[d, c, b, a] = std::tie(coefficients[0], coefficients[1], coefficients[2], coefficients[3]);
        const auto n = [](long number) { return SymEngine::integer(number); };
        const auto power = [&](const Expr &base, long exponent) { return SymEngine::pow(base, n(exponent)); };
        const auto shift = simplest_fraction(SymEngine::neg(b), SymEngine::mul(n(3), a));
        const auto p = simplest_fraction(
            SymEngine::sub(SymEngine::mul({n(3), a, c}), power(b, 2)), SymEngine::mul(n(3), power(a, 2))
        );
        const auto q = simplest_fraction(
            SymEngine::add({SymEngine::mul(n(2), power(b, 3)), SymEngine::mul({n(-9), a, b, c}), SymEngine::mul({n(27), power(a, 2), d})}),
            SymEngine::mul(n(27), power(a, 3))
        );
        std::vector<Found> roots;
        if (equivalent(p, SymEngine::zero)) {
            roots = {{exact_root(SymEngine::expand(SymEngine::neg(q)), 3), given}};
        } else {
            const auto formula = cubic_formula(p, q);
            const bool is_apart = !is_zero_with(p, q) || try_special(p);
            roots.push_back({formula.one, with(given, formula.inside, is_apart ? Relation::positive : Relation::not_negative)});
            const auto three = with(with(given, SymEngine::neg(formula.inside), Relation::not_negative), SymEngine::neg(p), Relation::positive);
            for (long k = 0; k < 3; ++k) {
                const auto turned = SymEngine::div(SymEngine::sub(formula.angle, SymEngine::mul(n(2 * k), SymEngine::pi)), n(3));
                roots.push_back({SymEngine::mul(formula.size, SymEngine::cos(SymEngine::expand(turned))), three});
            }
            drop_impossible(roots);
        }
        const auto t = equivalent(shift, SymEngine::zero) ? v : in_new_unknown(v);
        if (trace_ != nullptr) {
            const auto simple = ordered(polynomial_from({q, p, SymEngine::zero, SymEngine::one}, t), t) + " = 0";
            tell_simple(coefficients, v, simple, t, shift);
            how_.add("identify_coefficients", simple, named_coefficients({{"p", p}, {"q", q}}));
            how_.add("cubic_formula", simple, roots_str(t, values_of(roots)), true);
        }
        undo_shift(roots, v, t, shift);
        return roots;
    }

    // An expression in the given names, such as p**2 - 4*r, as a simplest fraction.
    static Expr formula(const std::string &text, const std::map<std::string, Expr> &values)
    {
        SymEngine::map_basic_basic given;
        for (const auto &[name, value] : values) {
            given[SymEngine::symbol(name)] = value;
        }
        const auto [top, bottom] = fraction_of(parse(text)->xreplace(given));
        return simplest_fraction(top, bottom);
    }

    // a/2 for a**2/4. Null when it is not a square.
    static Expr square_root_of_fraction(const Expr &square)
    {
        const auto [top, bottom] = fraction_of(square);
        const auto root = square_root_of(SymEngine::expand(SymEngine::mul(top, bottom)));
        return root.is_null() ? root : simplest_fraction(root, bottom);
    }

    std::vector<Found> quartic_roots(const std::vector<Expr> &coefficients, const Var &v, const Conditions &given)
    {
        const std::map<std::string, Expr> typed{
            {"a", coefficients[4]}, {"b", coefficients[3]}, {"c", coefficients[2]}, {"d", coefficients[1]}, {"k", coefficients[0]},
        };
        const auto shift = formula("-b/(4*a)", typed);
        const auto p = formula("(8*a*c - 3*b**2)/(8*a**2)", typed);
        const auto q = formula("(b**3 - 4*a*b*c + 8*a**2*d)/(8*a**3)", typed);
        const auto r = formula("(256*a**3*k - 3*b**4 - 64*a**2*b*d + 16*a*b**2*c)/(256*a**4)", typed);
        const bool is_even = equivalent(q, SymEngine::zero);
        // With 4*a*t, which has no denominators.
        auto known_square = is_even ? Expr() : resolvent_root(
            formula("2*(8*a*c - 3*b**2)", typed), formula("8*(b**3 - 4*a*b*c + 8*a**2*d)", typed),
            formula("256*a**3*k - 3*b**4 - 64*a**2*b*d + 16*a*b**2*c", typed)
        );
        if (!known_square.is_null()) {
            known_square = formula("m/(16*a**2)", {{"m", known_square}, {"a", coefficients[4]}});
        }
        if (const auto u = known_square.is_null() ? Expr() : square_root_of_fraction(known_square); !u.is_null()) {
            if (const auto roots = roots_of_quadratics(coefficients, v, given, {{"p", p}, {"q", q}, {"u", u}, {"t", SymEngine::sub(v, shift)}})) {
                return *roots;
            }
        }
        const auto t = equivalent(shift, SymEngine::zero) ? v : in_new_unknown(v);
        const auto simple = polynomial_from({r, q, p, SymEngine::zero, SymEngine::one}, t);
        if (trace_ != nullptr) {
            tell_simple(coefficients, v, ordered(simple, t) + " = 0", t, shift);
        }
        const bool is_easier = !SymEngine::eq(*t, *v) && (is_even || letters_of(simple).size() == 1);
        auto roots = is_easier ? told_roots_of(simple, t, given) : ferrari_roots(p, q, r, known_square, t, given);
        undo_shift(roots, v, t, shift);
        return roots;
    }

    // The discriminant for the other two solutions of the resolvent, when m is one.
    static constexpr char other_solutions[] = "(2*p + m)**2 - 4*(p**2 - 4*r + m*(2*p + m))";

    // A solution of the resolvent without roots, a square if there is one: then
    // the quartic is a product of two quadratics.
    Expr resolvent_root(const Expr &p, const Expr &q, const Expr &r) const
    {
        static const auto m = SymEngine::symbol("__mathsdk_m");
        const auto resolvent = formula("m**3 + 2*p*m**2 + (p**2 - 4*r)*m - q**2", {{"p", p}, {"q", q}, {"r", r}, {"m", m}});
        const auto found = root_in_letters(SymEngine::expand(fraction_of(resolvent).first), m);
        if (!found) {
            return Expr();
        }
        const auto first = simplest_fraction(found->first, found->second);
        const auto others = square_root_of_fraction(formula(other_solutions, {{"p", p}, {"r", r}, {"m", first}}));
        if (!others.is_null() && square_root_of_fraction(first).is_null()) {
            for (const auto &side : {others, SymEngine::neg(others)}) {
                const auto other = formula("(s - 2*p - m)/2", {{"p", p}, {"m", first}, {"s", side}});
                if (!square_root_of_fraction(other).is_null()) {
                    return other;
                }
            }
        }
        return first;
    }

    // With t**2 + u*t + (p + u**2 - q/u)/2 as one of the factors.
    std::optional<std::vector<Found>> roots_of_quadratics(
        const std::vector<Expr> &coefficients,
        const Var &v,
        const Conditions &given,
        const std::map<std::string, Expr> &names
    )
    {
        const auto poly = polynomial_from(coefficients, v);
        const auto first = fraction_of(formula("t**2 + u*t + (p + u**2 - q/u)/2", names));
        const auto factor = SymEngine::expand(first.first);
        auto all = names;
        all.insert({{"a", coefficients.back()}, {"b", first.second}});
        const auto other = formula("a*b*(t**2 - u*t + (p + u**2 + q/u)/2)", all);
        if (!SymEngine::is_polynomial(*other, {v})
            || !equivalent(SymEngine::expand(SymEngine::mul(factor, other)), SymEngine::expand(poly))) {
            return std::nullopt;
        }
        return roots_of_both(poly, factor, other, v, given);
    }

    // Ferrari's method for v**4 + p*v**2 + q*v + r = 0: with a solution m > 0 of the
    // resolvent, it is a product of two quadratics in v that have sqrt(m). The
    // sign of the discriminant tells how many solutions are real.
    std::vector<Found> ferrari_roots(
        const Expr &p,
        const Expr &q,
        const Expr &r,
        const Expr &known_square,
        const Var &v,
        const Conditions &given
    )
    {
        std::map<std::string, Expr> names{{"p", p}, {"q", q}, {"r", r}};
        if (!known_square.is_null()) {
            names["m"] = known_square;
        }
        const auto value = [&](const std::string &text) { return formula(text, names); };
        const auto simple = ordered(polynomial_from({r, q, p, SymEngine::zero, SymEngine::one}, v), v) + " = 0";
        auto conditions = given;
        std::vector<Found> without_linear;
        if (has_letters(q)) {
            conditions = with(given, q, Relation::nonzero);
            if (!try_special(q)) {
                without_linear = roots_of(
                    polynomial_from({r, SymEngine::zero, p, SymEngine::zero, SymEngine::one}, v), v, with(given, q, Relation::zero)
                );
            }
        }

        // With a known m, the sign is the one for the other two.
        const auto discriminant = value(
            known_square.is_null() ? "16*p**4*r - 4*p**3*q**2 - 128*p**2*r**2 + 144*p*q**2*r - 27*q**4 + 256*r**3" : other_solutions
        );
        auto two = with(given, SymEngine::neg(discriminant), Relation::positive);
        auto sign = q;
        if (const auto over = known_square.is_null() ? q : value("q/m"); !known_square.is_null() && !has_letters(fraction_of(over).second)) {
            two.push_back({known_square, Relation::nonzero});
            sign = over;
        }
        auto four = with(conditions, discriminant, Relation::not_negative);
        four.push_back({SymEngine::neg(p), Relation::positive});
        four.push_back({value("p**2 - 4*r"), Relation::positive});
        // The resolvent as w**3 + of_line*w + of_constant = 0, with w = m + 2*p/3.
        const auto of_line = value("-p**2/3 - 4*r");
        const auto of_constant = value("-2*p**3/27 + 8*p*r/3 - q**2");
        const auto m = unused_name({"m", "n", "w", "z"}, v);
        const auto in_m = [&](const Expr &w) { return SymEngine::sub(w, SymEngine::mul(SymEngine::rational(2, 3), p)); };
        auto when_two = known_square;
        auto when_four = known_square;
        bool may_be_triple = false;
        if (known_square.is_null() && equivalent(of_line, SymEngine::zero)) {
            when_two = in_m(exact_root(SymEngine::expand(SymEngine::neg(of_constant)), 3));
            may_be_triple = true;
        } else if (known_square.is_null()) {
            const auto [inside, one, size, angle] = cubic_formula(of_line, of_constant);
            when_two = in_m(one);
            when_four = in_m(SymEngine::mul(size, SymEngine::cos(SymEngine::expand(SymEngine::div(angle, SymEngine::integer(3))))));
            four.push_back({SymEngine::neg(of_line), Relation::positive});
            may_be_triple = is_zero_with(of_line, of_constant);
        }
        const auto sizes = [&](const Expr &square) {
            const auto outside = outside_root(square);
            return known_square.is_null()
                ? Expr(SymEngine::sqrt(square))
                : SymEngine::mul(outside, SymEngine::sqrt(SymEngine::expand(SymEngine::div(square, SymEngine::mul(outside, outside)))));
        };
        const auto half = [](const Expr &expr) { return SymEngine::div(expr, SymEngine::integer(2)); };
        // -u/2 + sqrt(2*q/u - u**2 - 2*p)/2 and -u/2 - sqrt(2*q/u - u**2 - 2*p)/2.
        const auto both = [&](const Expr &square, int side) {
            const auto u = SymEngine::mul(SymEngine::integer(side), sizes(square));
            const auto inside = SymEngine::add(
                SymEngine::expand(SymEngine::sub(SymEngine::mul(SymEngine::integer(-2), p), square)),
                SymEngine::div(SymEngine::mul(SymEngine::integer(2), q), u)
            );
            const auto root = half(SymEngine::sqrt(inside));
            return std::vector<Expr>{SymEngine::sub(root, half(u)), SymEngine::sub(SymEngine::neg(root), half(u))};
        };
        const auto y = SymEngine::constant(unknown_name);
        const auto polynomial = fraction_of(formula("y**4 + p*y**2 + q*y + r", {{"p", p}, {"q", q}, {"r", r}, {"y", y}})).first;
        const auto of_discriminant = fraction_of(discriminant);
        const auto of_linear = fraction_of(q);
        const auto breaks = SymEngine::mul({of_discriminant.first, of_discriminant.second, of_linear.first, of_linear.second});
        const auto name = SymEngine::constant(m->get_name());
        const auto add = [&](std::vector<Found> &roots, const Expr &square, int side, const Conditions &needed) {
            const auto full = both(square, side);
            const auto in_name = both(name, side);
            for (std::size_t i = 0; i < full.size(); ++i) {
                const auto root = known_square.is_null()
                    ? SymEngine::function_symbol(named_root, SymEngine::vec_basic{full[i], in_name[i], name, square, polynomial, breaks})
                    : full[i];
                roots.push_back({root, needed});
            }
        };

        std::vector<Found> roots;
        if (told_once(two)) {
            add(roots, when_two, 1, with(two, sign, Relation::positive));
            add(roots, when_two, -1, with(two, SymEngine::neg(sign), Relation::positive));
        }
        if (!when_four.is_null() && told_once(four)) {
            add(roots, when_four, 1, four);
            add(roots, when_four, -1, four);
        }
        // t is the only solution when it is a double one and the others are not real.
        std::vector<Found> repeated;
        const auto is_alone = with(conditions, value("2*p**3 - 8*p*r + 9*q**2"), Relation::positive);
        for (const auto &each : known_square.is_null() ? std::vector{discriminant} : std::vector{discriminant, value("3*m**2 + 4*p*m + p**2 - 4*r")}) {
            repeated.push_back({value("-q*(p**2 + 12*r)/(2*p**3 - 8*p*r + 9*q**2)"), with(is_alone, each, Relation::zero)});
        }
        if (may_be_triple) {
            const auto triple = with(with(conditions, of_line, Relation::zero), value("8*p**3 + 27*q**2"), Relation::zero);
            repeated.push_back({value("-3*q/(4*p)"), triple});
            repeated.push_back({value("9*q/(4*p)"), triple});
        }
        drop_impossible(roots);
        drop_impossible(repeated);

        if (trace_ != nullptr && !roots.empty()) {
            const auto resolvent = ordered(SymEngine::expand(polynomial_from(
                {SymEngine::expand(value("-q**2")), value("p**2 - 4*r"), value("2*p"), SymEngine::one}, m
            )), m) + " = 0";
            how_.add("identify_coefficients", simple, named_coefficients({{"p", p}, {"q", q}, {"r", r}}));
            how_.add("resolvent_cubic", simple, resolvent);
            if (!known_square.is_null()) {
                how_.add("solve_polynomial", resolvent, equation_str(m, known_square), true);
            } else {
                std::string cases;
                for (const auto &[square, needed] : {std::pair{when_two, two}, std::pair{when_four, four}}) {
                    if (!square.is_null() && told_once(needed)) {
                        cases += (cases.empty() ? "" : ", ") + solution_if(equation_str(m, square), needed);
                    }
                }
                how_.add("cubic_formula", resolvent, cases, true);
            }
            const Expr square = known_square.is_null() ? Expr(m) : known_square;
            std::string product;
            for (const int side : {1, -1}) {
                const auto u = SymEngine::mul(SymEngine::integer(side), sizes(square));
                const auto constant = SymEngine::add({half(p), half(square), SymEngine::neg(half(SymEngine::div(q, u)))});
                product += (product.empty() ? "" : "*") + wrap(ordered(polynomial_from({constant, u, SymEngine::one}, v), v));
            }
            how_.add("factor", simple, product + " = 0", true);
            how_.add("quadratic_formula", product + " = 0", roots_str(v, values_of(roots)), true);
        }
        if (trace_ != nullptr && !repeated.empty()) {
            std::string cases;
            for (const auto &each : repeated) {
                cases += (cases.empty() ? "" : ", ") + solution_if(equation_str(v, each.value), each.conditions);
            }
            how_.add("repeated_solution", simple, cases, true);
        }
        roots.insert(roots.end(), repeated.begin(), repeated.end());
        roots.insert(roots.end(), without_linear.begin(), without_linear.end());
        return roots;
    }

    void drop_impossible(std::vector<Found> &roots)
    {
        roots.erase(std::remove_if(roots.begin(), roots.end(), [&](const auto &each) { return !told_once(each.conditions); }), roots.end());
    }

    std::string solution_if(const std::string &solution, Conditions conditions)
    {
        auto out = solution;
        conditions.erase(std::remove_if(conditions.begin(), conditions.end(), [&](const auto &each) {
            return SymEngine::has_symbol(*each.value, *x_);
        }), conditions.end());
        const auto needed = told_once(conditions).value_or(std::vector<std::string>{});
        for (std::size_t i = 0; i < needed.size(); ++i) {
            out += (i == 0 ? " if " : " and ") + needed[i];
        }
        return out;
    }

public:
    // x != 0 for a root of x**4 + b*x + a = 0 as a != 0: the values of a where one of
    // its roots is 0 are solved on their own.
    void use_special_exclusions(Found &root)
    {
        const auto named = named_root_in(root.value);
        if (named.is_null()) {
            return;
        }
        static const auto y = SymEngine::symbol(unknown_name);
        for (auto &each : root.conditions) {
            if (each.relation != Relation::nonzero || !SymEngine::has_symbol(*each.value, *x_)) {
                continue;
            }
            const auto top = SymEngine::expand(fraction_of(SymEngine::subs(each.value, {{x_, root.value}})->xreplace({{named, y}})).first);
            if (!named_root_in(top).is_null() || !SymEngine::is_polynomial(*top, {y})) {
                continue;
            }
            const auto product = SymEngine::has_symbol(*top, *y) ? resultant(in_symbols(argument(named, Named::polynomial)), top, y) : top;
            if (!equivalent(product, SymEngine::zero) && try_special(product)) {
                each.value = product;
            }
        }
    }

private:
    // Whether p and q may be 0 for the same values of the letters.
    static bool is_zero_with(const Expr &p, const Expr &q)
    {
        const auto [of_p, under_p] = fraction_of(p);
        const auto [of_q, under_q] = fraction_of(q);
        if (!has_letters(of_p) || !has_letters(of_q)) {
            return false;
        }
        auto symbols = SymEngine::free_symbols(*of_p);
        symbols.merge(SymEngine::free_symbols(*of_q));
        const auto letter = SymEngine::rcp_static_cast<const SymEngine::Symbol>(*symbols.begin());
        try {
            return symbols.size() > 1 || !SymEngine::is_polynomial(*of_p, {letter}) || !SymEngine::is_polynomial(*of_q, {letter})
                || SymEngine::has_symbol(*common_divisor(SymEngine::expand(of_p), SymEngine::expand(of_q), letter), *letter);
        } catch (const SymEngine::NotImplementedError &) {
            return true;
        }
    }

    // With the steps that trace_solve knows when there are no others.
    std::vector<Found> told_roots_of(const Expr &poly, const Var &v, const Conditions &given)
    {
        const auto told_before = how_.size();
        const auto roots = roots_of(poly, v, given);
        if (trace_ != nullptr && how_.size() == told_before) {
            trace_solve(ordered(poly, v) + " = 0", v, in_short(poly), in_short(values_of(roots)), how_, false);
        }
        return roots;
    }

    std::vector<Found> roots_of_both(const Expr &poly, const Expr &factor, const Expr &rest, const Var &v, const Conditions &given)
    {
        const auto is_zero = [&](const Expr &each) { return ordered(each, v) + " = 0"; };
        if (trace_ != nullptr) {
            const auto product = wrap(ordered(factor, v)) + "*" + wrap(ordered(rest, v)) + " = 0";
            how_.add("factor", is_zero(poly), product, true);
            how_.add("zero_product", product, is_zero(factor) + ", " + is_zero(rest), true);
        }
        auto roots = told_roots_of(factor, v, given);
        const auto others = told_roots_of(rest, v, given);
        roots.insert(roots.end(), others.begin(), others.end());
        return roots;
    }

    // Nothing when no factor is found.
    std::optional<std::vector<Found>> roots_of_factors(const Expr &poly, const Var &v, const Conditions &given)
    {
        // x**3 - a*x**2 - x + a as (x**2 - 1)*(x - a): what does not depend on the
        // letter is a common divisor of what multiplies each of its powers.
        const auto letters = letters_of(poly);
        const auto other = SymEngine::eq(*letters.front(), *v) ? letters.back() : letters.front();
        if (letters.size() == 2 && SymEngine::is_polynomial(*poly, {other})) {
            Expr common = SymEngine::zero;
            try {
                for (const auto &each : coefficients_of(poly, other)) {
                    common = common_divisor(each, common, v);
                }
            } catch (const SymEngine::NotImplementedError &) {
                common = SymEngine::one;
            }
            if (SymEngine::has_symbol(*common, *v)) {
                return roots_of_both(poly, common, divide_polynomials(poly, common, v, nullptr).quotient, v, given);
            }
        }
        const auto root = root_in_letters(poly, v);
        if (!root) {
            return std::nullopt;
        }
        const auto [top, bottom] = fraction_of(simplest_fraction(root->first, root->second));
        const auto factor = SymEngine::expand(SymEngine::sub(SymEngine::mul(bottom, v), top));
        const auto coefficients = coefficients_of(poly, v);
        std::vector<Expr> rest(coefficients.size() - 1);
        Expr carry = SymEngine::zero;
        for (auto power = rest.size(); power-- > 0;) {
            carry = simplest_fraction(SymEngine::add(coefficients[power + 1], SymEngine::mul(top, carry)), bottom);
            rest[power] = carry;
        }
        const auto quotient = SymEngine::expand(polynomial_from(rest, v));
        if (!SymEngine::eq(*SymEngine::expand(SymEngine::mul(factor, quotient)), *SymEngine::expand(poly))) {
            return std::nullopt;
        }
        return roots_of_both(poly, factor, quotient, v, given);
    }

    void explain_roots(const std::string &equation, const Var &v, const Expr &zero, const std::vector<Expr> &values)
    {
        if (how_.empty()) {
            return trace_solve(equation, v, in_short(zero), in_short(values), *trace_, false);
        }
        const auto moved = ordered(zero, v) + " = 0";
        trace_->add("move_terms", equation, moved);
        trace_->add("clear_denominators", moved, ordered(SymEngine::expand(numerator_in(zero, v)), v) + " = 0");
        trace_->append(how_);
    }

    void solve_rational(const Expr &lhs, const Expr &rhs, const Expr &zero, const Conditions &given)
    {
        how_.clear();
        const auto roots = roots_of(numerator_in(zero, x_), x_, given);
        std::vector<Expr> values;
        for (const auto &root : roots) {
            if (!SymEngine::eq(*root.value, *x_)) {
                values.push_back(root.value);
            }
            found.push_back(root);
        }
        if (trace_ == nullptr || solved_for(lhs, rhs, x_)) {
            return;
        }
        const bool is_free = values.empty() && !roots.empty();
        if (is_free || !SymEngine::has_symbol(*zero, *x_)) {
            add_step(is_free ? "always_true" : "contradiction", equation_str(lhs, rhs), is_free ? "0 = 0" : "EmptySet");
        } else {
            explain_roots(equation_str(lhs, rhs), x_, SymEngine::sub(lhs, rhs), values);
        }
    }

    bool solve_kernel(
        const Expr &lhs,
        const Expr &rhs,
        const SymEngine::set_basic &wrappers,
        const Conditions &given,
        int depth
    )
    {
        const auto u = in_kernel();
        const auto first = *wrappers.begin();
        auto kernel = kernel_of(SymEngine::sub(lhs, rhs), wrappers, x_, u);
        const bool is_power = SymEngine::is_a<SymEngine::Pow>(*first) && !SymEngine::has_symbol(*first->get_args().front(), *x_);
        if (!kernel && wrappers.size() == 1 && (is_power || is_trigonometric(first))) {
            kernel = Kernel{first, {{first, u}}};
        }
        return kernel && solve_in(*kernel, lhs, rhs, given, depth);
    }

    Var in_kernel() const
    {
        return unused_name({"u", "t", "w", "z", "s", "v"}, x_);
    }

    // a*sin(x) + b*cos(x) = c by the one function of one angle that it has.
    bool solve_trigonometric(
        const Expr &lhs,
        const Expr &rhs,
        const SymEngine::set_basic &wrappers,
        const Conditions &given,
        int depth
    )
    {
        if (!std::all_of(wrappers.begin(), wrappers.end(), is_trigonometric)) {
            return false;
        }
        if (solve_product(lhs, rhs, given, depth) || solve_equal_waves(lhs, rhs, wrappers, given)) {
            return true;
        }
        std::vector<Expr> others;
        for (const auto &each : given) {
            others.push_back(each.value);
        }
        StepTrace steps;
        const auto steps_or_none = trace_ == nullptr ? nullptr : &steps;
        std::vector<Expr> divisors;
        auto in_waves_lhs = lhs;
        auto in_waves_rhs = rhs;
        replace_reciprocals(in_waves_lhs, in_waves_rhs, divisors, x_, steps_or_none);
        const auto simpler = in_single_function(in_waves_lhs, in_waves_rhs, others, x_, in_kernel(), steps_or_none);
        if (!simpler) {
            return false;
        }
        if (trace_ != nullptr) {
            trace_->append(steps);
        }
        auto conditions = given;
        for (std::size_t i = 0; i < given.size(); ++i) {
            conditions[i].value = others[i];
        }
        const auto &[kernel, left, right, undefined, at, leading] = *simpler;
        if (kernel.is_null()) {
            solve(left, right, conditions, depth + 1);
            return true;
        }
        const bool is_solved = solve_in(Kernel{kernel, {{kernel, in_kernel()}}}, left, right, conditions, depth);
        if (!is_solved || undefined.is_null()) {
            return is_solved;
        }
        const bool is_always = equivalent(leading, SymEngine::zero);
        if (is_always || (has_letters(leading) && !try_special(leading))) {
            unwrap(undefined, {at, is_always ? given : with(given, leading, Relation::zero)}, depth);
        }
        return true;
    }

    // tan(x)*(tan(2*x) - a) = 0 by its factors, although they are fractions: what
    // they divide by is not 0 in `given`.
    bool solve_product(const Expr &lhs, const Expr &rhs, const Conditions &given, int depth)
    {
        const auto zero = SymEngine::sub(lhs, rhs);
        std::vector<Expr> factors;
        for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*zero) ? zero->get_args() : SymEngine::vec_basic{}) {
            if (!SymEngine::has_symbol(*factor, *x_)) {
                continue;
            }
            const auto args = factor->get_args();
            if (!SymEngine::is_a<SymEngine::Pow>(*factor)) {
                factors.push_back(factor);
            } else if (!SymEngine::is_a_Number(*args.back())) {
                return false;
            } else if (!SymEngine::down_cast<const SymEngine::Number &>(*args.back()).is_negative()) {
                factors.push_back(args.front());
            }
        }
        if (factors.size() < 2) {
            return false;
        }
        Equations equations;
        for (const auto &factor : factors) {
            equations.emplace_back(factor, SymEngine::zero);
        }
        add_step("zero_product", equation_str(lhs, rhs), equations_str(equations));
        for (const auto &factor : factors) {
            solve(factor, SymEngine::zero, given, depth + 1);
        }
        return true;
    }

    // sin(x + a) = cos(x) is x + a = pi/2 - x + 2*k*pi or x + a = pi/2 + x + 2*k*pi.
    bool solve_equal_waves(const Expr &lhs, const Expr &rhs, const SymEngine::set_basic &wrappers, const Conditions &given)
    {
        if (wrappers.size() != 2 || !std::all_of(wrappers.begin(), wrappers.end(), is_wave)) {
            return false;
        }
        static const auto p = SymEngine::symbol("__mathsdk_first");
        static const auto q = SymEngine::symbol("__mathsdk_second");
        const auto wave = *wrappers.begin();
        const auto other = *wrappers.rbegin();
        const auto angle = wave->get_args().front();
        const auto in_two = SymEngine::expand(SymEngine::subs(SymEngine::sub(lhs, rhs), {{wave, p}, {other, q}}));
        const auto factor = SymEngine::diff(in_two, p);
        const auto of_other = SymEngine::diff(in_two, q);
        const bool is_equal = equivalent(SymEngine::add(factor, of_other), SymEngine::zero);
        const bool is_sum = SymEngine::eq(*in_two, *SymEngine::expand(SymEngine::add(SymEngine::mul(factor, p), SymEngine::mul(of_other, q))));
        if (!is_sum || SymEngine::has_symbol(*in_two, *x_) || (!is_equal && !equivalent(factor, of_other))
            || letters_of(SymEngine::sub(angle, SymEngine::mul(p, other->get_args().front()))).size() == 2) {
            return false;
        }
        const auto first = angle_of(wave, is_equal ? other : SymEngine::neg(other));
        const auto second = SymEngine::is_a<SymEngine::Sin>(*wave) ? SymEngine::sub(SymEngine::pi, first) : SymEngine::neg(first);
        const auto turn = SymEngine::mul(SymEngine::integer(2), SymEngine::pi);
        add_special(factor);
        std::vector<RootFamily> solved;
        for (const auto &each : {first, second}) {
            const auto difference = SymEngine::expand(SymEngine::sub(angle, each));
            const auto slope = SymEngine::expand(SymEngine::diff(difference, x_));
            const auto offset = SymEngine::expand(SymEngine::sub(difference, SymEngine::mul(slope, x_)));
            if (SymEngine::has_symbol(*slope, *x_)) {
                unsupported_angle();
            }
            if (SymEngine::eq(*slope, *SymEngine::zero)) {
                found.push_back({x_, with(given, SymEngine::sub(SymEngine::cos(offset), SymEngine::one), Relation::zero)});
                continue;
            }
            solved.push_back(in_variable({SymEngine::zero, turn}, slope, offset));
            found.push_back({solved.back().value, with_slope(given, slope), solved.back().period});
        }
        if (trace_ != nullptr) {
            const auto general = families_of_angle(angle, {{first, turn}, {second, turn}});
            add_step("equal_angles", equation_str(lhs, rhs), general);
            if (!solved.empty()) {
                add_step("solve_for_variable", general, families_str(solved, x_, letters_));
            }
        }
        return true;
    }

    [[noreturn]] void unsupported_angle() const
    {
        unsupported("an angle that is not a*" + x_->get_name() + " + b is not solved with letters");
    }

    // The x of slope*x + offset = value + k*period.
    static RootFamily in_variable(const RootFamily &angle, const Expr &slope, const Expr &offset)
    {
        const bool is_backwards = SymEngine::is_a_Number(*slope) && SymEngine::down_cast<const SymEngine::Number &>(*slope).is_negative();
        const auto period = SymEngine::div(angle.period, slope);
        return {
            SymEngine::expand(SymEngine::div(SymEngine::sub(angle.value, offset), slope)), is_backwards ? SymEngine::neg(period) : period
        };
    }

    Conditions with_slope(const Conditions &given, const Expr &slope)
    {
        if (!has_letters(slope)) {
            return given;
        }
        add_special(slope);
        return with(given, slope, Relation::nonzero);
    }

    std::string families_of_angle(const Expr &angle, const std::vector<RootFamily> &families) const
    {
        const auto placeholder = SymEngine::symbol("__mathsdk_angle");
        std::string out;
        for (const auto &[value, period] : families) {
            const auto family = families_str({{SymEngine::expand(in_short(value)), period}}, placeholder, letters_);
            out += (out.empty() ? "" : ", ") + str(angle) + family.substr(placeholder->get_name().size());
        }
        return out;
    }

    // Solves an equation that only has x in the kernel.
    bool solve_in(const Kernel &kernel, const Expr &lhs, const Expr &rhs, const Conditions &given, int depth)
    {
        const auto u = in_kernel();
        const auto left = SymEngine::subs(lhs, kernel.replacements);
        const auto right = SymEngine::subs(rhs, kernel.replacements);
        const auto in_u = SymEngine::sub(left, right);
        const auto numerator = SymEngine::expand(numerator_in(in_u, u));
        if (SymEngine::has_symbol(*in_u, *x_) || !SymEngine::is_polynomial(*numerator, {u})) {
            return false;
        }
        how_.clear();
        const auto roots = roots_of(numerator, u, given);
        const auto equation = equation_str(SymEngine::subs(lhs, {{u, kernel.expr}}), SymEngine::subs(rhs, {{u, kernel.expr}}));
        if (roots.size() == 1 && SymEngine::eq(*roots.front().value, *u)) {
            add_step("always_true", equation, "0 = 0");
        }
        if (trace_ != nullptr && !solved_for(left, right, u)) {
            const auto text = ordered(left, u) + " = " + ordered(right, u);
            std::vector<Expr> values;
            Equations undone;
            for (const auto &root : roots) {
                if (!SymEngine::eq(*root.value, *u)) {
                    values.push_back(root.value);
                    undone.emplace_back(kernel.expr, root.value);
                }
            }
            add_step("substitution", equation, text, u->get_name() + " = " + str(kernel.expr));
            explain_roots(text, u, in_u, values);
            if (!undone.empty()) {
                add_step("undo_substitution", roots_str(u, values), equations_str(undone));
            }
        }
        for (const auto &root : roots) {
            // abs(x) = -sqrt(a) only has what abs(x) = sqrt(a) has for a = 0.
            const auto opposite = SymEngine::expand(SymEngine::neg(root.value));
            const bool is_repeated = known_sign(kernel.expr).sign > 0 && known_sign(root.value).sign < 0
                && std::any_of(roots.begin(), roots.end(), [&](const auto &each) { return equivalent(each.value, opposite); });
            if (SymEngine::eq(*root.value, *u)) {
                found.push_back({x_, root.conditions});
            } else if (!is_repeated) {
                unwrap(kernel.expr, root, depth);
            }
        }
        return true;
    }

    // Solves kernel = value.
    void unwrap(const Expr &kernel, const Found &root, int depth)
    {
        const auto inside = kernel->get_args().front();
        const auto &value = root.value;
        const auto equation = equation_str(kernel, value);
        const auto next = [&](const std::string &rule, const Equations &equations, const Conditions &conditions, const std::string &operand = "") {
            add_step(rule, equation, equations_str(equations), operand);
            for (const auto &[left, right] : equations) {
                solve(left, right, conditions, depth + 1);
            }
        };
        if (SymEngine::is_a<SymEngine::Abs>(*kernel)) {
            if (const auto conditions = with_sign(equation, root.conditions, value, Relation::not_negative)) {
                Equations equations{{inside_absolute(kernel), value}};
                if (!SymEngine::eq(*value, *SymEngine::zero)) {
                    equations.emplace_back(inside_absolute(kernel), SymEngine::neg(value));
                }
                next("remove_absolute_value", equations, with_root(*conditions, kernel, value, Expr()));
            }
            return;
        }
        if (is_trigonometric(kernel)) {
            return unwrap_trigonometric(kernel, root);
        }
        if (SymEngine::is_a<SymEngine::Add>(*kernel)) {
            return solve(kernel, value, root.conditions, depth + 1);
        }
        if (SymEngine::is_a<SymEngine::Log>(*kernel)) {
            return next("remove_logarithms", {{inside, exponential_of(value)}}, root.conditions);
        }
        const auto exponent = kernel->get_args().back();
        if (SymEngine::is_a<SymEngine::Rational>(*exponent)) {
            const auto index = SymEngine::div(SymEngine::one, exponent);
            const bool is_even = SymEngine::down_cast<const SymEngine::Integer &>(*index).as_int() % 2 == 0;
            const auto conditions = is_even ? with_sign(equation, root.conditions, value, Relation::not_negative)
                                            : std::optional(root.conditions);
            if (conditions) {
                next(
                    "raise_both_sides", {{inside, without_even_sizes(SymEngine::expand(SymEngine::pow(value, index)))}},
                    with_root(*conditions, kernel, value, is_even ? inside : Expr()), str(index)
                );
            }
            return;
        }
        if (const auto conditions = with_sign(equation, root.conditions, value, Relation::positive)) {
            const bool is_numeric = !has_letters(inside) && !has_letters(value);
            if (is_numeric) {
                return next("equate_exponents", {{exponent, logarithm(value, inside)}}, *conditions);
            }
            // log(a)*x = log(2) for a**x = 2, because log(a) may be 0.
            const auto base = SymEngine::log(inside);
            const auto power = SymEngine::log(value);
            const Equations equations = has_letters(inside)
                ? Equations{{SymEngine::mul(exponent, base), power}}
                : Equations{{exponent, SymEngine::div(power, base)}};
            next(has_letters(inside) ? "logarithm_both_sides" : "equate_exponents", equations, *conditions);
        }
    }

    // sin(x) = a as x = asin(a) + 2*k*pi and x = pi - asin(a) + 2*k*pi, which
    // needs -1 <= a <= 1.
    void unwrap_trigonometric(const Expr &kernel, const Found &root)
    {
        const auto angle = kernel->get_args().front();
        const auto slope = SymEngine::expand(SymEngine::diff(angle, x_));
        const auto offset = SymEngine::expand(SymEngine::sub(angle, SymEngine::mul(slope, x_)));
        if (SymEngine::has_symbol(*slope, *x_) || SymEngine::has_symbol(*offset, *x_)) {
            unsupported_angle();
        }
        const auto equation = equation_str(kernel, root.value);
        if (SymEngine::is_a<SymEngine::Sec>(*kernel) || SymEngine::is_a<SymEngine::Csc>(*kernel)) {
            if (known({root.value, Relation::zero}).value_or(false)) {
                return add_step("contradiction", equation, "EmptySet");
            }
            const Expr wave = SymEngine::is_a<SymEngine::Sec>(*kernel) ? SymEngine::cos(angle) : SymEngine::sin(angle);
            const auto value = simplest_fraction(fraction_of(root.value).second, fraction_of(root.value).first);
            add_step("reciprocal_identity", equation, equation_str(wave, value));
            return unwrap_trigonometric(wave, {value, with(root.conditions, root.value, Relation::nonzero)});
        }
        const bool is_tangent = !is_wave(kernel);
        const auto turn = SymEngine::mul(SymEngine::integer(is_tangent ? 1 : 2), SymEngine::pi);
        auto reference = angle_of(kernel, root.value);
        auto conditions = std::optional(root.conditions);
        if (reference.is_null()) {
            conditions = is_tangent ? conditions : in_range(equation, root.conditions, root.value);
            if (!conditions) {
                return;
            }
            reference = inverse_of(kernel, root.value);
        }
        std::vector<RootFamily> angles{{reference, turn}};
        if (!is_tangent) {
            const RootFamily other{
                SymEngine::is_a<SymEngine::Sin>(*kernel) ? SymEngine::sub(SymEngine::pi, reference) : SymEngine::neg(reference), turn
            };
            const auto both = joined(angles.front(), other);
            angles = both ? std::vector{*both} : std::vector{angles.front(), other};
        }
        conditions = with_slope(*conditions, slope);
        std::vector<RootFamily> solved;
        for (const auto &each : angles) {
            solved.push_back(in_variable(each, slope, offset));
            found.push_back({solved.back().value, *conditions, solved.back().period});
            solved.back().value = in_short(solved.back().value);
        }
        if (trace_ != nullptr) {
            const auto general = families_of_angle(angle, angles);
            add_step("general_solution", equation, general);
            trace_->set_data(trace_->size() - 1, boost::json::object{{"reference_angle", str(reference)}});
            if (!SymEngine::eq(*angle, *x_)) {
                add_step("solve_for_variable", general, families_str(solved, x_, letters_));
            }
        }
    }

    // What sin(x) = value needs: value >= -1 and value <= 1. Nothing when it is
    // known not to be so.
    std::optional<Conditions> in_range(const std::string &equation, const Conditions &given, const Expr &value)
    {
        const auto [top, bottom] = fraction_of(value);
        const auto square = SymEngine::integer(2);
        Conditions needed{
            {SymEngine::expand(SymEngine::add(value, SymEngine::one)), Relation::not_negative},
            {SymEngine::expand(SymEngine::sub(SymEngine::one, value)), Relation::not_negative},
        };
        if (has_letters(bottom)) {
            needed = {{SymEngine::expand(SymEngine::sub(SymEngine::pow(bottom, square), SymEngine::pow(top, square))), Relation::not_negative}};
        }
        auto conditions = given;
        bool is_known = true;
        for (const auto &each : needed) {
            const auto is_met = known(each);
            if (is_met && !*is_met) {
                add_step("contradiction", equation, "EmptySet");
                return std::nullopt;
            }
            if (!is_met) {
                is_known = false;
                conditions.push_back(each);
            }
        }
        if (!is_known) {
            add_step(
                "range_condition", equation,
                condition_str(value, ">=", SymEngine::minus_one) + ", " + condition_str(value, "<=", SymEngine::one)
            );
        }
        return conditions;
    }

    // a*2**x = 3**x by the logarithms of both sides, and a*3**x = 3**(x + 2) as
    // (a - 9)*3**x = 0.
    bool solve_powers(const Expr &lhs, const Expr &rhs, const Expr &zero, const Conditions &given, int depth)
    {
        struct Side
        {
            Expr variable;
            Expr power;
            Expr constant;
            Expr exponent;
            Expr total;
        };
        std::vector<Side> powers;
        for (const auto &term : SymEngine::is_a<SymEngine::Add>(*zero) ? zero->get_args() : SymEngine::vec_basic{}) {
            Side side{SymEngine::zero, SymEngine::one, SymEngine::one, SymEngine::zero, SymEngine::one};
            for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*term) ? term->get_args() : SymEngine::vec_basic{term}) {
                if (!SymEngine::has_symbol(*factor, *x_)) {
                    side.constant = SymEngine::mul(side.constant, factor);
                    continue;
                }
                const auto args = factor->get_args();
                if (!SymEngine::is_a<SymEngine::Pow>(*factor) || SymEngine::has_symbol(*args.front(), *x_)) {
                    return false;
                }
                const auto exponent = SymEngine::expand(args.back());
                const auto fixed = SymEngine::subs(exponent, {{x_, SymEngine::zero}});
                const auto variable = SymEngine::expand(SymEngine::sub(exponent, fixed));
                const auto base = SymEngine::log(args.front());
                side.variable = SymEngine::expand(SymEngine::add(side.variable, SymEngine::mul(variable, base)));
                side.power = SymEngine::mul(side.power, SymEngine::pow(args.front(), variable));
                side.exponent = SymEngine::add(side.exponent, SymEngine::mul(args.back(), base));
                side.total = SymEngine::mul(side.total, SymEngine::pow(args.front(), fixed));
            }
            side.total = SymEngine::mul(side.total, side.constant);
            const auto same = std::find_if(powers.begin(), powers.end(), [&](const auto &each) {
                return equivalent(each.variable, side.variable);
            });
            if (same == powers.end()) {
                powers.push_back(side);
            } else {
                same->total = SymEngine::expand(SymEngine::add(same->total, side.total));
                same->constant = same->total;
                same->exponent = same->variable;
            }
        }
        if (powers.size() == 1) {
            const auto &[variable, power, constant, exponent, total] = powers.front();
            add_step("common_factor", equation_str(lhs, rhs), wrap(str(total)) + "*" + str(power) + " = 0");
            solve_rational(total, SymEngine::zero, without_hidden_zeros(total, x_), given);
            return true;
        }
        if (powers.size() != 2) {
            return false;
        }
        if (has_letters(powers[0].constant) && !has_letters(powers[1].constant)) {
            std::swap(powers[0], powers[1]);
        }
        const auto ratio = SymEngine::neg(SymEngine::div(powers[1].constant, powers[0].constant));
        const auto conditions = with_sign(equation_str(lhs, rhs), given, ratio, Relation::positive);
        add_special(powers[0].constant);
        add_special(powers[1].constant);
        if (conditions) {
            const auto right = SymEngine::add(powers[1].exponent, SymEngine::log(ratio));
            add_step("logarithm_both_sides", equation_str(lhs, rhs), equation_str(powers[0].exponent, right));
            solve(powers[0].exponent, right, *conditions, depth + 1);
        }
        return true;
    }

    // x*log(x) = a as u*exp(u) = a, and x + log(x) = a as x = exp(a - x).
    bool solve_lambert(
        const Expr &lhs,
        const Expr &rhs,
        const SymEngine::set_basic &wrappers,
        const Conditions &given,
        int depth
    )
    {
        const auto equation = equation_str(lhs, rhs);
        const auto &wrapper = *wrappers.begin();
        if (solve_common_factor(lhs, rhs, given, depth)) {
            return true;
        }
        if (wrappers.size() != 1 || !SymEngine::is_a<SymEngine::Log>(*wrapper)) {
            const auto roots = lambert_roots(equation, SymEngine::sub(lhs, rhs), x_, given);
            if (roots) {
                found.insert(found.end(), roots->begin(), roots->end());
            }
            return roots.has_value();
        }
        const auto u = in_kernel();
        const auto inside = wrapper->get_args().front();
        const auto in_two = SymEngine::expand(SymEngine::subs(SymEngine::sub(lhs, rhs), {{wrapper, u}}));
        if (!SymEngine::is_polynomial(*inside, {x_}) || polynomial_degree(inside, x_) != 1 || !SymEngine::is_polynomial(*in_two, {u})) {
            return false;
        }
        const auto of_u = coefficients_of(in_two, u);
        if (of_u.size() == 2 && !SymEngine::has_symbol(*of_u[1], *x_)) {
            const auto value = SymEngine::expand(SymEngine::div(SymEngine::neg(of_u[0]), of_u[1]));
            add_special(of_u[1]);
            add_step("isolate_logarithm", equation, equation_str(wrapper, value));
            add_step("remove_logarithms", equation_str(wrapper, value), equation_str(inside, SymEngine::exp(value)));
            const auto conditions = has_letters(of_u[1]) ? with(given, of_u[1], Relation::nonzero) : given;
            solve(inside, SymEngine::exp(value), conditions, depth + 1);
            return true;
        }
        const auto line = coefficients_of(inside, x_);
        const auto x_of = [&](const Expr &power) { return SymEngine::expand(SymEngine::div(SymEngine::sub(power, line[0]), line[1])); };
        const auto in_u = [&](const Expr &side) {
            return SymEngine::expand(SymEngine::subs(SymEngine::subs(side, {{wrapper, u}}), {{x_, x_of(SymEngine::exp(u))}}));
        };
        const auto before = trace_ == nullptr ? 0 : trace_->size();
        add_step("substitution", equation, equation_str(in_u(lhs), in_u(rhs)), u->get_name() + " = " + str(wrapper));
        const auto roots = lambert_roots(equation_str(in_u(lhs), in_u(rhs)), SymEngine::sub(in_u(lhs), in_u(rhs)), u, given);
        if (!roots) {
            if (trace_ != nullptr) {
                trace_->truncate(before);
            }
            return false;
        }
        add_special(line[1]);
        std::vector<Expr> values;
        std::vector<Expr> solved;
        Equations undone;
        Equations powers;
        for (const auto &[value, conditions, period] : *roots) {
            const auto power = exponential_of(value);
            values.push_back(value);
            undone.emplace_back(wrapper, value);
            powers.emplace_back(inside, power);
            solved.push_back(x_of(power));
            found.push_back({solved.back(), has_letters(line[1]) ? with(conditions, line[1], Relation::nonzero) : conditions});
        }
        if (!roots->empty()) {
            add_step("undo_substitution", roots_str(u, values), equations_str(undone));
            add_step("remove_logarithms", equations_str(undone), equations_str(powers));
            if (!SymEngine::eq(*inside, *x_)) {
                add_step("solve_for_variable", equations_str(powers), roots_str(x_, solved));
            }
        }
        return true;
    }

    // factor*exp(rate*v), where the power is that exponential as it is typed.
    struct ExponentialSide
    {
        Expr rate;
        Expr power;
        Expr factor;
    };

    // (x - a)*2**x + 1 has x - a with the rate log(2) and 1 with the rate 0. Empty
    // when the expression is not a sum of these.
    static std::vector<ExponentialSide> exponential_sides(const Expr &zero, const Var &v)
    {
        std::vector<ExponentialSide> sides;
        const auto expanded = SymEngine::expand(zero);
        for (const auto &term : SymEngine::is_a<SymEngine::Add>(*expanded) ? expanded->get_args() : SymEngine::vec_basic{expanded}) {
            ExponentialSide side{SymEngine::zero, SymEngine::one, SymEngine::one};
            for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*term) ? term->get_args() : SymEngine::vec_basic{term}) {
                const auto args = factor->get_args();
                if (!SymEngine::is_a<SymEngine::Pow>(*factor) || !SymEngine::has_symbol(*args.back(), *v)) {
                    side.factor = SymEngine::mul(side.factor, factor);
                    continue;
                }
                const auto exponent = SymEngine::expand(args.back());
                const auto fixed = SymEngine::subs(exponent, {{v, SymEngine::zero}});
                const auto rate = SymEngine::expand(SymEngine::mul(SymEngine::diff(exponent, v), SymEngine::log(args.front())));
                if (SymEngine::has_symbol(*rate, *v) || SymEngine::has_symbol(*args.front(), *v)) {
                    return {};
                }
                side.rate = SymEngine::expand(SymEngine::add(side.rate, rate));
                side.power = SymEngine::mul(side.power, SymEngine::pow(args.front(), SymEngine::expand(SymEngine::sub(exponent, fixed))));
                side.factor = SymEngine::mul(side.factor, SymEngine::pow(args.front(), fixed));
            }
            if (!SymEngine::is_polynomial(*side.factor, {v})) {
                return {};
            }
            const auto same = std::find_if(sides.begin(), sides.end(), [&](const auto &each) { return equivalent(each.rate, side.rate); });
            if (same == sides.end()) {
                sides.push_back(side);
            } else {
                same->factor = SymEngine::expand(SymEngine::add(same->factor, side.factor));
            }
        }
        return sides;
    }

    // (x + 1)*2**x = a*(x + 1) as (x + 1)*(2**x - a) = 0.
    bool solve_common_factor(const Expr &lhs, const Expr &rhs, const Conditions &given, int depth)
    {
        const auto sides = exponential_sides(SymEngine::sub(lhs, rhs), x_);
        const auto monic = [&](const Expr &poly) {
            std::vector<Expr> out;
            const auto coefficients = coefficients_of(poly, x_);
            for (const auto &each : coefficients) {
                out.push_back(simplest_fraction(each, coefficients.back()));
            }
            return polynomial_from(out, x_);
        };
        Expr factor = SymEngine::zero;
        Expr rest = SymEngine::zero;
        try {
            for (const auto &side : sides) {
                if (!SymEngine::has_symbol(*side.factor, *x_)) {
                    return false;
                }
                factor = common_divisor(monic(side.factor), factor, x_);
            }
            if (!SymEngine::has_symbol(*factor, *x_)) {
                return false;
            }
            factor = monic(factor);
            for (const auto &side : sides) {
                const auto over = divide_polynomials(side.factor, factor, x_, nullptr).quotient;
                rest = SymEngine::add(rest, SymEngine::mul(SymEngine::expand(over), side.power));
            }
        } catch (const SymEngine::NotImplementedError &) {
            return false;
        }
        const auto product = wrap(str(factor)) + "*" + wrap(str(rest)) + " = 0";
        add_step("common_factor", equation_str(lhs, rhs), product);
        add_step("zero_product", product, equations_str({{factor, SymEngine::zero}, {rest, SymEngine::zero}}));
        solve(factor, SymEngine::zero, given, depth + 1);
        solve(rest, SymEngine::zero, given, depth + 1);
        return true;
    }

    // The solutions of c*(v + s)**n = r*exp(l*v), such as v = lambertw(a) for
    // v*exp(v) = a: lambertw(z) is the number w with w*exp(w) = z. There are two for
    // -exp(-1) < z < 0. Nothing when the equation is not one of these.
    std::optional<std::vector<Found>> lambert_roots(const std::string &equation, const Expr &zero, const Var &v, const Conditions &given)
    {
        auto sides = exponential_sides(zero, v);
        if (sides.size() != 2) {
            return std::nullopt;
        }
        if (!SymEngine::has_symbol(*sides[0].factor, *v)) {
            std::swap(sides[0], sides[1]);
        }
        const auto &[line, other] = std::tie(sides[0], sides[1]);
        if (!SymEngine::has_symbol(*line.factor, *v) || SymEngine::has_symbol(*other.factor, *v)) {
            return std::nullopt;
        }
        const auto coefficients = coefficients_of(line.factor, v);
        const auto &leading = coefficients.back();
        const auto n = SymEngine::integer(static_cast<long>(coefficients.size()) - 1);
        const auto shift = simplest_fraction(coefficients[coefficients.size() - 2], SymEngine::mul(n, leading));
        const Expr moved = SymEngine::add(v, shift);
        if (!equivalent(SymEngine::mul(leading, SymEngine::pow(moved, n)), line.factor)) {
            return std::nullopt;
        }

        auto conditions = given;
        const auto needs_nonzero = [&](const Expr &expr) {
            if (!has_letters(expr)) {
                return;
            }
            // log(a) - log(b) = 0 as a - b = 0.
            const auto in_powers = fraction_of(SymEngine::sub(exponential_of(expr), SymEngine::one)).first;
            const bool is_told = try_special(expr);
            if (!is_told) {
                add_special(in_powers);
            }
            conditions = with(conditions, is_told ? expr : in_powers, Relation::nonzero);
        };
        const auto rate = SymEngine::expand(SymEngine::sub(other.rate, line.rate));
        needs_nonzero(leading);
        needs_nonzero(rate);
        const auto ratio = simplest_fraction(SymEngine::neg(other.factor), leading);
        const auto each_rate = SymEngine::div(rate, n);
        if (n->as_int() == 1) {
            return lambert_branches(equation, {ratio, conditions}, n, each_rate, shift, v);
        }
        if (n->as_int() % 2 == 0) {
            const auto with_ratio = with_sign(equation, conditions, ratio, Relation::not_negative);
            if (!with_ratio) {
                return std::vector<Found>{};
            }
            conditions = *with_ratio;
        }
        const auto powers = roots_of_power({ratio, conditions}, n->as_int());
        Equations equations;
        for (const auto &power : powers) {
            equations.emplace_back(moved, SymEngine::mul(power.value, SymEngine::exp(SymEngine::mul(each_rate, v))));
        }
        add_step("nth_root_both_sides", equation, equations_str(equations), str(n));
        std::vector<Found> roots;
        for (std::size_t i = 0; i < powers.size(); ++i) {
            const auto more = lambert_branches(equation_str(equations[i].first, equations[i].second), powers[i], n, each_rate, shift, v);
            roots.insert(roots.end(), more.begin(), more.end());
        }
        return roots;
    }

    // The solutions of v + shift = power*exp(rate*v), for an nth root.
    std::vector<Found> lambert_branches(
        const std::string &equation,
        const Found &power,
        const SymEngine::RCP<const SymEngine::Integer> &n,
        const Expr &rate,
        const Expr &shift,
        const Var &v
    )
    {
        // z = size*exp(exponent), where the size has its sign.
        Expr size = SymEngine::neg(rate);
        auto exponent = SymEngine::neg(SymEngine::mul(rate, shift));
        for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*power.value) ? power.value->get_args() : SymEngine::vec_basic{power.value}) {
            if (SymEngine::is_a<SymEngine::Pow>(*factor) && SymEngine::eq(*factor->get_args().front(), *SymEngine::E)) {
                exponent = SymEngine::add(exponent, factor->get_args().back());
            } else {
                size = SymEngine::mul(size, factor);
            }
        }
        exponent = SymEngine::expand(exponent);
        const auto z = SymEngine::mul(size, exponential_of(exponent));
        const auto w = SymEngine::expand(SymEngine::neg(SymEngine::mul(rate, SymEngine::add(v, shift))));
        const auto form = wrap(str(w)) + "*exp(" + str(w) + ") = " + str(z);
        if (trace_ != nullptr) {
            trace_->add("lambert_form", equation, form);
        }
        const auto sign = known_sign(size).sign;
        auto upper = power.conditions;
        auto lower = power.conditions;
        // lambertw(a*exp(a)) is a, or the other branch is.
        const bool has_known_root = has_letters(size) && equivalent(size, exponent);
        const auto past = SymEngine::expand(SymEngine::add(exponent, SymEngine::one));
        if (has_known_root) {
            upper = with(upper, SymEngine::neg(past), Relation::positive);
            lower = with(with(lower, past, Relation::positive), SymEngine::neg(size), Relation::positive);
        } else if (sign <= 0) {
            // z >= -exp(-1), without the root in z = -sqrt(a) and z = a**(1/3).
            const bool is_odd = n->as_int() % 2 != 0;
            const Expr times = is_odd || sign < 0 ? Expr(n) : Expr(SymEngine::one);
            const auto raised = SymEngine::expand(SymEngine::pow(size, times));
            const auto size_of = is_odd || sign == 0 ? raised : SymEngine::neg(raised);
            const bool is_logarithmic = !has_letters(size) && sign < 0 && has_letters(exponent);
            const Condition reaches{
                is_logarithmic
                    ? SymEngine::expand(SymEngine::neg(SymEngine::add(past, SymEngine::log(SymEngine::neg(size)))))
                    : SymEngine::add(SymEngine::one, SymEngine::mul(size_of, SymEngine::exp(SymEngine::expand(SymEngine::mul(times, past))))),
                Relation::not_negative
            };
            if (!known(reaches)) {
                add_step("range_condition", form, condition_str(z, ">=", SymEngine::neg(SymEngine::exp(SymEngine::minus_one))));
            }
            upper.push_back(reaches);
            lower = with(with(lower, SymEngine::neg(size_of), Relation::positive), reaches.value, reaches.relation);
        }
        const auto lower_branch = SymEngine::function_symbol("lambertw", SymEngine::vec_basic{z, SymEngine::minus_one});
        std::vector<Found> roots;
        std::vector<Expr> branches;
        std::vector<Expr> values;
        std::vector<std::pair<Expr, Conditions>> choices{{SymEngine::lambertw(z), upper}};
        if (sign <= 0) {
            choices.emplace_back(lower_branch, lower);
        }
        if (has_known_root) {
            choices.insert(choices.begin(), {exponent, power.conditions});
        }
        for (const auto &[branch, conditions] : choices) {
            if (!is_possible(conditions)) {
                continue;
            }
            Expr value = SymEngine::eq(*branch, *exponent)
                ? simplest_fraction(SymEngine::neg(SymEngine::add(SymEngine::mul(shift, rate), branch)), rate)
                : SymEngine::expand(SymEngine::neg(SymEngine::add(shift, SymEngine::div(branch, rate))));
            if (const auto exact = has_letters(value) ? Expr() : exact_form(in_full(value)); !exact.is_null()) {
                value = exact;
            }
            branches.push_back(branch);
            values.push_back(value);
            roots.push_back({value, conditions});
        }
        if (roots.empty()) {
            add_step("contradiction", form, "EmptySet");
            return roots;
        }
        if (trace_ != nullptr) {
            std::string told_branches;
            for (const auto &branch : branches) {
                told_branches += (told_branches.empty() ? "" : ", ") + equation_str(w, branch);
            }
            trace_->add("lambert_w", form, told_branches, true);
            trace_->add("solve_for_variable", told_branches, roots_str(v, values));
        }
        return roots;
    }

    void solve_root(const Expr &lhs, const Expr &rhs, const Expr &zero, const Conditions &given, int depth)
    {
        auto best = easiest_root(zero, x_, false);
        if (!best) {
            unsupported(
                "the equation does not reduce to a polynomial in " + x_->get_name()
                + "; math_sdk_solve looks for its solutions once every letter has a value"
            );
        }
        if (best->power == 0) {
            add_step("remove_absolute_value", equation_str(lhs, rhs), str(SymEngine::neg(best->rest)) + " = 0");
            return solve(SymEngine::neg(best->rest), SymEngine::zero, given, depth + 1);
        }
        if (!has_letters(best->factor)) {
            best->rest = SymEngine::expand(SymEngine::div(best->rest, best->factor));
            best->factor = SymEngine::one;
        }
        const auto alone = equation_str(SymEngine::mul(best->factor, best->root), best->rest);
        if (alone != equation_str(lhs, rhs)) {
            add_step("isolate_root", equation_str(lhs, rhs), alone);
        }
        if (SymEngine::is_a<SymEngine::Abs>(*best->root)) {
            // abs(a) = 2*abs(b) is a = 2*b or a = -2*b.
            auto rest = best->rest;
            auto positive = rest;
            for (const auto &other : SymEngine::atoms<SymEngine::Abs>(*rest)) {
                const auto times = SymEngine::expand(SymEngine::div(rest, other));
                if (SymEngine::has_symbol(*other, *x_) && !SymEngine::has_symbol(*times, *x_)) {
                    rest = SymEngine::expand(SymEngine::mul(times, inside_absolute(other)));
                    positive = known({times, Relation::positive}).value_or(false) ? times : positive;
                    break;
                }
            }
            const auto conditions = with_sign(alone, given, SymEngine::mul(best->factor, positive), Relation::not_negative);
            if (!conditions) {
                return;
            }
            const auto left = SymEngine::mul(best->factor, inside_absolute(best->root));
            const Equations equations{{left, rest}, {left, SymEngine::expand(SymEngine::neg(rest))}};
            add_step("remove_absolute_value", alone, equations_str(equations));
            for (const auto &[a, b] : equations) {
                solve(a, b, *conditions, depth + 1);
            }
            return;
        }
        const auto index = SymEngine::integer(best->index);
        const auto conditions = best->index % 2 != 0
            ? std::optional(given)
            : with_sign(
                alone, given, known_sign(best->factor).sign > 0 ? best->rest : SymEngine::mul(best->factor, best->rest),
                Relation::not_negative
            );
        if (!conditions) {
            return;
        }
        const auto left = SymEngine::mul(
            SymEngine::pow(best->factor, index), SymEngine::pow(best->inside, SymEngine::integer(best->power))
        );
        const auto right = SymEngine::pow(best->rest, index);
        add_step("raise_both_sides", alone, equation_str(left, right), str(index));
        // 2*a*sqrt(x) = x + a gives the root too, but not for a = 0.
        const bool is_needed = std::any_of(given.begin(), given.end(), [&](const auto &each) {
            return SymEngine::atoms<SymEngine::Pow>(*each.value).count(best->root) > 0;
        });
        if (has_letters(best->factor) && !is_needed) {
            return solve(left, right, *conditions, depth + 1);
        }
        auto known_root = with_root(
            *conditions, best->root, SymEngine::div(best->rest, best->factor), best->index % 2 == 0 ? best->inside : Expr()
        );
        if (has_letters(best->factor)) {
            add_special(best->factor);
            known_root.push_back({best->factor, Relation::nonzero});
        }
        solve(left, right, known_root, depth + 1);
    }

    Var x_;
    // All the ones in the equation, x too.
    const SymEngine::set_basic &letters_;
    StepTrace *trace_;
    // The steps of a cubic, that trace_solve does not know.
    StepTrace how_;
    std::map<std::string, std::optional<std::vector<std::string>>> told_;
};

struct Solution
{
    Found root;
    std::vector<std::string> conditions;
};

// Every solution of the first one is of the second one.
bool is_within(const Found &inner, const Found &outer)
{
    if (outer.period.is_null()) {
        const auto difference = SymEngine::sub(inner.value, outer.value);
        return inner.period.is_null()
            && (has_letters(difference) ? equivalent(inner.value, outer.value) : is_zero_to_100_digits(difference));
    }
    const auto is_whole = [&](const Expr &length) {
        return SymEngine::is_a<SymEngine::Integer>(*SymEngine::expand(SymEngine::div(length, outer.period)));
    };
    return (inner.period.is_null() || is_whole(inner.period)) && is_whole(SymEngine::sub(inner.value, outer.value));
}

// The solutions with a period in which the conditions on x repeat: cos(x) > 0
// does every 2*pi, and only some of atan(a) + k*pi meet it.
std::vector<Found> in_whole_turns(const Found &root, const Var &x)
{
    if (root.period.is_null()) {
        return {root};
    }
    constexpr long max_turns = 12;
    for (long turns = 1; turns <= max_turns; ++turns) {
        const auto whole = SymEngine::mul(SymEngine::integer(turns), root.period);
        const auto later = SymEngine::add(x, whole);
        const bool repeats = std::all_of(root.conditions.begin(), root.conditions.end(), [&](const auto &each) {
            if (!SymEngine::has_symbol(*each.value, *x)) {
                return true;
            }
            const auto there = with_expanded_arguments(SymEngine::subs(each.value, {{x, later}}));
            const bool has_sign = each.relation == Relation::not_negative || each.relation == Relation::positive;
            return equivalent(there, each.value) || (!has_sign && equivalent(there, SymEngine::neg(each.value)));
        });
        if (!repeats) {
            continue;
        }
        std::vector<Found> out;
        for (long turn = 0; turn < turns; ++turn) {
            const auto shift = SymEngine::mul(SymEngine::integer(turn), root.period);
            out.push_back({SymEngine::add(root.value, shift), root.conditions, whole});
        }
        return out;
    }
    unsupported("only some turns of a periodic solution meet the conditions on " + x->get_name());
}

// x = asin(sqrt(a)) + k*pi, for the ones of sin(x) = sqrt(a) and sin(x) = -sqrt(a).
void join_turns(std::vector<Solution> &solutions)
{
    for (std::size_t first = 0; first < solutions.size(); ++first) {
        for (std::size_t second = first + 1; second < solutions.size(); ++second) {
            auto &a = solutions[first];
            const auto &b = solutions[second];
            if (a.root.period.is_null() || b.root.period.is_null() || a.conditions != b.conditions) {
                continue;
            }
            if (const auto both = joined({a.root.value, a.root.period}, {b.root.value, b.root.period})) {
                a.root.value = both->value;
                a.root.period = both->period;
                solutions.erase(solutions.begin() + static_cast<std::ptrdiff_t>(second));
                second = first;
            }
        }
    }
    for (auto &[root, conditions] : solutions) {
        if (!root.period.is_null() && !has_letters(root.value) && !has_letters(root.period)) {
            root.value = reduced(root.value, root.period);
        }
    }
}

// a and 0 for "a = 0".
SymEngine::map_basic_basic known_letters(const std::vector<std::string> &conditions)
{
    SymEngine::map_basic_basic letters;
    for (const auto &each : conditions) {
        const auto at = each.find(" = ");
        if (at != std::string::npos && each.find_first_of(" (*/") == at) {
            letters[parse(each.substr(0, at))] = parse(each.substr(at + 3));
        }
    }
    return letters;
}

// x = 0 if a = 0, for x = 2*a if a = 0, unless x = a if a >= 0 has it already.
void use_known_letters(std::vector<Solution> &solutions, const Var &x)
{
    for (std::size_t i = solutions.size(); i-- > 0;) {
        auto &solution = solutions[i];
        const auto letters = known_letters(solution.conditions);
        if (letters.empty() || SymEngine::eq(*solution.root.value, *x)) {
            continue;
        }
        const auto there = [&](const Solution &each) {
            const auto &period = each.root.period;
            return Found{
                SymEngine::expand(SymEngine::subs(each.root.value, letters)), {}, period.is_null() ? period : SymEngine::subs(period, letters)
            };
        };
        const auto here = there(solution);
        const bool is_repeated = std::any_of(solutions.begin(), solutions.end(), [&](const auto &other) {
            if (&other == &solution || SymEngine::eq(*other.root.value, *x)) {
                return false;
            }
            auto needed = other.root.conditions;
            for (const auto &[letter, known_one] : letters) {
                needed = at(needed, letter, known_one);
            }
            needed = at(needed, x, here.value);
            // 1/a has no value to compare for a = 0.
            if (!is_possible(needed) || !is_within(here, there(other))) {
                return false;
            }
            const auto conditions = told(needed);
            return conditions
                && std::all_of(conditions->begin(), conditions->end(), [&](const auto &each) {
                       return std::find(solution.conditions.begin(), solution.conditions.end(), each) != solution.conditions.end();
                   });
        });
        if (is_repeated) {
            solutions.erase(solutions.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            solution.root.value = here.value;
            solution.root.period = here.period;
        }
    }
}

// x = 1 if a >= -1, for x = 1 if a >= -1 and a != 0 and x = 1 if a = 0.
void join_special_values(std::vector<Solution> &solutions)
{
    for (std::size_t special = solutions.size(); special-- > 0;) {
        const auto &conditions = solutions[special].conditions;
        for (std::size_t general = 0; general < special; ++general) {
            auto &wider = solutions[general].conditions;
            const auto excluded = std::find_if(wider.begin(), wider.end(), [&](const auto &each) {
                const auto at = each.find(" != ");
                return at != std::string::npos
                    && std::find(conditions.begin(), conditions.end(), each.substr(0, at) + " = " + each.substr(at + 4)) != conditions.end();
            });
            if (excluded == wider.end() || !is_within(solutions[special].root, solutions[general].root)) {
                continue;
            }
            const auto letter = excluded->substr(0, excluded->find(' '));
            const auto of_others = [&](const std::vector<std::string> &all) {
                std::vector<std::string> others;
                std::copy_if(all.begin(), all.end(), std::back_inserter(others), [&](const auto &each) {
                    return each.rfind(letter + " ", 0) != 0 || std::string("<>!=").find(each[letter.size() + 1]) == std::string::npos;
                });
                return others;
            };
            if (of_others(wider) == of_others(conditions)) {
                wider.erase(excluded);
                // It has a value where a/(a - 1) - 1/(a - 1) has none.
                solutions[general].root.value = solutions[special].root.value;
                solutions.erase(solutions.begin() + static_cast<std::ptrdiff_t>(special));
                break;
            }
        }
    }
}

// The solutions for any values of the letters, and then the ones that are only
// there for the special values.
std::vector<Solution> solutions_of(
    const Expr &lhs,
    const Expr &rhs,
    const Conditions &required,
    const Var &x,
    const SymEngine::set_basic &letters,
    StepTrace *trace,
    int depth
)
{
    constexpr int max_letters = 4;
    if (depth > max_letters) {
        unsupported("the solutions depend on too many letters");
    }
    const auto steps_before = trace == nullptr ? 0 : trace->size();
    Cases cases(x, letters, trace);
    cases.solve(lhs, rhs, required, 0);
    for (auto &root : cases.found) {
        cases.use_special_exclusions(root);
    }

    if (trace != nullptr) {
        trace->drop_repeated(steps_before);
    }
    const auto told_once = [&](const Conditions &conditions) { return cases.told_once(conditions); };
    std::vector<Solution> solutions;
    const auto add = [&](Found root) {
        const bool is_free = SymEngine::eq(*root.value, *x);
        auto conditions = told_once(is_free ? root.conditions : at(root.conditions, x, root.value));
        if (const auto known_one = known_letters(conditions.value_or(std::vector<std::string>{})); is_free && known_one.count(x) > 0) {
            root.value = known_one.at(x);
            conditions = told_once(at(root.conditions, x, root.value));
        }
        const bool is_new = conditions && std::none_of(solutions.begin(), solutions.end(), [&](const auto &each) {
            return each.conditions == *conditions && is_within(root, each.root);
        });
        if (is_new) {
            solutions.push_back({root, *conditions});
        }
    };
    for (const auto &root : cases.found) {
        for (const auto &each : in_whole_turns(root, x)) {
            add(each);
        }
    }
    const auto general = solutions;
    for (const auto &each_special : cases.special) {
        const auto &letter = each_special.letter;
        const auto &value = each_special.value;
        auto conditions = at(required, letter, value);
        conditions.insert(conditions.end(), each_special.conditions.begin(), each_special.conditions.end());
        if (!is_possible(conditions)) {
            continue;
        }
        const SymEngine::map_basic_basic here{{letter, value}};
        const auto left = SymEngine::subs(lhs, here);
        const auto right = SymEngine::subs(rhs, here);
        const auto condition = Condition{SymEngine::sub(letter, value), Relation::zero};
        StepTrace steps;
        std::vector<Found> others;
        for (const auto &each : solutions_of(left, right, conditions, x, letters, trace == nullptr ? nullptr : &steps, depth + 1)) {
            const bool is_covered = std::any_of(general.begin(), general.end(), [&](const auto &known_one) {
                const auto there = told_once(at(at(known_one.root.conditions, letter, value), x, each.root.value));
                const auto &period = known_one.root.period;
                return there && (there->empty() || *there == each.conditions)
                    && is_within(each.root, {SymEngine::subs(known_one.root.value, here), {}, period.is_null() ? period : SymEngine::subs(period, here)});
            });
            if (!is_covered) {
                others.push_back({each.root.value, with(each.root.conditions, condition.value, Relation::zero), each.root.period});
            }
        }
        if (others.empty()) {
            continue;
        }
        if (trace != nullptr) {
            trace->operation("special_case", equation_str(lhs, rhs), equation_str(left, right), condition_str(letter, "=", value));
            trace->append(steps);
        }
        for (const auto &root : others) {
            add(root);
        }
    }
    if (depth == 0) {
        join_special_values(solutions);
        use_known_letters(solutions, x);
        join_turns(solutions);
    }
    return solutions;
}

std::string solution_str(const ParametricRoot &root, const Var &x, const SymEngine::set_basic &letters)
{
    return root.period.is_null() ? equation_str(x, root.value) : families_str({{root.value, root.period}}, x, letters);
}

} // namespace

SymEngine::set_basic symbols_of(const std::string &equation)
{
    const auto [lhs, rhs] = sides(equation);
    auto symbols = SymEngine::free_symbols(*lhs);
    symbols.merge(SymEngine::free_symbols(*rhs));
    return symbols;
}

Expr square_root_of(const Expr &square)
{
    const auto letters = letters_of(square);
    if (letters.empty()) {
        return SymEngine::is_a_Number(*square) && SymEngine::down_cast<const SymEngine::Number &>(*square).is_positive()
            ? Expr(SymEngine::sqrt(square))
            : Expr();
    }
    const auto &letter = letters.front();
    if (!SymEngine::is_polynomial(*square, {letter})) {
        return Expr();
    }
    const auto coefficients = coefficients_of(square, letter);
    if (coefficients.empty()) {
        return SymEngine::zero;
    }
    const auto half = (coefficients.size() - 1) / 2;
    const auto leading = square_root_of(coefficients.back());
    if (coefficients.size() % 2 == 0 || leading.is_null()) {
        return Expr();
    }
    std::vector<Expr> root(half + 1, SymEngine::zero);
    root[half] = leading;
    for (auto k = half; k-- > 0;) {
        auto rest = coefficients[half + k];
        for (auto i = k + 1; i < half; ++i) {
            rest = SymEngine::sub(rest, SymEngine::mul(root[i], root[half + k - i]));
        }
        root[k] = SymEngine::expand(SymEngine::div(rest, SymEngine::mul(SymEngine::integer(2), leading)));
    }
    const auto found = polynomial_from(root, letter);
    const auto error = SymEngine::expand(SymEngine::sub(SymEngine::pow(found, SymEngine::integer(2)), square));
    return SymEngine::eq(*error, *SymEngine::zero) ? found : Expr();
}

Expr fraction_in_letters(const Expr &expr)
{
    if (!has_letters(expr)) {
        return expr;
    }
    try {
        const auto [top, bottom] = fraction_of(expr);
        return simplest_fraction(top, bottom);
    } catch (const SymEngine::SymEngineException &) {
        return expr;
    }
}

std::vector<std::string> nonzero_conditions(const std::vector<Expr> &values)
{
    Conditions conditions;
    for (const auto &value : values) {
        if (has_letters(value)) {
            conditions.push_back({without_decimals(value), Relation::nonzero});
        }
    }
    try {
        return told(conditions).value_or(std::vector<std::string>{});
    } catch (const SymEngine::SymEngineException &) {
        std::vector<std::string> plain;
        for (const auto &condition : conditions) {
            plain.push_back(condition_str(condition));
        }
        return plain;
    }
}

std::vector<std::string> root_conditions(const Expr &root, const TypedDomain &domain, const Expr &poly, const Var &x)
{
    std::vector<Expr> values;
    // Where a common factor is 0, any x is a solution.
    for (const auto &letter : letters_of(poly)) {
        if (!SymEngine::eq(*letter, *x) && lowest_power(poly, letter) > 0) {
            values.push_back(letter);
        }
    }
    if (const auto coefficients = coefficients_of(poly, x);
        !coefficients.empty() && has_letters(coefficients.back())
        && std::all_of(coefficients.begin(), coefficients.end(), [&](const auto &each) {
               Expr top;
               Expr bottom;
               const auto quotient = fraction_in_letters(SymEngine::div(each, coefficients.back()));
               SymEngine::as_numer_denom(quotient, SymEngine::outArg(top), SymEngine::outArg(bottom));
               return !has_letters(bottom);
           })) {
        values.push_back(coefficients.back());
    }
    const auto has = [](const std::vector<std::string> &all, const std::string &each) {
        return std::find(all.begin(), all.end(), each) != all.end();
    };
    Conditions own;
    collect_requirements(root, own);
    std::vector<Expr> divided;
    for (const auto &each : own) {
        if (each.relation == Relation::nonzero) {
            divided.push_back(each.value);
        }
    }
    const auto visible = nonzero_conditions(divided);
    std::vector<Expr> typed;
    for (const auto *part : {&domain.denominators, &domain.poles}) {
        for (const auto &each : *part) {
            const auto value = SymEngine::subs(each, {{x, root}});
            if (SymEngine::eq(*value, *each)) {
                typed.push_back(value);
                const auto needed = nonzero_conditions({value});
                if (std::all_of(needed.begin(), needed.end(), [&](const auto &text) { return has(visible, text); })) {
                    continue;
                }
            }
            values.push_back(value);
        }
    }
    const auto given = nonzero_conditions(typed);
    Conditions real;
    for (const auto &each : own) {
        const auto powers = SymEngine::atoms<SymEngine::Pow>(*each.value);
        const bool has_radicals = std::any_of(powers.begin(), powers.end(), [](const auto &power) {
            return !SymEngine::is_a<SymEngine::Integer>(*power->get_args().back());
        });
        if (each.relation != Relation::nonzero) {
            real.push_back(each);
        } else if (const auto needed = nonzero_conditions({each.value});
                   !has_radicals && !std::all_of(needed.begin(), needed.end(), [&](const auto &text) { return has(given, text); })) {
            values.push_back(each.value);
        }
    }
    auto conditions = nonzero_conditions(values);
    // solve gives sqrt(a) for x**2 = a without asking for a >= 0.
    const auto unsaid = told(real).value_or(std::vector<std::string>{});
    conditions.erase(
        std::remove_if(conditions.begin(), conditions.end(), [&](const auto &text) {
            return text.find("!=") == std::string::npos && has(unsaid, text);
        }),
        conditions.end()
    );
    return conditions;
}

Expr with_pythagorean_identity(const Expr &expr)
{
    auto current = SymEngine::expand(expr);
    for (const auto &cosine : SymEngine::atoms<SymEngine::Cos>(*current)) {
        const auto sine = SymEngine::sin(cosine->get_args().front());
        SymEngine::map_basic_basic squares;
        for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*current)) {
            const auto args = power->get_args();
            if (!SymEngine::eq(*args.front(), *cosine) || !SymEngine::is_a<SymEngine::Integer>(*args.back())) {
                continue;
            }
            const auto n = SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).as_int();
            if (n < 2) {
                continue;
            }
            const auto square = SymEngine::sub(SymEngine::one, SymEngine::pow(sine, SymEngine::integer(2)));
            squares[power] = SymEngine::mul(SymEngine::pow(square, SymEngine::integer(n / 2)), SymEngine::pow(cosine, SymEngine::integer(n % 2)));
        }
        if (!squares.empty()) {
            current = SymEngine::expand(current->xreplace(squares));
        }
    }
    return mathsdk::str(current).size() < mathsdk::str(expr).size() ? current : expr;
}

std::string parametric_roots_str(const std::vector<ParametricRoot> &roots, const Var &x, const SymEngine::set_basic &letters)
{
    std::string out;
    for (const auto &root : roots) {
        out += (out.empty() ? "" : ", ") + solution_str(root, x, letters);
        for (std::size_t i = 0; i < root.conditions.size(); ++i) {
            out += (i == 0 ? " if " : " and ") + root.conditions[i];
        }
    }
    return out.empty() ? "EmptySet" : out;
}

static Conditions requirements_of(const TypedDomain &domain)
{
    Conditions required;
    for (const auto &[expressions, relation] : {
             std::pair{&domain.denominators, Relation::nonzero},
             std::pair{&domain.poles, Relation::nonzero},
             std::pair{&domain.radicands, Relation::not_negative},
             std::pair{&domain.logarithms, Relation::positive},
         }) {
        for (const auto &each : *expressions) {
            if (has_letters(each)) {
                required.push_back({without_decimals(each), relation});
            }
        }
    }
    return required;
}

std::optional<std::vector<std::string>> conditions_at(const TypedDomain &domain, const SymEngine::map_basic_basic &solution)
{
    const auto depends = [&](const Expr &value) {
        return std::any_of(solution.begin(), solution.end(), [&](const auto &each) { return SymEngine::has_symbol(*value, *each.first); });
    };
    for (const auto &each : domain.others) {
        const auto value = SymEngine::subs(each, solution);
        if (depends(each) && has_letters(value)) {
            unsupported("the values of the letters that the solution needs cannot be written");
        }
        if (depends(each) && !holds({value, Relation::nonzero})) {
            return std::nullopt;
        }
    }
    auto needed = requirements_of(domain);
    Conditions given;
    std::copy_if(needed.begin(), needed.end(), std::back_inserter(given), [&](const auto &each) { return !depends(each.value); });
    if (given.size() == needed.size()) {
        return std::vector<std::string>{};
    }
    for (const auto &[unknown, value] : solution) {
        needed = at(needed, unknown, value);
        Conditions own;
        collect_requirements(value, own);
        std::copy_if(own.begin(), own.end(), std::back_inserter(needed), [](const auto &each) { return each.relation != Relation::nonzero; });
    }
    const auto conditions = told(needed);
    return conditions && conditions == told(given) ? std::vector<std::string>{} : conditions;
}

std::vector<ParametricRoot> parametric_roots(const std::string &typed, const Var &x, StepTrace *trace)
{
    const auto equation = decimals_as_fractions(typed);
    const auto [typed_lhs, typed_rhs] = sides(typed);
    const auto [lhs, rhs] = sides(equation);
    const auto domain = typed_domain(equation, {x});
    if (std::any_of(domain.others.begin(), domain.others.end(), has_letters)) {
        unsupported("the values where the equation is defined cannot be written as conditions");
    }
    auto required = requirements_of(domain);
    collect_requirements(lhs, required);
    collect_requirements(rhs, required);
    if (trace != nullptr && (!SymEngine::eq(*lhs, *typed_lhs) || !SymEngine::eq(*rhs, *typed_rhs))) {
        trace->add("decimals_to_fractions", mathsdk::equation_str(typed_lhs, typed_rhs), mathsdk::equation_str(lhs, rhs), true);
    }
    if (!is_supported(SymEngine::sub(lhs, rhs), x)) {
        unsupported("only equations with powers, roots, absolute values, exponentials, logarithms, sines, cosines and tangents are solved with letters");
    }
    if (!is_possible(required)) {
        return {};
    }
    if (trace != nullptr) {
        SymEngine::set_basic wrappers;
        collect_wrappers(SymEngine::sub(lhs, rhs), x, wrappers);
        if (!wrappers.empty()) {
            trace_real_domain(lhs, rhs, domain.denominators, x, *trace);
        }
    }

    std::vector<ParametricRoot> roots;
    std::string values;
    const auto letters = symbols_of(equation);
    for (const auto &each : solutions_of(lhs, rhs, required, x, letters, trace, 0)) {
        roots.push_back({in_school_form(in_short(each.root.value)), each.root.period, each.conditions, Expr(), Expr()});
        if (const auto named = named_root_in(each.root.value); !named.is_null()) {
            roots.back().name = in_symbols(argument(named, Named::name));
            roots.back().definition = in_school_form(argument(named, Named::definition));
        }
        check_length(parametric_roots_str({roots.back()}, x, letters));
        if (!SymEngine::eq(*each.root.value, *x)) {
            values += (values.empty() ? "" : ", ") + solution_str(roots.back(), x, letters);
        }
    }
    if (trace != nullptr && !roots.empty()) {
        const auto before = values.empty() ? "0 = 0" : values;
        const auto shown = parametric_roots_str(roots, x, letters);
        if (shown != before) {
            trace->add("parameter_conditions", before, shown, true);
        }
    }
    return roots;
}

} // namespace mathsdk
